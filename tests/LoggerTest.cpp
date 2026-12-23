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
#include "../src/OverflowCount.h"
#include "Logger.h"

#include <gtest/gtest.h>
#include <spdlog/async.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/spdlog.h>
#include <unistd.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <regex>
#include <stdexcept>
#include <string>
#include <thread>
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

    class BlockingSink : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        struct Entry
        {
            std::string message;
            spdlog::level::level_enum level;
        };

        void waitUntilBlocked()
        {
            std::unique_lock<std::mutex> lock ( m_StateMutex );
            const bool blocked = m_Cv.wait_for ( lock, std::chrono::seconds ( 5 ), [this] {
                return m_FirstEntrySeen;
            } );
            ASSERT_TRUE ( blocked );
        }

        void release()
        {
            {
                std::lock_guard<std::mutex> lock ( m_StateMutex );
                m_Released = true;
            }
            m_Cv.notify_all();
        }

        std::vector<Entry> entries() const
        {
            std::lock_guard<std::mutex> lock ( m_StateMutex );
            return m_Entries;
        }

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override
        {
            std::unique_lock<std::mutex> lock ( m_StateMutex );
            m_Entries.push_back (
                Entry { std::string ( msg.payload.data(), msg.payload.size() ), msg.level } );
            if ( !m_FirstEntrySeen ) {
                m_FirstEntrySeen = true;
                m_Cv.notify_all();
                m_Cv.wait ( lock, [this] { return m_Released; } );
            }
        }

        void flush_() override {}

    private:
        // Deliberately separate from the base-sink mutex, which the worker holds
        // across the blocking wait in sink_it_; this mutex lets the test thread
        // signal release and inspect state while the worker is blocked.
        mutable std::mutex m_StateMutex;
        std::condition_variable m_Cv;
        bool m_FirstEntrySeen = false;
        bool m_Released = false;
        std::vector<Entry> m_Entries;
    };

    class OrderingSink : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        void waitUntilBlocked()
        {
            std::unique_lock<std::mutex> lock ( m_StateMutex );
            const bool blocked = m_Cv.wait_for ( lock, std::chrono::seconds ( 5 ), [this] {
                return m_FirstEntrySeen;
            } );
            ASSERT_TRUE ( blocked );
        }

        void release()
        {
            {
                std::lock_guard<std::mutex> lock ( m_StateMutex );
                m_Released = true;
            }
            m_Cv.notify_all();
        }

        std::vector<std::string> events() const
        {
            std::lock_guard<std::mutex> lock ( m_StateMutex );
            return m_Events;
        }

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override
        {
            std::unique_lock<std::mutex> lock ( m_StateMutex );
            m_Events.emplace_back ( msg.payload.data(), msg.payload.size() );
            if ( !m_FirstEntrySeen ) {
                m_FirstEntrySeen = true;
                m_Cv.notify_all();
                m_Cv.wait ( lock, [this] { return m_Released; } );
            }
        }

        void flush_() override
        {
            std::lock_guard<std::mutex> lock ( m_StateMutex );
            m_Events.emplace_back ( "flush" );
        }

    private:
        mutable std::mutex m_StateMutex;
        std::condition_variable m_Cv;
        bool m_FirstEntrySeen = false;
        bool m_Released = false;
        std::vector<std::string> m_Events;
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

    class ThrowingFormatter : public spdlog::formatter
    {
    public:
        void format ( const spdlog::details::log_msg&, spdlog::memory_buf_t& ) override
        {
            throw std::runtime_error ( "format failed" );
        }

        std::unique_ptr<spdlog::formatter> clone() const override
        {
            return std::make_unique<ThrowingFormatter>();
        }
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

TEST ( LoggerTest, zeroQueueSizeThrows )
{
    auto sink = std::make_shared<RecordingSink>();
    EXPECT_THROW ( hemiola::Logger logger ( sink, 0 ), std::invalid_argument );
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

TEST ( LoggerTest, queueOverflowReportsDropSummary )
{
    auto sink = std::make_shared<BlockingSink>();
    hemiola::Logger logger ( sink, 4 );
    LOG ( INFO, "first" );
    sink->waitUntilBlocked();
    for ( int i = 0; i < 6; ++i ) {
        LOG ( INFO, "queued" );
    }
    sink->release();
    const auto drainDeadline = std::chrono::steady_clock::now() + std::chrono::seconds ( 5 );
    while ( sink->entries().size() < 5 ) {
        ASSERT_LT ( std::chrono::steady_clock::now(), drainDeadline )
            << "worker did not drain queued records";
        std::this_thread::sleep_for ( std::chrono::milliseconds ( 1 ) );
    }
    spdlog::set_level ( spdlog::level::off );
    spdlog::default_logger()->flush();
    spdlog::default_logger()->flush();
    spdlog::shutdown();
    spdlog::set_level ( spdlog::level::info );

    std::vector<BlockingSink::Entry> summaries;
    for ( const auto& entry : sink->entries() ) {
        if ( entry.level == spdlog::level::warn ) {
            summaries.push_back ( entry );
        }
    }
    ASSERT_EQ ( summaries.size(), 1u );
    EXPECT_NE ( summaries [0].message.find ( "Logger queue overflow" ), std::string::npos );
    EXPECT_NE ( summaries [0].message.find ( "2 record(s)" ), std::string::npos );
}

TEST ( LoggerTest, secondConstructionKeepsFirstLoggerUsable )
{
    auto firstSink = std::make_shared<RecordingSink>();
    hemiola::Logger first ( firstSink, 4 );

    auto secondSink = std::make_shared<RecordingSink>();
    EXPECT_THROW ( hemiola::Logger second ( secondSink, 4 ), std::exception );

    LOG ( INFO, "still works" );
    spdlog::default_logger()->flush();
    spdlog::shutdown();

    ASSERT_EQ ( firstSink->messages().size(), 1u );
    EXPECT_NE ( firstSink->messages() [0].find ( "still works" ), std::string::npos );
}

TEST ( LoggerTest, concurrentConstructionKeepsWinnerUsable )
{
    auto sink1 = std::make_shared<RecordingSink>();
    auto sink2 = std::make_shared<RecordingSink>();
    std::mutex mutex;
    std::condition_variable cv;
    int finished = 0;
    bool release = false;
    auto construct = [&] ( std::shared_ptr<RecordingSink> sink ) {
        try {
            hemiola::Logger logger ( std::move ( sink ), 4 );
            std::unique_lock<std::mutex> lock ( mutex );
            ++finished;
            cv.notify_all();
            cv.wait ( lock, [&release] { return release; } );
        } catch ( const std::exception& ) {
            std::lock_guard<std::mutex> lock ( mutex );
            ++finished;
            cv.notify_all();
        }
    };

    std::thread first ( construct, sink1 );
    std::thread second ( construct, sink2 );
    {
        std::unique_lock<std::mutex> lock ( mutex );
        ASSERT_TRUE ( cv.wait_for ( lock, std::chrono::seconds ( 5 ), [&finished] {
            return finished == 2;
        } ) );
    }
    LOG ( INFO, "after concurrent construction" );
    spdlog::default_logger()->flush();
    spdlog::shutdown();
    {
        std::lock_guard<std::mutex> lock ( mutex );
        release = true;
    }
    cv.notify_all();
    first.join();
    second.join();

    const bool delivered = !sink1->messages().empty() || !sink2->messages().empty();
    EXPECT_TRUE ( delivered );
}

TEST ( LoggerTest, flushEvictionDoesNotInflateDroppedCount )
{
    auto sink = std::make_shared<BlockingSink>();
    hemiola::Logger logger ( sink, 4 );
    LOG ( INFO, "first" );
    sink->waitUntilBlocked();
    for ( int i = 0; i < 3; ++i ) {
        LOG ( INFO, "queued" );
    }
    spdlog::default_logger()->flush();
    for ( int i = 0; i < 4; ++i ) {
        LOG ( INFO, "later" );
    }
    sink->release();

    const auto drainDeadline = std::chrono::steady_clock::now() + std::chrono::seconds ( 5 );
    while ( sink->entries().size() < 5 ) {
        ASSERT_LT ( std::chrono::steady_clock::now(), drainDeadline )
            << "worker did not drain queued records";
        std::this_thread::sleep_for ( std::chrono::milliseconds ( 1 ) );
    }
    spdlog::default_logger()->flush();
    spdlog::shutdown();

    std::vector<BlockingSink::Entry> summaries;
    for ( const auto& entry : sink->entries() ) {
        if ( entry.level == spdlog::level::warn ) {
            summaries.push_back ( entry );
        }
    }
    ASSERT_EQ ( summaries.size(), 1u );
    EXPECT_NE ( summaries [0].message.find ( "3 record(s)" ), std::string::npos );
}

TEST ( LoggerTest, otherLoggerDropsAreNotReported )
{
    auto hemiolaSink = std::make_shared<RecordingSink>();
    hemiola::Logger logger ( hemiolaSink, 4 );
    if ( !spdlog::thread_pool() ) {
        spdlog::init_thread_pool ( 4, 1 );
    }
    auto otherSink = std::make_shared<BlockingSink>();
    auto other
        = std::make_shared<spdlog::async_logger> ( "other",
                                                   otherSink,
                                                   spdlog::thread_pool(),
                                                   spdlog::async_overflow_policy::overrun_oldest );
    spdlog::register_logger ( other );
    other->log ( spdlog::level::info, "other first" );
    otherSink->waitUntilBlocked();
    for ( int i = 0; i < 6; ++i ) {
        other->log ( spdlog::level::info, "other queued" );
    }
    otherSink->release();

    const auto drainDeadline = std::chrono::steady_clock::now() + std::chrono::seconds ( 5 );
    while ( otherSink->entries().size() < 5 ) {
        ASSERT_LT ( std::chrono::steady_clock::now(), drainDeadline )
            << "other worker did not drain queued records";
        std::this_thread::sleep_for ( std::chrono::milliseconds ( 1 ) );
    }
    spdlog::default_logger()->flush();
    spdlog::shutdown();

    bool reported = false;
    for ( const auto& message : hemiolaSink->messages() ) {
        reported = reported || message.find ( "Logger queue overflow" ) != std::string::npos;
    }
    EXPECT_FALSE ( reported );
}

TEST ( LoggerTest, formattingFailureWritesRawSummaryToStderr )
{
    StderrGuard guard;
    ASSERT_TRUE ( guard.capturing() );

    auto sink = std::make_shared<BlockingSink>();
    hemiola::Logger logger ( sink, 4 );
    LOG ( INFO, "first" );
    sink->waitUntilBlocked();
    for ( int i = 0; i < 6; ++i ) {
        LOG ( INFO, "queued" );
    }
    sink->release();

    const auto drainDeadline = std::chrono::steady_clock::now() + std::chrono::seconds ( 5 );
    while ( sink->entries().size() < 5 ) {
        ASSERT_LT ( std::chrono::steady_clock::now(), drainDeadline )
            << "worker did not drain queued records";
        std::this_thread::sleep_for ( std::chrono::milliseconds ( 1 ) );
    }
    spdlog::default_logger()->sinks() [0]->set_formatter ( std::make_unique<ThrowingFormatter>() );
    spdlog::default_logger()->flush();
    spdlog::default_logger()->flush();
    spdlog::shutdown();

    const auto captured = guard.read();
    EXPECT_NE ( captured.find ( "Logger queue overflow" ), std::string::npos );
    EXPECT_NE ( captured.find ( "2 record(s)" ), std::string::npos );
}

TEST ( LoggerTest, overflowSummaryWrittenBeforeInnerFlush )
{
    auto sink = std::make_shared<OrderingSink>();
    hemiola::Logger logger ( sink, 4 );
    LOG ( INFO, "first" );
    sink->waitUntilBlocked();
    for ( int i = 0; i < 6; ++i ) {
        LOG ( INFO, "queued" );
    }
    sink->release();
    spdlog::default_logger()->flush();
    spdlog::shutdown();

    const auto events = sink->events();
    std::size_t summaryIndex = events.size();
    std::size_t flushIndex = events.size();
    for ( std::size_t i = 0; i < events.size(); ++i ) {
        if ( events [i].find ( "Logger queue overflow" ) != std::string::npos ) {
            summaryIndex = i;
        }
        if ( events [i] == "flush" ) {
            flushIndex = i;
        }
    }
    ASSERT_LT ( summaryIndex, events.size() );
    ASSERT_LT ( flushIndex, events.size() );
    EXPECT_LT ( summaryIndex, flushIndex );
}

TEST ( LoggerTest, destructorDrainsQueuedRecords )
{
    auto sink = std::make_shared<RecordingSink>();
    {
        hemiola::Logger logger ( sink, 4 );
        for ( int i = 0; i < 20; ++i ) {
            LOG ( INFO, "queued {}", i );
        }
    }
    EXPECT_FALSE ( sink->messages().empty() );
}

TEST ( LoggerTest, wrapAwareUnsignedDelta )
{
    EXPECT_EQ ( hemiola::detail::overrunDelta<std::uint8_t> ( 1, 255 ), 2 );
    EXPECT_EQ ( hemiola::detail::overrunDelta<std::uint8_t> ( 255, 255 ), 0 );
    EXPECT_EQ ( hemiola::detail::overrunDelta<std::size_t> ( 5, 5 ), 0 );
}
