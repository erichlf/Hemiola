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

#include "Logger.h"

#include <fstream>
#include <mutex>
#include <optional>
#include <string>

namespace
{
    std::mutex cacheMutex;
    std::optional<YAML::Node> cachedSettings;
    std::optional<std::string> pathOverride;

    std::string resolvePath()
    {
        if ( pathOverride ) {
            return *pathOverride;
        }
        std::ifstream installed { HEMIOLA_CONFIG_PATH };
        if ( installed.good() ) {
            return HEMIOLA_CONFIG_PATH;
        }
        return "config/settings.yml";
    }
}

std::string hemiola::settings::path()
{
    std::lock_guard<std::mutex> lock { cacheMutex };
    return resolvePath();
}

YAML::Node hemiola::settings::load()
{
    std::lock_guard<std::mutex> lock { cacheMutex };
    if ( !cachedSettings ) {
        cachedSettings = YAML::LoadFile ( resolvePath() );
    }
    return YAML::Clone ( *cachedSettings );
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

std::chrono::milliseconds hemiola::chordThresholdFromSettings (
    const std::function<YAML::Node()>& load )
{
    constexpr auto defaultThreshold = std::chrono::milliseconds ( 50 );
    try {
        const auto config = load();
        const auto node = config ["chord_threshold_ms"];
        if ( !node || !node.IsScalar() ) {
            LOG ( WARN, "Invalid chord_threshold_ms; using 50 ms" );
            return defaultThreshold;
        }
        const auto text = node.as<std::string>();
        std::size_t consumed = 0;
        const auto value = std::stoll ( text, &consumed );
        const auto maxDuration = std::chrono::steady_clock::duration::max();
        const auto maxThreshold
            = std::chrono::duration_cast<std::chrono::milliseconds> ( maxDuration ).count();
        if ( consumed != text.size() || value <= 0 || value > maxThreshold ) {
            LOG ( WARN, "Invalid chord_threshold_ms; using 50 ms" );
            return defaultThreshold;
        }
        return std::chrono::milliseconds ( value );
    } catch ( ... ) {
        LOG ( WARN, "Invalid chord_threshold_ms; using 50 ms" );
        return defaultThreshold;
    }
}
