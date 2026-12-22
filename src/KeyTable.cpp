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

#include <bitset>
#include <cassert>
#include <sstream>
#include <string>

using namespace hemiola;

const hemiola::CharMap& hemiola::KeyTable::defaultCharKeys()
{
    return defaultTable();
}

bool hemiola::KeyTable::isSpecialCharKey ( const unsigned int key )
{
    return key == KEY_ENTER || key == KEY_ESC || key == KEY_BACKSPACE || key == KEY_TAB
           || key == KEY_SPACE || key == KEY_CAPSLOCK || key == KEY_DELETE;
}

hemiola::KeyTable::KeyTable()
    : m_CharKeys { defaultCharKeys() }
    , m_KeyCodeMap {}
{
    buildKeyCodeMap();
}

hemiola::KeyTable::KeyTable ( const CharMap& charMap )
    : m_CharKeys {}
    , m_KeyCodeMap {}
{
    const auto& defaults = defaultCharKeys();
    for ( const auto& [key, keyRep] : defaults ) {
        if ( isSpecialCharKey ( key ) ) {
            m_CharKeys [key] = keyRep;
        }
    }

    for ( const auto& [key, keyRep] : charMap ) {
        if ( defaults.count ( key ) > 0 && !isSpecialCharKey ( key ) ) {
            m_CharKeys [key] = keyRep;
        }
    }

    buildKeyCodeMap();
}

void hemiola::KeyTable::buildKeyCodeMap()
{
    m_KeyCodeMap.clear();
    for ( const auto& [key, keyRep] : m_CharKeys ) {
        m_KeyCodeMap [keyRep] = key;
    }

    for ( const auto& [key, keyRep] : m_ModKeys ) {
        m_KeyCodeMap [keyRep] = key;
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
    unsigned int keyCode = KEY_RESERVED;

    if ( m_KeyCodeMap.count ( keyRep ) > 0 ) {
        keyCode = m_KeyCodeMap.at ( keyRep );
    }

    return keyCode;
}
