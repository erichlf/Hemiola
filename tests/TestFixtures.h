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

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

namespace hemiola
{
    namespace test
    {
        inline std::string readFile ( const std::filesystem::path& path )
        {
            std::ifstream in ( path, std::ios::binary );
            return std::string ( std::istreambuf_iterator<char> ( in ),
                                 std::istreambuf_iterator<char>() );
        }

        inline void writeFile ( const std::filesystem::path& path, const std::string& contents )
        {
            if ( !path.parent_path().empty() ) {
                std::filesystem::create_directories ( path.parent_path() );
            }
            std::ofstream out ( path, std::ios::binary );
            out << contents;
        }

        class TempDir
        {
        public:
            explicit TempDir ( std::string prefix = "hemiola-test-" )
                : m_Path { std::filesystem::temp_directory_path()
                           / ( std::move ( prefix ) + uniqueSuffix() ) }
            {
                std::filesystem::create_directories ( m_Path );
            }

            ~TempDir()
            {
                std::error_code ec;
                std::filesystem::remove_all ( m_Path, ec );
            }

            TempDir ( const TempDir& ) = delete;
            TempDir& operator= ( const TempDir& ) = delete;
            TempDir ( TempDir&& ) = delete;
            TempDir& operator= ( TempDir&& ) = delete;

            std::filesystem::path root() const { return m_Path; }

            std::filesystem::path file ( const std::string& name ) const { return m_Path / name; }

            void write ( const std::filesystem::path& path, const std::string& contents ) const
            {
                writeFile ( path, contents );
            }

        private:
            static std::string uniqueSuffix()
            {
                static std::atomic<unsigned long> sequence { 0 };
                return std::to_string (
                           std::chrono::steady_clock::now().time_since_epoch().count() )
                       + "-"
                       + std::to_string ( sequence.fetch_add ( 1, std::memory_order_relaxed ) );
            }

            std::filesystem::path m_Path;
        };

        class TempTree : public TempDir
        {
        public:
            TempTree()
                : TempDir ( "hemiola-dashboard-test-" )
            {
                std::filesystem::create_directories ( piDir() );
            }

            ~TempTree()
            {
                std::error_code ec;
                std::filesystem::permissions ( piDir(),
                                               std::filesystem::perms::owner_all
                                                   | std::filesystem::perms::group_all
                                                   | std::filesystem::perms::others_all,
                                               std::filesystem::perm_options::replace,
                                               ec );
            }

            std::filesystem::path piDir() const { return root() / "pi"; }
            std::filesystem::path pi() const { return piDir() / "settings.yml"; }
            std::filesystem::path installed() const { return root() / "installed.yml"; }
            std::filesystem::path repo() const { return root() / "repo" / "settings.yml"; }
        };

        class ScopedResolutionPaths
        {
        public:
            explicit ScopedResolutionPaths ( const hemiola::settings::ResolutionPaths& paths )
                : m_PreviousPath { hemiola::settings::setPathForTest ( "" ) }
                , m_PreviousPaths { hemiola::settings::setResolutionPathsForTest ( paths ) }
            {
                hemiola::settings::resetCache();
            }

            ScopedResolutionPaths ( const std::string& pi,
                                    const std::string& installed,
                                    const std::string& repo )
                : ScopedResolutionPaths (
                      hemiola::settings::ResolutionPaths { pi, installed, repo } )
            {}

            ~ScopedResolutionPaths()
            {
                hemiola::settings::setPathForTest ( m_PreviousPath );
                hemiola::settings::setResolutionPathsForTest ( m_PreviousPaths );
                hemiola::settings::resetCache();
            }

            ScopedResolutionPaths ( const ScopedResolutionPaths& ) = delete;
            ScopedResolutionPaths& operator= ( const ScopedResolutionPaths& ) = delete;

        private:
            std::string m_PreviousPath;
            hemiola::settings::ResolutionPaths m_PreviousPaths;
        };

        class ScopedCurrentPath
        {
        public:
            explicit ScopedCurrentPath ( const std::filesystem::path& path )
                : m_Previous { std::filesystem::current_path() }
            {
                std::filesystem::current_path ( path );
            }

            ~ScopedCurrentPath()
            {
                std::error_code ec;
                std::filesystem::current_path ( m_Previous, ec );
            }

            ScopedCurrentPath ( const ScopedCurrentPath& ) = delete;
            ScopedCurrentPath& operator= ( const ScopedCurrentPath& ) = delete;

        private:
            std::filesystem::path m_Previous;
        };

        class ScopedSettingsPath
        {
        public:
            explicit ScopedSettingsPath ( const std::string& path )
                : m_Previous ( hemiola::settings::setPathForTest ( path ) )
            {}

            ~ScopedSettingsPath() { hemiola::settings::setPathForTest ( m_Previous ); }

            ScopedSettingsPath ( const ScopedSettingsPath& ) = delete;
            ScopedSettingsPath& operator= ( const ScopedSettingsPath& ) = delete;

        private:
            std::string m_Previous;
        };
    }  // namespace test
}  // namespace hemiola
