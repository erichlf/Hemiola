/*
  MIT License
  Copyright (c) 2021-2022 Erich L Foster
  Permission is hereby granted, free of charge, to any person obtaining a copy
  of this software and associated documentation files (the "Software"), to deal
  in the Software without restriction, including without limitation the rights
  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  copies of the Software, and to permit persons to whom the Software is
  furnished to do so, subject to the following conditions:
  The above copyright notice and this permission notice shall be included in all
  copies or substantial portions of the Software.
  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  SOFTWARE.
*/
#include "Logger.h"

#include <gtest/gtest.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/spdlog.h>
#include <unistd.h>

#include <cstdio>
#include <mutex>
#include <regex>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    class RecordingSink : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        const std::vector<std::string>& messages() const { return m_Messages; }

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override
        {
            m_Messages.emplace_back ( msg.payload.data(), msg.payload.size() );
        }

        void flush_() override {}

    private:
        std::vector<std::string> m_Messages;
    };

    class ThrowingSink : public spdlog::sinks::base_sink<std::mutex>
    {
    protected:
        void sink_it_ ( const spdlog::details::log_msg& ) override
        {
            throw std::runtime_error ( "journald failed" );
        }

        void flush_() override {}
    };

    struct NonStdException
    {};

    class NonStdThrowingSink : public spdlog::sinks::base_sink<std::mutex>
    {
    protected:
        void sink_it_ ( const spdlog::details::log_msg& ) override { throw NonStdException(); }

        void flush_() override {}
    };

    class NonStdThrowingFlushSink : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        bool flushAttempted() const { return m_FlushAttempted; }

    protected:
        void sink_it_ ( const spdlog::details::log_msg& ) override {}

        void flush_() override
        {
            m_FlushAttempted = true;
            throw NonStdException();
        }

    private:
        bool m_FlushAttempted = false;
    };

    // Redirects stderr into a temporary file for the lifetime of the guard and
    // restores the original descriptor on destruction.
    class StderrGuard
    {
    public:
        StderrGuard()
            : m_Captured ( std::tmpfile() )
        {
            if ( m_Captured == nullptr ) {
                return;
            }
            std::fflush ( stderr );
            m_Saved = dup ( STDERR_FILENO );
            if ( m_Saved == -1 ) {
                return;
            }
            m_Redirected = dup2 ( fileno ( m_Captured ), STDERR_FILENO ) != -1;
        }

        ~StderrGuard()
        {
            std::fflush ( stderr );
            if ( m_Saved != -1 ) {
                dup2 ( m_Saved, STDERR_FILENO );
                close ( m_Saved );
            }
            if ( m_Captured != nullptr ) {
                std::fclose ( m_Captured );
            }
        }

        bool capturing() const { return m_Redirected; }

        std::string read() const
        {
            std::fflush ( stderr );
            std::rewind ( m_Captured );
            char buffer [256] = {};
            const auto size = std::fread ( buffer, 1, sizeof ( buffer ) - 1, m_Captured );
            return std::string ( buffer, size );
        }

    private:
        FILE* m_Captured = nullptr;
        int m_Saved = -1;
        bool m_Redirected = false;
    };
}

TEST ( LoggerTest, defaultLoggerName )
{
    hemiola::Logger logger;
    spdlog::default_logger()->flush();
    EXPECT_EQ ( spdlog::default_logger()->name(), "hemiola" );
}

TEST ( LoggerTest, nullSinkThrows )
{
    std::shared_ptr<spdlog::sinks::sink> sink;
    EXPECT_THROW ( hemiola::Logger logger ( sink ), std::invalid_argument );
}

TEST ( LoggerTest, messageFormat )
{
    auto sink = std::make_shared<RecordingSink>();
    hemiola::Logger logger ( sink );
    LOG ( INFO, "hello" );
    spdlog::default_logger()->flush();
    spdlog::shutdown();
    ASSERT_EQ ( sink->messages().size(), 1u );
    EXPECT_TRUE (
        std::regex_match ( sink->messages() [0], std::regex ( R"(\[[0-9]+\] hello\s*)" ) ) );
}

TEST ( LoggerTest, levelFilter )
{
    auto sink = std::make_shared<RecordingSink>();
    hemiola::Logger logger ( sink );
    spdlog::set_level ( spdlog::level::warn );
    LOG ( INFO, "filtered" );
    LOG ( WARN, "shown" );
    spdlog::default_logger()->flush();
    spdlog::set_level ( spdlog::level::info );
    spdlog::shutdown();
    ASSERT_EQ ( sink->messages().size(), 1u );
    EXPECT_TRUE (
        std::regex_match ( sink->messages() [0], std::regex ( R"(\[[0-9]+\] shown\s*)" ) ) );
}

TEST ( LoggerTest, backtrace )
{
    auto sink = std::make_shared<RecordingSink>();
    hemiola::Logger logger ( sink );
    spdlog::set_level ( spdlog::level::warn );
    LOG ( INFO, "trace" );
    spdlog::dump_backtrace();
    spdlog::default_logger()->flush();
    spdlog::set_level ( spdlog::level::info );
    spdlog::shutdown();
    bool found = false;
    for ( const auto& message : sink->messages() ) {
        found = found || message.find ( "] trace" ) != std::string::npos;
    }
    EXPECT_TRUE ( found );
}

TEST ( LoggerTest, stderrFallback )
{
    StderrGuard guard;
    ASSERT_TRUE ( guard.capturing() );

    auto sink = std::make_shared<ThrowingSink>();
    hemiola::Logger logger ( sink );
    LOG ( ERROR, "fallback" );
    spdlog::default_logger()->flush();
    spdlog::shutdown();

    EXPECT_NE ( guard.read().find ( "] fallback" ), std::string::npos );
}

TEST ( LoggerTest, stderrFallbackOnNonStdException )
{
    StderrGuard guard;
    ASSERT_TRUE ( guard.capturing() );

    auto sink = std::make_shared<NonStdThrowingSink>();
    hemiola::Logger logger ( sink );
    LOG ( ERROR, "nonstd" );
    spdlog::default_logger()->flush();
    spdlog::shutdown();

    EXPECT_NE ( guard.read().find ( "] nonstd" ), std::string::npos );
}

TEST ( LoggerTest, flushFailureDoesNotEscape )
{
    auto sink = std::make_shared<NonStdThrowingFlushSink>();
    hemiola::Logger logger ( sink );
    spdlog::default_logger()->flush();
    spdlog::shutdown();
    EXPECT_TRUE ( sink->flushAttempted() );
}
