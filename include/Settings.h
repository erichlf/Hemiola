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

#include <chrono>
#include <functional>
#include <string>

namespace hemiola
{
    namespace settings
    {
        std::string path();
        // Caches the first successful parse and retries the file after a failure
        YAML::Node load();
        // Test-only: production code must never call this
        void resetCache();
        // Test-only: overrides path() and returns the previous override (empty clears it)
        std::string setPathForTest ( const std::string& path );
    }

    /*!
     * @brief read chord_threshold_ms from settings, warning and using 50 ms when invalid
     * @param load returns the loaded settings node; failures keep the 50 ms default
     */
    std::chrono::milliseconds chordThresholdFromSettings (
        const std::function<YAML::Node()>& load );
}
