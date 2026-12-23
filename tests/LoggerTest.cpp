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
#include "Settings.h"

#include <gtest/gtest.h>
#include <spdlog/async.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/spdlog.h>
#include <unistd.h>
#include <yaml-cpp/yaml.h>

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <functional>
#include <mutex>
#include <optional>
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

        const std::vector<spdlog::level::level_enum>& levels() const { return m_Levels; }

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override
        {
            m_Messages.emplace_back ( msg.payload.data(), msg.payload.size() );
            m_Levels.push_back ( msg.level );
        }

        void flush_() override {}

    private:
        std::vector<std::string> m_Messages;
        std::vector<spdlog::level::level_enum> m_Levels;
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

        std::vector<std::string> events() const
        {
            std::lock_guard<std::mutex> lock ( m_StateMutex );
            return m_Events;
        }

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override
        {
            std::unique_lock<std::mutex> lock ( m_StateMutex );
            m_Entries.push_back (
                Entry { std::string ( msg.payload.data(), msg.payload.size() ), msg.level } );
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
        // Deliberately separate from the base-sink mutex, which the worker holds
        // across the blocking wait in sink_it_; this mutex lets the test thread
        // signal release and inspect state while the worker is blocked.
        mutable std::mutex m_StateMutex;
        std::condition_variable m_Cv;
        bool m_FirstEntrySeen = false;
        bool m_Released = false;
        std::vector<Entry> m_Entries;
        std::vector<std::string> m_Events;
    };

    void waitForEntries ( const BlockingSink& sink, std::size_t count )
    {
        const auto drainDeadline = std::chrono::steady_clock::now() + std::chrono::seconds ( 5 );
        while ( sink.entries().size() < count ) {
            ASSERT_LT ( std::chrono::steady_clock::now(), drainDeadline )
                << "worker did not drain queued records";
            std::this_thread::sleep_for ( std::chrono::milliseconds ( 1 ) );
        }
    }

    std::vector<BlockingSink::Entry> warnSummaries ( const BlockingSink& sink )
    {
        std::vector<BlockingSink::Entry> summaries;
        for ( const auto& entry : sink.entries() ) {
            if ( entry.level == spdlog::level::warn ) {
                summaries.push_back ( entry );
            }
        }
        return summaries;
    }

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

    std::vector<std::string> logWithSettings ( const std::function<YAML::Node()>& load )
    {
        auto sink = std::make_shared<RecordingSink>();
        hemiola::Logger logger ( sink, load );
        LOG ( DEBUG, "debug-hidden" );
        LOG ( INFO, "info-shown" );
        spdlog::default_logger()->flush();
        spdlog::shutdown();
        return sink->messages();
    }

    std::vector<std::string> logWithSettings ( const std::string& yaml )
    {
        return logWithSettings ( [&yaml] { return YAML::Load ( yaml ); } );
    }

    struct ChordThresholdResult
    {
        std::chrono::milliseconds value;
        std::vector<std::string> messages;
        std::vector<spdlog::level::level_enum> levels;
    };

    ChordThresholdResult chordThresholdWithSettings ( const std::function<YAML::Node()>& load )
    {
        auto sink = std::make_shared<RecordingSink>();
        hemiola::Logger logger ( sink );
        const auto value = hemiola::chordThresholdFromSettings ( load );
        spdlog::default_logger()->flush();
        spdlog::shutdown();
        return { value, sink->messages(), sink->levels() };
    }

    ChordThresholdResult chordThresholdWithSettings ( const std::string& yaml )
    {
        return chordThresholdWithSettings ( [&yaml] { return YAML::Load ( yaml ); } );
    }

    bool containsMessage ( const std::vector<std::string>& messages, const std::string& text )
    {
        for ( const auto& message : messages ) {
            if ( message.find ( text ) != std::string::npos ) {
                return true;
            }
        }
        return false;
    }

    bool hasWarnNamingChordThreshold ( const ChordThresholdResult& result )
    {
        for ( std::size_t i = 0; i < result.messages.size(); ++i ) {
            if ( result.levels [i] == spdlog::level::warn
                 && result.messages [i].find ( "chord_threshold_ms" ) != std::string::npos ) {
                return true;
            }
        }
        return false;
    }

    std::chrono::milliseconds::rep steadyClockMaxMilliseconds()
    {
        const auto maxDuration = std::chrono::steady_clock::duration::max();
        return std::chrono::duration_cast<std::chrono::milliseconds> ( maxDuration ).count();
    }
}

TEST ( LoggerTest, parsesLevelNames )
{
    EXPECT_EQ ( hemiola::logLevelFromName ( "trace" ), spdlog::level::trace );
    EXPECT_EQ ( hemiola::logLevelFromName ( "debug" ), spdlog::level::debug );
    EXPECT_EQ ( hemiola::logLevelFromName ( "info" ), spdlog::level::info );
    EXPECT_EQ ( hemiola::logLevelFromName ( "warn" ), spdlog::level::warn );
    EXPECT_EQ ( hemiola::logLevelFromName ( "error" ), spdlog::level::err );
    EXPECT_EQ ( hemiola::logLevelFromName ( "critical" ), spdlog::level::critical );
    EXPECT_EQ ( hemiola::logLevelFromName ( "off" ), spdlog::level::off );
}

TEST ( LoggerTest, parsesLevelNamesCaseInsensitive )
{
    EXPECT_EQ ( hemiola::logLevelFromName ( "TrAcE" ), spdlog::level::trace );
    EXPECT_EQ ( hemiola::logLevelFromName ( "DEBUG" ), spdlog::level::debug );
    EXPECT_EQ ( hemiola::logLevelFromName ( "Info" ), spdlog::level::info );
    EXPECT_EQ ( hemiola::logLevelFromName ( "WaRn" ), spdlog::level::warn );
    EXPECT_EQ ( hemiola::logLevelFromName ( "ERROR" ), spdlog::level::err );
    EXPECT_EQ ( hemiola::logLevelFromName ( "Critical" ), spdlog::level::critical );
    EXPECT_EQ ( hemiola::logLevelFromName ( "OFF" ), spdlog::level::off );
}

TEST ( LoggerTest, unknownLevelNameIsEmpty )
{
    EXPECT_FALSE ( hemiola::logLevelFromName ( "bogus" ).has_value() );
    EXPECT_FALSE ( hemiola::logLevelFromName ( "" ).has_value() );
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

TEST ( LoggerTest, defaultLevelIsInfo )
{
    auto sink = std::make_shared<RecordingSink>();
    hemiola::Logger logger ( sink );
    LOG ( DEBUG, "debug-hidden" );
    LOG ( INFO, "info-shown" );
    spdlog::default_logger()->flush();
    spdlog::shutdown();
    ASSERT_EQ ( sink->messages().size(), 1u );
    EXPECT_NE ( sink->messages() [0].find ( "] info-shown" ), std::string::npos );
}

TEST ( LoggerTest, configuredLevelFilters )
{
    auto sink = std::make_shared<RecordingSink>();
    hemiola::Logger logger ( sink, "warn" );
    LOG ( INFO, "info-hidden" );
    LOG ( WARN, "warn-shown" );
    spdlog::default_logger()->flush();
    spdlog::shutdown();
    ASSERT_EQ ( sink->messages().size(), 1u );
    EXPECT_NE ( sink->messages() [0].find ( "] warn-shown" ), std::string::npos );
}

TEST ( LoggerTest, invalidLevelWarnsAndUsesInfo )
{
    auto sink = std::make_shared<RecordingSink>();
    hemiola::Logger logger ( sink, "bogus" );
    LOG ( DEBUG, "debug-hidden" );
    LOG ( INFO, "info-shown" );
    spdlog::default_logger()->flush();
    spdlog::shutdown();

    bool warned = false;
    bool info = false;
    bool debug = false;
    for ( const auto& message : sink->messages() ) {
        warned = warned || message.find ( "Invalid log_level" ) != std::string::npos;
        info = info || message.find ( "info-shown" ) != std::string::npos;
        debug = debug || message.find ( "debug-hidden" ) != std::string::npos;
    }
    EXPECT_TRUE ( warned );
    EXPECT_TRUE ( info );
    EXPECT_FALSE ( debug );
}

TEST ( LoggerTest, settingsChordThresholdValid )
{
    const auto result = chordThresholdWithSettings ( "chord_threshold_ms: 75\n" );
    EXPECT_EQ ( result.value, std::chrono::milliseconds ( 75 ) );
    EXPECT_FALSE ( hasWarnNamingChordThreshold ( result ) );
}

TEST ( LoggerTest, settingsChordThresholdLargeValue )
{
    const auto result = chordThresholdWithSettings ( "chord_threshold_ms: 60000\n" );
    EXPECT_EQ ( result.value, std::chrono::milliseconds ( 60000 ) );
    EXPECT_FALSE ( hasWarnNamingChordThreshold ( result ) );
}

TEST ( LoggerTest, settingsChordThresholdSteadyClockMaxValid )
{
    const auto maxMs = steadyClockMaxMilliseconds();
    const auto result
        = chordThresholdWithSettings ( "chord_threshold_ms: " + std::to_string ( maxMs ) + "\n" );
    EXPECT_EQ ( result.value, std::chrono::milliseconds ( maxMs ) );
    EXPECT_FALSE ( hasWarnNamingChordThreshold ( result ) );
}

TEST ( LoggerTest, settingsChordThresholdSteadyClockMaxPlusOneUsesDefault )
{
    const auto maxMs = steadyClockMaxMilliseconds();
    const auto result = chordThresholdWithSettings (
        "chord_threshold_ms: " + std::to_string ( maxMs + 1 ) + "\n" );
    EXPECT_EQ ( result.value, std::chrono::milliseconds ( 100 ) );
    EXPECT_TRUE ( hasWarnNamingChordThreshold ( result ) );
}

TEST ( LoggerTest, settingsChordThresholdBeyondStollRangeUsesDefault )
{
    const auto result = chordThresholdWithSettings ( "chord_threshold_ms: 9223372036854775808\n" );
    EXPECT_EQ ( result.value, std::chrono::milliseconds ( 100 ) );
    EXPECT_TRUE ( hasWarnNamingChordThreshold ( result ) );
}

TEST ( LoggerTest, settingsChordThresholdMissingUsesDefault )
{
    const auto result = chordThresholdWithSettings ( "log_level: info\n" );
    EXPECT_EQ ( result.value, std::chrono::milliseconds ( 100 ) );
    EXPECT_TRUE ( hasWarnNamingChordThreshold ( result ) );
}

TEST ( LoggerTest, settingsChordThresholdZeroUsesDefault )
{
    const auto result = chordThresholdWithSettings ( "chord_threshold_ms: 0\n" );
    EXPECT_EQ ( result.value, std::chrono::milliseconds ( 100 ) );
    EXPECT_TRUE ( hasWarnNamingChordThreshold ( result ) );
}

TEST ( LoggerTest, settingsChordThresholdNegativeUsesDefault )
{
    const auto result = chordThresholdWithSettings ( "chord_threshold_ms: -10\n" );
    EXPECT_EQ ( result.value, std::chrono::milliseconds ( 100 ) );
    EXPECT_TRUE ( hasWarnNamingChordThreshold ( result ) );
}

TEST ( LoggerTest, settingsChordThresholdNonNumericUsesDefault )
{
    const auto result = chordThresholdWithSettings ( "chord_threshold_ms: fast\n" );
    EXPECT_EQ ( result.value, std::chrono::milliseconds ( 100 ) );
    EXPECT_TRUE ( hasWarnNamingChordThreshold ( result ) );
}

TEST ( LoggerTest, settingsChordThresholdNonScalarUsesDefault )
{
    for ( const auto* yaml : { "chord_threshold_ms: null\n",
                               "chord_threshold_ms: [50]\n",
                               "chord_threshold_ms: {ms: 50}\n" } ) {
        SCOPED_TRACE ( yaml );
        const auto result = chordThresholdWithSettings ( yaml );
        EXPECT_EQ ( result.value, std::chrono::milliseconds ( 100 ) );
        EXPECT_TRUE ( hasWarnNamingChordThreshold ( result ) );
    }
}

TEST ( LoggerTest, settingsChordThresholdMalformedYamlUsesDefault )
{
    ChordThresholdResult result { std::chrono::milliseconds ( 0 ), {}, {} };
    EXPECT_NO_THROW ( result = chordThresholdWithSettings ( "chord_threshold_ms: [unclosed\n" ) );
    EXPECT_EQ ( result.value, std::chrono::milliseconds ( 100 ) );
    EXPECT_TRUE ( hasWarnNamingChordThreshold ( result ) );
}

TEST ( LoggerTest, settingsChordThresholdThrowingLoaderUsesDefault )
{
    const auto unreadable = []() -> YAML::Node { throw std::runtime_error ( "unreadable" ); };
    ChordThresholdResult result { std::chrono::milliseconds ( 0 ), {}, {} };
    EXPECT_NO_THROW ( result = chordThresholdWithSettings ( unreadable ) );
    EXPECT_EQ ( result.value, std::chrono::milliseconds ( 100 ) );
    EXPECT_TRUE ( hasWarnNamingChordThreshold ( result ) );
}

TEST ( LoggerTest, settingsMissingLogLevelKeepsInfo )
{
    const auto log = logWithSettings ( "chord_threshold_ms: 50\n" );
    ASSERT_EQ ( log.size(), 1u );
    EXPECT_NE ( log [0].find ( "] info-shown" ), std::string::npos );
}

TEST ( LoggerTest, settingsLogLevelApplies )
{
    const auto log = logWithSettings ( "log_level: DeBuG\n" );
    ASSERT_EQ ( log.size(), 2u );
    EXPECT_NE ( log [0].find ( "] debug-hidden" ), std::string::npos );
    EXPECT_NE ( log [1].find ( "] info-shown" ), std::string::npos );
}

TEST ( LoggerTest, settingsUnknownLogLevelWarnsAndUsesInfo )
{
    const auto log = logWithSettings ( "log_level: bogus\n" );
    EXPECT_TRUE ( containsMessage ( log, "Invalid log_level" ) );
    EXPECT_TRUE ( containsMessage ( log, "info-shown" ) );
    EXPECT_FALSE ( containsMessage ( log, "debug-hidden" ) );
}

TEST ( LoggerTest, settingsNonScalarLogLevelWarnsAndUsesInfo )
{
    for ( const auto* yaml :
          { "log_level: null\n", "log_level: [debug]\n", "log_level: {level: debug}\n" } ) {
        SCOPED_TRACE ( yaml );
        const auto log = logWithSettings ( yaml );
        EXPECT_TRUE ( containsMessage ( log, "Invalid log_level" ) );
        EXPECT_TRUE ( containsMessage ( log, "info-shown" ) );
        EXPECT_FALSE ( containsMessage ( log, "debug-hidden" ) );
    }
}

TEST ( LoggerTest, settingsNonStringScalarLogLevelWarnsAndUsesInfo )
{
    for ( const auto* yaml : { "log_level: 123\n", "log_level: true\n" } ) {
        SCOPED_TRACE ( yaml );
        const auto log = logWithSettings ( yaml );
        EXPECT_TRUE ( containsMessage ( log, "Invalid log_level" ) );
        EXPECT_TRUE ( containsMessage ( log, "info-shown" ) );
        EXPECT_FALSE ( containsMessage ( log, "debug-hidden" ) );
    }
}

TEST ( LoggerTest, settingsMalformedYamlKeepsInfo )
{
    std::vector<std::string> log;
    EXPECT_NO_THROW ( log = logWithSettings ( "log_level: [unclosed\n" ) );
    ASSERT_EQ ( log.size(), 1u );
    EXPECT_NE ( log [0].find ( "] info-shown" ), std::string::npos );
}

TEST ( LoggerTest, settingsUnreadableFileKeepsInfo )
{
    const auto unreadable = []() -> YAML::Node { throw std::runtime_error ( "unreadable" ); };
    std::vector<std::string> log;
    EXPECT_NO_THROW ( log = logWithSettings ( unreadable ) );
    ASSERT_EQ ( log.size(), 1u );
    EXPECT_NE ( log [0].find ( "] info-shown" ), std::string::npos );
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
    waitForEntries ( *sink, 5 );
    spdlog::set_level ( spdlog::level::off );
    spdlog::default_logger()->flush();
    spdlog::default_logger()->flush();
    spdlog::shutdown();
    spdlog::set_level ( spdlog::level::info );

    const auto summaries = warnSummaries ( *sink );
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
    waitForEntries ( *sink, 5 );
    spdlog::default_logger()->flush();
    spdlog::shutdown();

    const auto summaries = warnSummaries ( *sink );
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
    waitForEntries ( *otherSink, 5 );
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
    waitForEntries ( *sink, 5 );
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
    auto sink = std::make_shared<BlockingSink>();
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

TEST ( LoggerTest, backtraceDumpsLast32Messages )
{
    auto sink = std::make_shared<RecordingSink>();
    {
        hemiola::Logger logger ( sink );
        for ( int i = 1; i <= 40; ++i ) {
            LOG ( DEBUG, "backtrace test message #{}", i );
        }
        spdlog::dump_backtrace();
        spdlog::default_logger()->flush();
    }

    std::string content;
    for ( const auto& message : sink->messages() ) {
        content += message;
        content += "\n";
    }

    const std::string startMarker = "****************** Backtrace Start ******************";
    const std::string endMarker = "****************** Backtrace End ********************";
    const auto startPos = content.find ( startMarker );
    const auto endPos = content.find ( endMarker );
    ASSERT_NE ( startPos, std::string::npos );
    ASSERT_NE ( endPos, std::string::npos );
    ASSERT_LT ( startPos, endPos );

    const std::string block = content.substr ( startPos, endPos - startPos );
    std::size_t pos = 0;
    for ( int i = 9; i <= 40; ++i ) {
        const std::string message = "backtrace test message #" + std::to_string ( i ) + "\n";
        const auto found = block.find ( message, pos );
        EXPECT_NE ( found, std::string::npos ) << "missing " << message;
        if ( found != std::string::npos ) {
            pos = found + message.size();
        }
    }
    for ( int i = 1; i <= 8; ++i ) {
        const std::string message = "backtrace test message #" + std::to_string ( i ) + "\n";
        EXPECT_EQ ( block.find ( message ), std::string::npos ) << "unexpected " << message;
    }
}
