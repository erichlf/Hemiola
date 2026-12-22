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
#include "KeyMapLoader.h"

#include "Exceptions.h"
#include "Logger.h"
#include "Utils.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <sstream>

using namespace hemiola;

CharMap hemiola::parseDumpkeys ( const std::string& output )
{
    CharMap result;
    std::istringstream lines ( output );
    std::string line;

    while ( std::getline ( lines, line ) ) {
        if ( !line.empty() && line.back() == '\r' ) {
            line.pop_back();
        }

        if ( line.compare ( 0, 7, "keycode" ) != 0 || line.size() <= 7
             || std::isspace ( static_cast<unsigned char>( line [7] ) ) == 0 ) {
            continue;
        }

        const auto equalPos = line.find ( '=' );
        if ( equalPos == std::string::npos ) {
            continue;
        }

        std::istringstream left ( line.substr ( 0, equalPos ) );
        std::string keyword;
        std::string keyToken;
        std::string extra;
        if ( !( left >> keyword >> keyToken ) || keyword != "keycode" || ( left >> extra ) ) {
            continue;
        }

        if ( keyToken.empty()
             || !std::all_of ( keyToken.begin(), keyToken.end(), [] ( unsigned char c ) {
                    return std::isdigit ( c ) != 0;
                } ) ) {
            continue;
        }

        unsigned long keyValue = 0;
        try {
            std::size_t consumed = 0;
            keyValue = std::stoul ( keyToken, &consumed );
            if ( consumed != keyToken.size() ) {
                continue;
            }
        } catch ( ... ) {
            continue;
        }

        std::istringstream right ( line.substr ( equalPos + 1 ) );
        std::string valueToken;
        if ( !( right >> valueToken ) ) {
            continue;
        }

        if ( valueToken.front() == '+' ) {
            valueToken.erase ( valueToken.begin() );
        }
        if ( valueToken.size() < 3 || valueToken [0] != '0'
             || ( valueToken [1] != 'x' && valueToken [1] != 'X' ) ) {
            continue;
        }

        unsigned long value = 0;
        try {
            std::size_t consumed = 0;
            value = std::stoul ( valueToken, &consumed, 16 );
            if ( consumed != valueToken.size() ) {
                continue;
            }
        } catch ( ... ) {
            continue;
        }

        if ( ( value & 0x0B00ul ) == 0x0B00ul ) {
            value &= ~0x0B00ul;
        }
        if ( value < 0x20ul || value > 0x7eul ) {
            continue;
        }

        result [static_cast<unsigned int>( keyValue )] = std::string ( 1, static_cast<char>( value ) );
    }

    return result;
}

std::optional<CharMap> hemiola::buildKeyMap ( const std::string& output )
{
    const CharMap parsed = parseDumpkeys ( output );
    if ( parsed.empty() ) {
        LOG ( WARN, "Keymap discovery failed: no base level entries parsed (entries: 0)" );
        return std::nullopt;
    }

    const CharMap& defaults = KeyTable::defaultCharKeys();
    CharMap filtered;
    for ( const auto& [key, keyRep] : parsed ) {
        if ( defaults.count ( key ) > 0 && !KeyTable::isSpecialCharKey ( key ) ) {
            filtered [key] = keyRep;
        }
    }

    if ( filtered.size() < 30 ) {
        LOG ( WARN,
              "Keymap discovery failed: fewer than 30 printable entries in the US key set "
              "(entries: {})",
              filtered.size() );
        return std::nullopt;
    }

    std::string missingLetters;
    for ( char letter = 'a'; letter <= 'z'; ++letter ) {
        const bool found = std::any_of ( filtered.begin(), filtered.end(),
                                         [letter] ( const auto& entry ) {
                                             return entry.second.size() == 1
                                                    && entry.second [0] == letter;
                                         } );
        if ( !found ) {
            missingLetters += letter;
        }
    }

    if ( !missingLetters.empty() ) {
        LOG ( WARN,
              "Keymap discovery failed: missing base letters '{}' (entries: {})",
              missingLetters,
              filtered.size() );
        return std::nullopt;
    }

    LOG ( INFO, "Discovered keymap with {} printable entries", filtered.size() );
    return filtered;
}

std::optional<CharMap> hemiola::discoverKeyMap()
{
    std::string output;
    try {
        output = execute ( COMMAND_STR_DUMPKEYS );
    } catch ( const ExecutionException& exc ) {
        LOG ( ERROR, "Failed to run dumpkeys: {} (entries: 0)", exc.what() );
        return std::nullopt;
    } catch ( const std::exception& exc ) {
        LOG ( ERROR, "Failed to run dumpkeys: {} (entries: 0)", exc.what() );
        return std::nullopt;
    } catch ( ... ) {
        LOG ( ERROR, "Failed to run dumpkeys: unknown error (entries: 0)" );
        return std::nullopt;
    }

    return buildKeyMap ( output );
}
