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

#include <cctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace hemiola
{
    namespace detail
    {
        inline std::string toLower ( std::string_view text )
        {
            std::string lowered;
            lowered.reserve ( text.size() );
            for ( const auto character : text ) {
                lowered.push_back ( static_cast<char> (
                    std::tolower ( static_cast<unsigned char> ( character ) ) ) );
            }
            return lowered;
        }

        inline bool fileExists ( const std::string& path )
        {
            std::error_code ec;
            return std::filesystem::exists ( path, ec );
        }

        inline std::vector<std::string> utf8Characters ( std::string_view text )
        {
            std::vector<std::string> characters;
            for ( std::size_t i = 0; i < text.size(); ) {
                const auto lead = static_cast<unsigned char> ( text [i] );
                std::size_t length = 1;
                if ( ( lead & 0xe0u ) == 0xc0u ) {
                    length = 2;
                } else if ( ( lead & 0xf0u ) == 0xe0u ) {
                    length = 3;
                } else if ( ( lead & 0xf8u ) == 0xf0u ) {
                    length = 4;
                }
                if ( i + length > text.size() ) {
                    length = 1;
                }
                characters.emplace_back ( text.substr ( i, length ) );
                i += length;
            }
            return characters;
        }
    }  // namespace detail
}  // namespace hemiola
