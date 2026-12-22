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

#include <optional>
#include <string>

namespace hemiola
{
    /*!
     * @brief parse base level printable entries from dumpkeys -n output
     * @param output the output of dumpkeys -n
     * @return map of key code to one character string
     */
    CharMap parseDumpkeys ( const std::string& output );

    /*!
     * @brief build and validate a discovered key map from dumpkeys -n output
     * @param output the output of dumpkeys -n
     * @return the filtered key map or an empty optional when fallback is needed
     */
    std::optional<CharMap> buildKeyMap ( const std::string& output );

    /*!
     * @brief discover the system key map by running dumpkeys
     * @return the filtered key map or an empty optional on failure
     */
    std::optional<CharMap> discoverKeyMap();
}  // namespace hemiola
