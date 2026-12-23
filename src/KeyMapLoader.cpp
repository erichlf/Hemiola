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
#include <cstddef>
#include <exception>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace hemiola;

namespace
{
    // dumpkeys -n may prefix a keysym action code with '+', e.g. '+0x0061'.
    constexpr char kKeysymPrefix = '+';

    // dumpkeys -n keysym action codes may carry the 0x0B00 marker bits, which must be
    // cleared before reading the ASCII value (matching the logkeys parser note).
    constexpr unsigned long kKeysymMarker = 0x0B00ul;

    // Linux keysyms encode printable ASCII (0x20..0x7e) and Latin-1 (0xa0..0xff) directly;
    // 0x01000000..0x0110ffff carry a Unicode codepoint in the low 24 bits.
    constexpr unsigned long kUnicodeKeysymMin = 0x01000000ul;
    constexpr unsigned long kUnicodeKeysymMax = 0x0110fffful;
    constexpr unsigned long kCodepointMax = 0x10fffful;
    constexpr unsigned long kSurrogateMin = 0xd800ul;
    constexpr unsigned long kSurrogateMax = 0xdffful;

    constexpr std::size_t kMinPrintableEntries = 30;
    constexpr std::chrono::milliseconds kDiscoveryTimeout { 5000 };

    std::optional<unsigned long> parseUnsigned ( const std::string& token, const int base )
    {
        try {
            std::size_t consumed = 0;
            const unsigned long value = std::stoul ( token, &consumed, base );
            if ( consumed != token.size() ) {
                return std::nullopt;
            }
            return value;
        } catch ( const std::invalid_argument& ) {
            return std::nullopt;
        } catch ( const std::out_of_range& ) {
            return std::nullopt;
        }
    }

    std::optional<std::string> keysymToUtf8 ( unsigned long value )
    {
        unsigned long codepoint = 0;
        if ( value >= kUnicodeKeysymMin && value <= kUnicodeKeysymMax ) {
            codepoint = value & 0x00fffffful;
        } else {
            if ( ( value & kKeysymMarker ) == kKeysymMarker ) {
                value &= ~kKeysymMarker;
            }
            if ( value >= 0x20ul && value <= 0x7eul ) {
                codepoint = value;
            } else if ( value >= 0xa0ul && value <= 0xfful ) {
                codepoint = value;
            } else {
                return std::nullopt;
            }
        }

        // Reject C0 and C1 control characters on every branch.
        if ( codepoint < 0x20ul || ( codepoint >= 0x7ful && codepoint <= 0x9ful ) ) {
            return std::nullopt;
        }
        if ( codepoint > kCodepointMax
             || ( codepoint >= kSurrogateMin && codepoint <= kSurrogateMax ) ) {
            return std::nullopt;
        }

        std::string utf8;
        if ( codepoint <= 0x7ful ) {
            utf8.push_back ( static_cast<char> ( codepoint ) );
        } else if ( codepoint <= 0x7fful ) {
            utf8.push_back ( static_cast<char> ( 0xc0ul | ( codepoint >> 6 ) ) );
            utf8.push_back ( static_cast<char> ( 0x80ul | ( codepoint & 0x3ful ) ) );
        } else if ( codepoint <= 0xfffful ) {
            utf8.push_back ( static_cast<char> ( 0xe0ul | ( codepoint >> 12 ) ) );
            utf8.push_back ( static_cast<char> ( 0x80ul | ( ( codepoint >> 6 ) & 0x3ful ) ) );
            utf8.push_back ( static_cast<char> ( 0x80ul | ( codepoint & 0x3ful ) ) );
        } else {
            utf8.push_back ( static_cast<char> ( 0xf0ul | ( codepoint >> 18 ) ) );
            utf8.push_back ( static_cast<char> ( 0x80ul | ( ( codepoint >> 12 ) & 0x3ful ) ) );
            utf8.push_back ( static_cast<char> ( 0x80ul | ( ( codepoint >> 6 ) & 0x3ful ) ) );
            utf8.push_back ( static_cast<char> ( 0x80ul | ( codepoint & 0x3ful ) ) );
        }
        return utf8;
    }
}  // namespace

CharMap hemiola::parseDumpkeys ( const std::string& output )
{
    CharMap result;
    std::istringstream lines ( output );
    std::string line;

    while ( std::getline ( lines, line ) ) {
        if ( !line.empty() && line.back() == '\r' ) {
            line.pop_back();
        }

        if ( line.compare ( 0, 7, "keycode" ) != 0 ) {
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
             || std::isdigit ( static_cast<unsigned char> ( keyToken.front() ) ) == 0 ) {
            continue;
        }

        const auto keyValue = parseUnsigned ( keyToken, 10 );
        if ( !keyValue || *keyValue > std::numeric_limits<unsigned int>::max() ) {
            continue;
        }

        std::istringstream right ( line.substr ( equalPos + 1 ) );
        std::string valueToken;
        if ( !( right >> valueToken ) ) {
            continue;
        }

        if ( valueToken.front() == kKeysymPrefix ) {
            valueToken.erase ( valueToken.begin() );
        }
        if ( valueToken.size() < 3 || valueToken [0] != '0'
             || ( valueToken [1] != 'x' && valueToken [1] != 'X' ) ) {
            continue;
        }

        const auto parsedValue = parseUnsigned ( valueToken, 16 );
        if ( !parsedValue ) {
            continue;
        }

        const auto symbol = keysymToUtf8 ( *parsedValue );
        if ( !symbol ) {
            continue;
        }

        result [static_cast<unsigned int> ( *keyValue )] = *symbol;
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

    CharMap filtered;
    for ( const auto& [key, keyRep] : parsed ) {
        if ( KeyTable::isPrintableCharKey ( key ) ) {
            filtered [key] = keyRep;
        }
    }

    if ( filtered.size() < kMinPrintableEntries ) {
        LOG ( WARN,
              "Keymap discovery failed: fewer than {} printable entries in the US key set "
              "(entries: {})",
              kMinPrintableEntries,
              filtered.size() );
        return std::nullopt;
    }

    std::string missingLetters;
    for ( char letter = 'a'; letter <= 'z'; ++letter ) {
        const bool found
            = std::any_of ( filtered.begin(), filtered.end(), [letter] ( const auto& entry ) {
                  return entry.second.size() == 1 && entry.second [0] == letter;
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
    return discoverKeyMap ( COMMAND_STR_DUMPKEYS, kDiscoveryTimeout );
}

std::optional<CharMap> hemiola::discoverKeyMap ( const std::string& command,
                                                 const std::chrono::milliseconds timeout )
{
    try {
        const std::string output = execute ( command, timeout );
        return buildKeyMap ( output );
    } catch ( const ExecutionException& exc ) {
        LOG ( ERROR,
              "Failed to execute dumpkeys (code {}): {} (entries: 0)",
              exc.code(),
              exc.what() );
        return std::nullopt;
    } catch ( const std::exception& exc ) {
        LOG ( ERROR, "Keymap discovery failed: {} (entries: 0)", exc.what() );
        return std::nullopt;
    } catch ( ... ) {
        LOG ( ERROR, "Keymap discovery failed: unknown error (entries: 0)" );
        return std::nullopt;
    }
}
