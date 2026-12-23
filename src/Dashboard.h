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
#pragma once

#include "KeyTable.h"

#include <yaml-cpp/yaml.h>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace hemiola
{
    namespace dashboard
    {
        struct Response
        {
            int status = 200;
            std::string contentType = "text/html; charset=utf-8";
            std::string body;
        };

        struct ChordRow
        {
            std::string word;
            std::string chord;
        };

        struct SettingsForm
        {
            std::string logLevel;
            std::string threshold;
            std::string dup;
            std::string plural;
            std::string past;
            std::vector<ChordRow> chords;
        };

        struct UnknownSetting
        {
            std::string key;
            std::string renderedValue;
        };

        struct SettingsPaths
        {
            std::string effectivePath;
            std::string targetPath;
        };

        using PathProvider = std::function<SettingsPaths()>;

        class Dashboard
        {
        public:
            explicit Dashboard ( std::shared_ptr<KeyTable> keyTable,
                                 PathProvider pathProvider = {} );

            Response handleGet();
            Response handlePost ( const std::string& formBody );

        private:
            struct LoadedPage
            {
                bool ok = false;
                std::string error;
                std::string effectivePath;
                std::string effectiveBytes;
                std::string targetPath;
                std::string token;
                SettingsForm form;
                std::vector<UnknownSetting> unknownKeys;
            };

            struct DiskSnapshot
            {
                std::string token;
                std::string effectiveBytes;
                std::string targetPath;
            };

            enum class SaveOutcome
            {
                Saved,
                Stale,
                Error,
            };

            SettingsPaths resolvePaths() const;
            LoadedPage loadPage();

            /*!
             * @brief Build an opaque version token for the settings form.
             *
             * The token is hex-encoded length-prefixed data: the version tag
             * "hemiola-settings-v1", the effective file bytes, a one-byte save-target
             * existence flag, and the save-target bytes when present. It detects changes
             * only; it is not a hash or a secret.
             */
            std::optional<std::string> makeToken ( const std::string& effectiveBytes,
                                                   const std::string& targetPath ) const;
            std::optional<DiskSnapshot> currentDiskSnapshot() const;

            std::string writeSettingsFile ( const SettingsForm& form,
                                            const YAML::Node& effectiveNode ) const;
            SaveOutcome saveAtomically ( const std::string& targetPath,
                                         const std::string& contents,
                                         const std::string& expectedToken,
                                         std::string& error ) const;

            std::shared_ptr<KeyTable> m_KeyTable;
            PathProvider m_PathProvider;
            std::mutex m_Mutex;
        };
    }  // namespace dashboard
}  // namespace hemiola
