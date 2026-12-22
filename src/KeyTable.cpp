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
#include "KeyTable.h"

/* a lot of this code was stolen from https://github.com/kernc/logkeys but then modified */

#include "KeyboardEvents.h"
#include "Logger.h"
#include "Utils.h"

#include <algorithm>
#include <bitset>
#include <cassert>
#include <sstream>
#include <string>

using namespace hemiola;

namespace
{
    const std::unordered_map<unsigned int, std::string>& specialCharKeys()
    {
        static const std::unordered_map<unsigned int, std::string> placeholders = {
            { KEY_ENTER, "<ENTER/>" },          // Keyboard Return (ENTER)
            { KEY_ESC, "<ESC/>" },              // Keyboard ESCAPE
            { KEY_BACKSPACE, "<BACKSPACE/>" },  // Keyboard DELETE (Backspace)
            { KEY_TAB, "<TAB/>" },              // Keyboard Tab
            { KEY_SPACE, "<SPACE/>" },          // Keyboard Spacebar
            { KEY_CAPSLOCK, "<CAPSLOCK/>" },    // Keyboard Caps Lock
            { KEY_DELETE, "<DELETE/>" },        // Keyboard Delete Forward
        };
        return placeholders;
    }
}  // namespace

const hemiola::CharMap& hemiola::KeyTable::defaultCharKeys()
{
    static const CharMap charKeys = [] {
        CharMap table = {
            { KEY_A, "a" },  // Keyboard a and A
            { KEY_B, "b" },  // Keyboard b and B
            { KEY_C, "c" },  // Keyboard c and C
            { KEY_D, "d" },  // Keyboard d and D
            { KEY_E, "e" },  // Keyboard e and E
            { KEY_F, "f" },  // Keyboard f and F
            { KEY_G, "g" },  // Keyboard g and G
            { KEY_H, "h" },  // Keyboard h and H
            { KEY_I, "i" },  // Keyboard i and I
            { KEY_J, "j" },  // Keyboard j and J
            { KEY_K, "k" },  // Keyboard k and K
            { KEY_L, "l" },  // Keyboard l and L
            { KEY_M, "m" },  // Keyboard m and M
            { KEY_N, "n" },  // Keyboard n and N
            { KEY_O, "o" },  // Keyboard o and O
            { KEY_P, "p" },  // Keyboard p and P
            { KEY_Q, "q" },  // Keyboard q and Q
            { KEY_R, "r" },  // Keyboard r and R
            { KEY_S, "s" },  // Keyboard s and S
            { KEY_T, "t" },  // Keyboard t and T
            { KEY_U, "u" },  // Keyboard u and U
            { KEY_V, "v" },  // Keyboard v and V
            { KEY_W, "w" },  // Keyboard w and W
            { KEY_X, "x" },  // Keyboard x and X
            { KEY_Y, "y" },  // Keyboard y and Y
            { KEY_Z, "z" },  // Keyboard z and Z

            { KEY_1, "1" },  // Keyboard 1 and !
            { KEY_2, "2" },  // Keyboard 2 and @
            { KEY_3, "3" },  // Keyboard 3 and #
            { KEY_4, "4" },  // Keyboard 4 and $
            { KEY_5, "5" },  // Keyboard 5 and %
            { KEY_6, "6" },  // Keyboard 6 and ^
            { KEY_7, "7" },  // Keyboard 7 and &
            { KEY_8, "8" },  // Keyboard 8 and *
            { KEY_9, "9" },  // Keyboard 9 and (
            { KEY_0, "0" },  // Keyboard 0 and )

            { KEY_MINUS, "-" },       // Keyboard - and _
            { KEY_EQUAL, "=" },       // Keyboard = and +
            { KEY_LEFTBRACE, "[" },   // Keyboard [ and {
            { KEY_RIGHTBRACE, "]" },  // Keyboard ] and }
            { KEY_BACKSLASH, "\\" },  // Keyboard \ and |
            { KEY_SEMICOLON, ";" },   // Keyboard ; and :
            { KEY_APOSTROPHE, "'" },  // Keyboard ' and "
            { KEY_GRAVE, "`" },       // Keyboard ` and ~
            { KEY_COMMA, "," },       // Keyboard , and <
            { KEY_DOT, "." },         // Keyboard . and >
            { KEY_SLASH, "/" },       // Keyboard / and ?
        };

        for ( const auto& [key, placeholder] : specialCharKeys() ) {
            table [key] = placeholder;
        }
        return table;
    }();
    return charKeys;
}

bool hemiola::KeyTable::isSpecialCharKey ( const unsigned int key )
{
    return specialCharKeys().count ( key ) > 0;
}

bool hemiola::KeyTable::isPrintableCharKey ( const unsigned int key )
{
    return defaultCharKeys().count ( key ) > 0 && !isSpecialCharKey ( key );
}

hemiola::KeyTable::KeyTable()
    : m_CharKeys { defaultCharKeys() }
    , m_KeyCodeMap {}
{
    buildKeyCodeMap();
}

hemiola::KeyTable::KeyTable ( const CharMap& charMap )
    : m_CharKeys { defaultCharKeys() }
    , m_KeyCodeMap {}
{
    for ( const auto& [key, keyRep] : charMap ) {
        if ( isPrintableCharKey ( key ) ) {
            m_CharKeys [key] = keyRep;
        }
    }

    buildKeyCodeMap();
}

void hemiola::KeyTable::buildKeyCodeMap()
{
    m_KeyCodeMap.clear();
    for ( const auto& [key, keyRep] : m_CharKeys ) {
        m_KeyCodeMap [keyRep].push_back ( key );
    }

    for ( const auto& [key, keyRep] : m_ModKeys ) {
        m_KeyCodeMap [keyRep].push_back ( key );
    }

    for ( auto& entry : m_KeyCodeMap ) {
        auto& keyCodes = entry.second;
        std::sort ( keyCodes.begin(), keyCodes.end() );
        keyCodes.erase ( std::unique ( keyCodes.begin(), keyCodes.end() ), keyCodes.end() );
    }
}

std::string hemiola::KeyTable::charKeys ( const unsigned int code ) const
{
    try {
        return m_CharKeys.at ( code );
    } catch ( ... ) {
        LOG ( WARN, "Key is not represented as a character: {}", code );
        return "";
    }
}

std::string hemiola::KeyTable::modKeys ( const unsigned int code ) const
{
    try {
        return m_ModKeys.at ( code );
    } catch ( ... ) {
        LOG ( WARN, "Invalid modifier key code: {}", code );
        return "";
    }
}

std::string hemiola::KeyTable::beginModKey ( const uint8_t code ) const
{
    auto key = modKeys ( code );
    return key.empty() ? key : fmt::format ( m_BeginModifierFmt, key );
}

std::string hemiola::KeyTable::endModKey ( const uint8_t code ) const
{
    auto key = modKeys ( code );
    return key.empty() ? key : fmt::format ( m_EndModifierFmt, key );
}

bool hemiola::KeyTable::isTypeModifier (
    const std::string& key,
    std::function<std::string ( const unsigned int )> typePredicate ) const
{
    for ( const auto& [modKey, modString] : m_ModKeys ) {
        if ( typePredicate ( modKey ) == key ) {
            return true;
        }
    }

    return false;
}

uint8_t hemiola::KeyTable::scanToHex ( const unsigned int code ) const
{
    try {
        return m_HexValues.at ( code );
    } catch ( ... ) {
        LOG ( ERROR, "Unknown key code: {}", code );
        return 0x00;
    }
}

uint8_t hemiola::KeyTable::modToHex ( const unsigned int code ) const
{
    try {
        return m_ModifierHex.at ( code );
    } catch ( ... ) {
        LOG ( ERROR, "Unknown modifier key code: {}", code );
        return 0x00;
    }
}

unsigned int hemiola::KeyTable::getKeyCode ( const std::string& keyRep ) const
{
    const auto keyCodes = getKeyCodes ( keyRep );
    return keyCodes.empty() ? KEY_RESERVED : keyCodes.front();
}

std::vector<unsigned int> hemiola::KeyTable::getKeyCodes ( const std::string& keyRep ) const
{
    const auto it = m_KeyCodeMap.find ( keyRep );
    return it == m_KeyCodeMap.end() ? std::vector<unsigned int> {} : it->second;
}
