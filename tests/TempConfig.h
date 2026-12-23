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

#include "Settings.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

/*!
 * @brief Point buildMap at a temporary settings.yml so special-key configuration can be varied
 * without touching the shipped config file.
 */
class TempConfig
{
public:
    explicit TempConfig ( const std::string& contents )
        : m_Dir { std::filesystem::temp_directory_path()
                  / ( "hemiola-test-"
                      + std::to_string (
                          std::chrono::steady_clock::now().time_since_epoch().count() ) ) }
        , m_Original { std::filesystem::current_path() }
    {
        hemiola::settings::resetCache();
        std::filesystem::create_directories ( m_Dir / "config" );
        std::ofstream out { m_Dir / "config/settings.yml" };
        out << contents;
        out.close();
        m_PreviousPath
            = hemiola::settings::setPathForTest ( ( m_Dir / "config/settings.yml" ).string() );
        std::filesystem::current_path ( m_Dir );
    }

    ~TempConfig()
    {
        std::filesystem::current_path ( m_Original );
        std::filesystem::remove_all ( m_Dir );
        hemiola::settings::resetCache();
        hemiola::settings::setPathForTest ( m_PreviousPath );
    }

    TempConfig ( const TempConfig& ) = delete;
    TempConfig& operator= ( const TempConfig& ) = delete;
    TempConfig ( TempConfig&& ) = delete;
    TempConfig& operator= ( TempConfig&& ) = delete;

private:
    std::filesystem::path m_Dir;
    std::filesystem::path m_Original;
    std::string m_PreviousPath;
};
