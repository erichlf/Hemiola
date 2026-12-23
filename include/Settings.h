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
#pragma once

#include <yaml-cpp/yaml.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace hemiola
{
    /*!
     * @brief default chord threshold used when settings omit or invalidate the value
     */
    inline constexpr std::chrono::milliseconds kDefaultChordThreshold { 100 };

    /*!
     * @brief default log level name used when settings omit or invalidate log_level
     */
    inline constexpr const char* kDefaultLogLevel = "info";

    namespace settings
    {
        struct ResolutionPaths
        {
            std::string pi;
            std::string installed;
            std::string repo;
        };

        std::string path();
        // Dashboard save target: the test override when set, else the Pi settings file
        std::string savePath();
        // Caches the first successful parse and retries the file after a failure
        YAML::Node load();
        // Production reload: reparses the resolved file, replacing the cache only on success
        bool reload();
        // Test-only: production code must never call this
        void resetCache();
        // Test-only: points path() and savePath() at a temporary file and returns the previous
        // override (empty when none was set). Passing an empty path clears the override.
        std::string setPathForTest ( const std::string& path );
        // Test-only: points the resolution candidates at temporary files and returns the
        // previously effective candidates. Empty fields keep the production default for that
        // slot; an all-empty argument restores all production defaults. savePath() uses the
        // single-path override from setPathForTest when set, otherwise the Pi candidate.
        ResolutionPaths setResolutionPathsForTest ( const ResolutionPaths& paths );
    }

    /*!
     * @brief parse chord_threshold_ms text with the runtime acceptance rule
     * @return the threshold, or an empty result when the value is invalid
     */
    std::optional<std::chrono::milliseconds> parseChordThresholdMs ( std::string_view text );

    /*!
     * @brief read chord_threshold_ms from settings, warning and using the 100 ms default when
     * invalid
     * @param load returns the loaded settings node; failures keep the default from
     * kDefaultChordThreshold
     */
    std::chrono::milliseconds chordThresholdFromSettings (
        const std::function<YAML::Node()>& load );

    /*!
     * @brief Watch the resolved settings file and reload when its path or contents change
     */
    class SettingsWatcher
    {
    public:
        using Apply = std::function<bool ( const YAML::Node& )>;

        explicit SettingsWatcher ( Apply apply,
                                   std::chrono::milliseconds interval
                                   = std::chrono::milliseconds ( 1000 ) );
        ~SettingsWatcher();

        SettingsWatcher ( const SettingsWatcher& ) = delete;
        SettingsWatcher& operator= ( const SettingsWatcher& ) = delete;

        /*!
         * @brief Record the current file state and start the polling thread
         */
        void start();

        /*!
         * @brief Stop and join the polling thread
         */
        void stop();

        /*!
         * @brief Check once for a change
         * @return true only when a reload was applied; false for no change or a failed reload
         */
        bool pollOnce();

    private:
        struct FileState
        {
            std::string path;
            bool exists = false;
            std::filesystem::file_time_type mtime {};
            std::uintmax_t size = 0;
        };

        FileState currentState() const;

        Apply m_Apply;
        std::chrono::milliseconds m_Interval;
        FileState m_LastState;
        bool m_HasState = false;
        std::atomic<bool> m_Stop { false };
        std::mutex m_LoopMutex;
        std::condition_variable m_LoopCv;
        std::thread m_Thread;
    };
}
