/*
  MIT License
  Copyright (c) 2021 Erich L Foster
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

#include "Hemiola.h"
#include "InternalHelpers.h"
#include "KeyChords.h"
#include "KeyTable.h"
#include "Logger.h"
#include "SettingsReload.h"

#include <exception>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace
{
    constexpr const char* kPiSettingsPath = "/home/pi/hemiola/settings.yml";
    constexpr const char* kRepoSettingsPath = "config/settings.yml";

    std::mutex cacheMutex;
    std::optional<YAML::Node> cachedSettings;
    std::optional<std::string> pathOverride;

    hemiola::settings::ResolutionPaths defaultPaths()
    {
        return { kPiSettingsPath, HEMIOLA_CONFIG_PATH, kRepoSettingsPath };
    }

    std::optional<hemiola::settings::ResolutionPaths> pathCandidates;

    hemiola::settings::ResolutionPaths currentPaths()
    {
        if ( pathCandidates ) {
            return *pathCandidates;
        }
        return defaultPaths();
    }

    std::string resolvePath()
    {
        if ( pathOverride ) {
            return *pathOverride;
        }
        const auto candidates = currentPaths();
        if ( !candidates.pi.empty() && hemiola::detail::fileExists ( candidates.pi ) ) {
            return candidates.pi;
        }
        if ( !candidates.installed.empty()
             && hemiola::detail::fileExists ( candidates.installed ) ) {
            return candidates.installed;
        }
        return candidates.repo;
    }

    std::optional<std::chrono::milliseconds> thresholdFromSettingsNode ( const YAML::Node& node )
    {
        if ( !node || !node.IsMap() ) {
            return std::nullopt;
        }
        const auto thresholdNode = node ["chord_threshold_ms"];
        if ( !thresholdNode || !thresholdNode.IsScalar() ) {
            return std::nullopt;
        }
        try {
            return hemiola::parseChordThresholdMs ( thresholdNode.as<std::string>() );
        } catch ( ... ) {
            return std::nullopt;
        }
    }
}

std::string hemiola::settings::path()
{
    std::lock_guard<std::mutex> lock { cacheMutex };
    return resolvePath();
}

std::string hemiola::settings::savePath()
{
    std::lock_guard<std::mutex> lock { cacheMutex };
    if ( pathOverride ) {
        return *pathOverride;
    }
    return currentPaths().pi;
}

YAML::Node hemiola::settings::load()
{
    std::lock_guard<std::mutex> lock { cacheMutex };
    if ( !cachedSettings ) {
        cachedSettings = YAML::LoadFile ( resolvePath() );
    }
    return YAML::Clone ( *cachedSettings );
}

bool hemiola::settings::reload()
{
    std::lock_guard<std::mutex> lock { cacheMutex };
    const auto resolved = resolvePath();
    try {
        auto parsed = YAML::LoadFile ( resolved );
        if ( !thresholdFromSettingsNode ( parsed ) ) {
            LOG ( WARN,
                  "Failed to reload settings from {}: missing or invalid chord_threshold_ms",
                  resolved );
            return false;
        }
        cachedSettings = std::move ( parsed );
        return true;
    } catch ( const std::exception& exc ) {
        LOG ( WARN, "Failed to reload settings from {}: {}", resolved, exc.what() );
        return false;
    } catch ( ... ) {
        LOG ( WARN, "Failed to reload settings from {}: unknown error", resolved );
        return false;
    }
}

void hemiola::settings::resetCache()
{
    std::lock_guard<std::mutex> lock { cacheMutex };
    cachedSettings.reset();
}

std::string hemiola::settings::setPathForTest ( const std::string& path )
{
    std::lock_guard<std::mutex> lock { cacheMutex };
    const auto previous = pathOverride.value_or ( "" );
    if ( path.empty() ) {
        pathOverride.reset();
    } else {
        pathOverride = path;
    }
    return previous;
}

hemiola::settings::ResolutionPaths hemiola::settings::setResolutionPathsForTest (
    const ResolutionPaths& paths )
{
    std::lock_guard<std::mutex> lock { cacheMutex };
    const auto previous = currentPaths();
    const auto defaults = defaultPaths();
    pathCandidates = ResolutionPaths {
        paths.pi.empty() ? defaults.pi : paths.pi,
        paths.installed.empty() ? defaults.installed : paths.installed,
        paths.repo.empty() ? defaults.repo : paths.repo,
    };
    if ( paths.pi.empty() && paths.installed.empty() && paths.repo.empty() ) {
        pathCandidates.reset();
    }
    return previous;
}

std::optional<std::chrono::milliseconds> hemiola::parseChordThresholdMs ( std::string_view text )
{
    const std::string valueText { text };
    try {
        std::size_t consumed = 0;
        const auto value = std::stoll ( valueText, &consumed );
        const auto maxDuration = std::chrono::steady_clock::duration::max();
        const auto maxThreshold
            = std::chrono::duration_cast<std::chrono::milliseconds> ( maxDuration ).count();
        if ( consumed != valueText.size() || value <= 0 || value > maxThreshold ) {
            return std::nullopt;
        }
        return std::chrono::milliseconds ( value );
    } catch ( ... ) {
        return std::nullopt;
    }
}

std::chrono::milliseconds hemiola::chordThresholdFromSettings (
    const std::function<YAML::Node()>& load )
{
    auto warnDefault = [] {
        LOG ( WARN,
              "Invalid chord_threshold_ms; using {} ms",
              hemiola::kDefaultChordThreshold.count() );
    };
    try {
        const auto config = load();
        const auto node = config ["chord_threshold_ms"];
        if ( !node || !node.IsScalar() ) {
            warnDefault();
            return hemiola::kDefaultChordThreshold;
        }
        const auto parsed = parseChordThresholdMs ( node.as<std::string>() );
        if ( !parsed ) {
            warnDefault();
            return hemiola::kDefaultChordThreshold;
        }
        return *parsed;
    } catch ( ... ) {
        warnDefault();
        return hemiola::kDefaultChordThreshold;
    }
}

bool hemiola::applyReloadedSettings ( const YAML::Node& node,
                                      const std::shared_ptr<KeyTable>& keyTable,
                                      Hemiola& hemiola )
{
    const auto threshold = thresholdFromSettingsNode ( node );
    if ( !threshold ) {
        LOG ( WARN, "Settings reload rejected: missing or invalid chord_threshold_ms" );
        return false;
    }
    auto newChords = std::make_shared<KeyChords> ( keyTable );
    if ( !newChords->buildMap ( node ) ) {
        return false;
    }
    hemiola.swapSettings ( *threshold, newChords );
    return true;
}

hemiola::SettingsWatcher::SettingsWatcher ( Apply apply, std::chrono::milliseconds interval )
    : m_Apply ( std::move ( apply ) )
    , m_Interval ( interval )
{}

hemiola::SettingsWatcher::~SettingsWatcher()
{
    stop();
}

hemiola::SettingsWatcher::FileState hemiola::SettingsWatcher::currentState() const
{
    FileState state;
    state.path = hemiola::settings::path();
    std::error_code ec;
    state.exists = std::filesystem::exists ( state.path, ec );
    if ( state.exists ) {
        state.mtime = std::filesystem::last_write_time ( state.path, ec );
        state.size = std::filesystem::file_size ( state.path, ec );
    }
    return state;
}

void hemiola::SettingsWatcher::start()
{
    if ( m_Thread.joinable() ) {
        return;
    }
    m_Stop.store ( false );
    m_HasState = false;
    pollOnce();
    m_Thread = std::thread ( [this] {
        while ( !m_Stop.load() ) {
            pollOnce();
            std::unique_lock<std::mutex> lock ( m_LoopMutex );
            m_LoopCv.wait_for ( lock, m_Interval, [this] { return m_Stop.load(); } );
        }
    } );
}

void hemiola::SettingsWatcher::stop()
{
    m_Stop.store ( true );
    m_LoopCv.notify_all();
    if ( m_Thread.joinable() ) {
        m_Thread.join();
    }
}

bool hemiola::SettingsWatcher::pollOnce()
{
    const auto state = currentState();
    if ( m_HasState && state.path == m_LastState.path && state.exists == m_LastState.exists
         && state.mtime == m_LastState.mtime && state.size == m_LastState.size ) {
        return false;
    }
    m_LastState = state;
    m_HasState = true;

    if ( !hemiola::settings::reload() ) {
        LOG ( WARN, "Settings reload failed; keeping previous settings in service" );
        return false;
    }

    try {
        const auto node = hemiola::settings::load();
        if ( m_Apply && !m_Apply ( node ) ) {
            LOG ( WARN, "Settings reload failed to build chord map; keeping previous settings" );
            return false;
        }
        LOG ( INFO, "Reloaded settings from {}", state.path );
        return true;
    } catch ( const std::exception& exc ) {
        LOG ( WARN, "Settings reload failed: {}; keeping previous settings", exc.what() );
        return false;
    } catch ( ... ) {
        LOG ( WARN, "Settings reload failed; keeping previous settings" );
        return false;
    }
}
