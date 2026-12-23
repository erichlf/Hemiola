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
#include "Settings.h"
#include "TestFixtures.h"

#include <gtest/gtest.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/null_sink.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using hemiola::test::ScopedResolutionPaths;
    using hemiola::test::TempDir;

    class LogCapture : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        bool contains ( const std::string& text ) const
        {
            std::lock_guard<std::mutex> lock ( m_MessagesMutex );
            return std::any_of ( m_Messages.begin(),
                                 m_Messages.end(),
                                 [&text] ( const std::string& message ) {
                                     return message.find ( text ) != std::string::npos;
                                 } );
        }

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override
        {
            std::lock_guard<std::mutex> lock ( m_MessagesMutex );
            m_Messages.emplace_back ( msg.payload.data(), msg.payload.size() );
        }

        void flush_() override {}

    private:
        mutable std::mutex m_MessagesMutex;
        std::vector<std::string> m_Messages;
    };

    class ScopedLogCapture
    {
    public:
        ScopedLogCapture()
            : m_Previous ( spdlog::default_logger() )
            , m_Capture ( std::make_shared<LogCapture>() )
        {
            auto logger = std::make_shared<spdlog::logger> ( "capture", m_Capture );
            logger->set_level ( spdlog::level::trace );
            spdlog::set_default_logger ( std::move ( logger ) );
        }

        ~ScopedLogCapture() { spdlog::set_default_logger ( m_Previous ); }

        ScopedLogCapture ( const ScopedLogCapture& ) = delete;
        ScopedLogCapture& operator= ( const ScopedLogCapture& ) = delete;

        bool contains ( const std::string& text ) const { return m_Capture->contains ( text ); }

    private:
        std::shared_ptr<spdlog::logger> m_Previous;
        std::shared_ptr<LogCapture> m_Capture;
    };
}

TEST ( SettingsTest, piFileWinsOverInstalledAndRepo )
{
    TempDir dir;
    const auto pi = dir.file ( "pi.yml" );
    const auto installed = dir.file ( "installed.yml" );
    const auto repo = dir.file ( "repo.yml" );
    dir.write ( pi, "chord_threshold_ms: 101\n" );
    dir.write ( installed, "chord_threshold_ms: 102\n" );
    dir.write ( repo, "chord_threshold_ms: 103\n" );
    ScopedResolutionPaths paths { pi.string(), installed.string(), repo.string() };

    EXPECT_EQ ( hemiola::settings::path(), pi.string() );
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 101 );
}

TEST ( SettingsTest, installedFileWinsOverRepoConfig )
{
    TempDir dir;
    const auto pi = dir.file ( "pi.yml" );
    const auto installed = dir.file ( "installed.yml" );
    const auto repo = dir.file ( "repo.yml" );
    dir.write ( installed, "chord_threshold_ms: 102\n" );
    dir.write ( repo, "chord_threshold_ms: 103\n" );
    ScopedResolutionPaths paths { pi.string(), installed.string(), repo.string() };

    EXPECT_EQ ( hemiola::settings::path(), installed.string() );
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 102 );
}

TEST ( SettingsTest, deletingPiFileFallsBackToInstalled )
{
    TempDir dir;
    const auto pi = dir.file ( "pi.yml" );
    const auto installed = dir.file ( "installed.yml" );
    const auto repo = dir.file ( "repo.yml" );
    dir.write ( pi, "chord_threshold_ms: 101\n" );
    dir.write ( installed, "chord_threshold_ms: 102\n" );
    dir.write ( repo, "chord_threshold_ms: 103\n" );
    ScopedResolutionPaths paths { pi.string(), installed.string(), repo.string() };

    EXPECT_EQ ( hemiola::settings::path(), pi.string() );
    std::filesystem::remove ( pi );
    hemiola::settings::resetCache();
    EXPECT_EQ ( hemiola::settings::path(), installed.string() );
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 102 );
}

TEST ( SettingsTest, repoConfigIsLastResort )
{
    TempDir dir;
    const auto pi = dir.file ( "pi.yml" );
    const auto installed = dir.file ( "installed.yml" );
    const auto repo = dir.file ( "repo.yml" );
    dir.write ( repo, "chord_threshold_ms: 103\n" );
    ScopedResolutionPaths paths { pi.string(), installed.string(), repo.string() };

    EXPECT_EQ ( hemiola::settings::path(), repo.string() );
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 103 );
}

TEST ( SettingsTest, savePathUsesPiFileAndTestOverride )
{
    TempDir dir;
    const auto pi = dir.file ( "pi.yml" );
    const auto installed = dir.file ( "installed.yml" );
    const auto repo = dir.file ( "repo.yml" );
    {
        ScopedResolutionPaths paths { pi.string(), installed.string(), repo.string() };
        EXPECT_EQ ( hemiola::settings::savePath(), pi.string() );

        const auto overridePath = dir.file ( "override.yml" ).string();
        const auto previous = hemiola::settings::setPathForTest ( overridePath );
        EXPECT_TRUE ( previous.empty() );
        EXPECT_EQ ( hemiola::settings::path(), overridePath );
        EXPECT_EQ ( hemiola::settings::savePath(), overridePath );
        hemiola::settings::setPathForTest ( "" );
        EXPECT_EQ ( hemiola::settings::savePath(), pi.string() );
    }
}

TEST ( SettingsTest, reloadReplacesCacheOnlyAfterSuccessfulParse )
{
    TempDir dir;
    const auto file = dir.file ( "settings.yml" );
    dir.write ( file, "chord_threshold_ms: 75\nchords:\n  begin: bg\n" );
    ScopedResolutionPaths paths { file.string(), file.string(), file.string() };

    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 75 );

    dir.write ( file, "chord_threshold_ms: [unclosed\n" );
    EXPECT_FALSE ( hemiola::settings::reload() );
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 75 );

    dir.write ( file, "chords:\n  begin: bg\n" );
    EXPECT_FALSE ( hemiola::settings::reload() );
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 75 );

    dir.write ( file, "chord_threshold_ms: 0\nchords:\n  begin: bgn\n" );
    EXPECT_FALSE ( hemiola::settings::reload() );
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 75 );

    dir.write ( file, "chord_threshold_ms: 125\nchords:\n  begin: bgn\n" );
    EXPECT_TRUE ( hemiola::settings::reload() );
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 125 );
    EXPECT_EQ ( hemiola::settings::load() ["chords"]["begin"].as<std::string>(), "bgn" );
}

TEST ( SettingsTest, parseChordThresholdMsMatchesRuntimeRule )
{
    using namespace std::chrono_literals;
    EXPECT_EQ ( hemiola::parseChordThresholdMs ( "75" ), std::optional { 75ms } );
    EXPECT_EQ ( hemiola::parseChordThresholdMs ( "1" ), std::optional { 1ms } );
    EXPECT_FALSE ( hemiola::parseChordThresholdMs ( "0" ).has_value() );
    EXPECT_FALSE ( hemiola::parseChordThresholdMs ( "-5" ).has_value() );
    EXPECT_FALSE ( hemiola::parseChordThresholdMs ( "75ms" ).has_value() );
    EXPECT_FALSE ( hemiola::parseChordThresholdMs ( "" ).has_value() );
    EXPECT_FALSE ( hemiola::parseChordThresholdMs ( "abc" ).has_value() );

    const auto maxDuration = std::chrono::steady_clock::duration::max();
    const auto maxMs
        = std::chrono::duration_cast<std::chrono::milliseconds> ( maxDuration ).count();
    EXPECT_EQ ( hemiola::parseChordThresholdMs ( std::to_string ( maxMs ) ),
                std::optional { std::chrono::milliseconds ( maxMs ) } );
    EXPECT_FALSE ( hemiola::parseChordThresholdMs ( std::to_string ( maxMs + 1 ) ).has_value() );
}

namespace
{
    bool waitUntil ( const std::function<bool()>& predicate,
                     std::chrono::milliseconds timeout = std::chrono::milliseconds ( 2000 ) )
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while ( std::chrono::steady_clock::now() < deadline ) {
            if ( predicate() ) {
                return true;
            }
            std::this_thread::sleep_for ( std::chrono::milliseconds ( 10 ) );
        }
        return predicate();
    }
}

TEST ( SettingsTest, watcherStartAppliesSettingsChangedAfterInitialLoad )
{
    TempDir dir;
    const auto file = dir.file ( "settings.yml" );
    dir.write ( file, "chord_threshold_ms: 75\nchords:\n  begin: bg\n" );
    ScopedResolutionPaths paths { file.string(), file.string(), file.string() };
    hemiola::settings::resetCache();
    ASSERT_TRUE ( hemiola::settings::reload() );
    ASSERT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 75 );

    dir.write ( file, "chord_threshold_ms: 125\nchords:\n  begin: bgn\n" );

    std::atomic<int> applied { 0 };
    std::atomic<int> thresholdValue { 0 };
    hemiola::SettingsWatcher watcher (
        [&] ( const YAML::Node& node ) {
            thresholdValue = node ["chord_threshold_ms"].as<int>();
            applied.fetch_add ( 1 );
            return true;
        },
        std::chrono::milliseconds ( 1000 ) );
    watcher.start();

    EXPECT_EQ ( applied.load(), 1 );
    EXPECT_EQ ( thresholdValue.load(), 125 );
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 125 );
    watcher.stop();
}

TEST ( SettingsTest, watcherReloadsOnChangeKeepsOldOnFailureAndRecovers )
{
    TempDir dir;
    const auto file = dir.file ( "settings.yml" );
    dir.write ( file, "chord_threshold_ms: 75\nchords:\n  begin: bg\n" );
    ScopedResolutionPaths paths { file.string(), file.string(), file.string() };
    hemiola::settings::resetCache();
    ASSERT_TRUE ( hemiola::settings::reload() );
    ScopedLogCapture logs;

    std::mutex stateMutex;
    std::atomic<int> applied { 0 };
    std::atomic<int> thresholdValue { 0 };
    std::string word;
    hemiola::SettingsWatcher watcher (
        [&] ( const YAML::Node& node ) {
            const auto parsed = node ["chord_threshold_ms"].as<int>();
            {
                std::lock_guard<std::mutex> lock ( stateMutex );
                thresholdValue = parsed;
                word = node ["chords"]["begin"].as<std::string>();
            }
            applied.fetch_add ( 1 );
            return true;
        },
        std::chrono::milliseconds ( 10 ) );
    watcher.start();
    ASSERT_EQ ( applied.load(), 1 );
    EXPECT_EQ ( thresholdValue.load(), 75 );

    dir.write ( file, "chord_threshold_ms: 150\nchords:\n  begin: bgn\n" );
    ASSERT_TRUE ( waitUntil ( [&] { return applied.load() >= 2; } ) );
    EXPECT_EQ ( thresholdValue.load(), 150 );
    {
        std::lock_guard<std::mutex> lock ( stateMutex );
        EXPECT_EQ ( word, "bgn" );
    }

    dir.write ( file, "chord_threshold_ms: [unclosed\n" );
    ASSERT_TRUE ( waitUntil ( [&] { return logs.contains ( "keeping previous settings" ); } ) );
    EXPECT_EQ ( applied.load(), 2 );
    EXPECT_EQ ( thresholdValue.load(), 150 );
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 150 );

    dir.write ( file, "chord_threshold_ms: 250\nchords:\n  begin: bgn2\n" );
    ASSERT_TRUE ( waitUntil ( [&] { return applied.load() >= 3; } ) );
    EXPECT_EQ ( thresholdValue.load(), 250 );
    {
        std::lock_guard<std::mutex> lock ( stateMutex );
        EXPECT_EQ ( word, "bgn2" );
    }
    watcher.stop();
}

TEST ( SettingsTest, watcherRejectsInvalidThresholdAndKeepsLastGoodSettings )
{
    TempDir dir;
    const auto file = dir.file ( "settings.yml" );
    dir.write ( file, "chord_threshold_ms: 75\nchords:\n  begin: bg\n" );
    ScopedResolutionPaths paths { file.string(), file.string(), file.string() };
    hemiola::settings::resetCache();
    ASSERT_TRUE ( hemiola::settings::reload() );
    ScopedLogCapture logs;

    std::atomic<int> applied { 0 };
    std::atomic<int> thresholdValue { 0 };
    hemiola::SettingsWatcher watcher (
        [&] ( const YAML::Node& node ) {
            thresholdValue = node ["chord_threshold_ms"].as<int>();
            applied.fetch_add ( 1 );
            return true;
        },
        std::chrono::milliseconds ( 10 ) );
    watcher.start();
    ASSERT_EQ ( applied.load(), 1 );
    ASSERT_EQ ( thresholdValue.load(), 75 );

    dir.write ( file, "chord_threshold_ms: 0\nchords:\n  begin: bgn\n" );
    ASSERT_TRUE ( waitUntil ( [&] { return logs.contains ( "keeping previous settings" ); } ) );
    EXPECT_EQ ( applied.load(), 1 );
    EXPECT_EQ ( thresholdValue.load(), 75 );
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 75 );

    dir.write ( file, "chord_threshold_ms: 85\nchords:\n  begin: bgn\n" );
    ASSERT_TRUE ( waitUntil ( [&] { return applied.load() >= 2; } ) );
    EXPECT_EQ ( thresholdValue.load(), 85 );
    watcher.stop();
}

TEST ( SettingsTest, watcherReloadsWhenPiFileAppearsAndDisappears )
{
    TempDir dir;
    const auto pi = dir.file ( "pi.yml" );
    const auto installed = dir.file ( "installed.yml" );
    const auto repo = dir.file ( "repo.yml" );
    dir.write ( installed, "chord_threshold_ms: 75\n" );
    ScopedResolutionPaths paths { pi.string(), installed.string(), repo.string() };
    hemiola::settings::resetCache();
    ASSERT_TRUE ( hemiola::settings::reload() );

    std::atomic<int> applied { 0 };
    std::atomic<int> threshold { 0 };
    hemiola::SettingsWatcher watcher (
        [&] ( const YAML::Node& node ) {
            threshold = node ["chord_threshold_ms"].as<int>();
            applied.fetch_add ( 1 );
            return true;
        },
        std::chrono::milliseconds ( 10 ) );
    watcher.start();
    ASSERT_EQ ( applied.load(), 1 );
    EXPECT_EQ ( threshold.load(), 75 );

    dir.write ( pi, "chord_threshold_ms: 150\n" );
    ASSERT_TRUE ( waitUntil ( [&] { return applied.load() >= 2; } ) );
    EXPECT_EQ ( threshold.load(), 150 );
    EXPECT_EQ ( hemiola::settings::path(), pi.string() );

    std::filesystem::remove ( pi );
    ASSERT_TRUE ( waitUntil ( [&] { return applied.load() >= 3; } ) );
    EXPECT_EQ ( threshold.load(), 75 );
    EXPECT_EQ ( hemiola::settings::path(), installed.string() );
    watcher.stop();
}
