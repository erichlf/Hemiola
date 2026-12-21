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
#include "KeyChords.h"

#include "Logger.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <vector>

using namespace hemiola;

static std::string configPath()
{
    std::ifstream installed { HEMIOLA_CONFIG_PATH };
    if ( installed.good() ) {
        return HEMIOLA_CONFIG_PATH;
    }
    return "config/settings.yml";
}

const static unsigned int DEFAULT_DUP { KEY_EQUAL };
const static unsigned int DEFAULT_PLURAL { KEY_SEMICOLON };
const static unsigned int DEFAULT_PAST { KEY_COMMA };
const static char SEPARATOR { '+' };

hemiola::KeyChords::KeyChords ( std::shared_ptr<KeyTable> keyTable )
    : m_ChordMap {}
    , m_Dup { KEY_RESERVED }
    , m_Plural { KEY_RESERVED }
    , m_Past { KEY_RESERVED }
    , m_KeyTable ( keyTable )
{}

void hemiola::KeyChords::buildMap()
{
    auto config = YAML::LoadFile ( configPath() );

    if ( config ["dup"] ) {
        m_Dup = m_KeyTable->getKeyCode ( config ["dup"].as<std::string>() );
    }

    if ( config ["plural"] ) {
        m_Plural = m_KeyTable->getKeyCode ( config ["plural"].as<std::string>() );
    }

    if ( config ["past"] ) {
        m_Past = m_KeyTable->getKeyCode ( config ["past"].as<std::string>() );
    }

    if ( m_Dup == KEY_RESERVED ) {
        LOG ( DEBUG, "Using default dup key" );
        m_Dup = DEFAULT_DUP;
    }

    if ( m_Plural == KEY_RESERVED ) {
        LOG ( DEBUG, "Using default plural key" );
        m_Plural = DEFAULT_PLURAL;
    }

    if ( m_Past == KEY_RESERVED ) {
        LOG ( DEBUG, "Using default past key" );
        m_Past = DEFAULT_PAST;
    }

    if ( config ["chords"] && config ["chords"].IsMap() ) {
        for ( auto it = config ["chords"].begin(); it != config ["chords"].end(); ++it ) {
            const auto key = it->first;
            const auto value = it->second;
            if ( key.Type() == YAML::NodeType::Scalar && value.Type() == YAML::NodeType::Scalar ) {
                // TODO parse the value
                auto chord = parseChord ( value.as<std::string>() );
                if ( !chord.empty() && m_ChordMap.count ( chord ) == 0 ) {
                    m_ChordMap [chord] = key.as<std::string>();
                } else if ( !chord.empty() ) {
                    LOG ( WARN,
                          "The provided chord ({}) clashes with another chord ({}).",
                          key.as<std::string>(),
                          m_ChordMap.at ( chord ) );
                }
            } else {
                LOG ( WARN, "Nested chords are not supported." );
            }
        }
    }
}

static constexpr unsigned int SPECIAL_DUP = 0x10000u;
static constexpr unsigned int SPECIAL_PLURAL = 0x10001u;
static constexpr unsigned int SPECIAL_PAST = 0x10002u;

static unsigned int specialCodeForName ( const std::string& name )
{
    if ( name == "dup" ) {
        return SPECIAL_DUP;
    }
    if ( name == "plural" ) {
        return SPECIAL_PLURAL;
    }
    if ( name == "past" ) {
        return SPECIAL_PAST;
    }
    return 0;
}

std::set<unsigned int> hemiola::KeyChords::parseChord ( std::string chord )
{
    // remove all white space
    chord.erase ( std::remove_if ( chord.begin(), chord.end(), ::isspace ), chord.end() );

    std::vector<std::string> segments;
    std::size_t start = 0;
    for ( auto sep = chord.find ( SEPARATOR ); sep != std::string::npos;
          sep = chord.find ( SEPARATOR, start ) ) {
        segments.push_back ( chord.substr ( start, sep - start ) );
        start = sep + 1;
    }
    segments.push_back ( chord.substr ( start ) );

    std::set<unsigned int> chordSet;
    // empty spaces have been removed so don't worry about them
    for ( auto c : segments.front() ) {
        const auto key = m_KeyTable->getKeyCode ( std::string { c } );
        unsigned int code = 0;
        // only convert to special code when this key maps to exactly one configured special
        unsigned int matches = 0;
        if ( m_Dup != KEY_RESERVED && key == m_Dup ) {
            code = SPECIAL_DUP;
            ++matches;
        }
        if ( m_Plural != KEY_RESERVED && key == m_Plural ) {
            code = SPECIAL_PLURAL;
            ++matches;
        }
        if ( m_Past != KEY_RESERVED && key == m_Past ) {
            code = SPECIAL_PAST;
            ++matches;
        }
        chordSet.insert ( matches == 1 ? code : key );
    }

    for ( std::size_t i = 1; i < segments.size(); ++i ) {
        auto special = segments [i];
        std::transform ( special.begin(), special.end(), special.begin(), [] ( unsigned char c ) {
            return std::tolower ( c );
        } );

        const auto code = specialCodeForName ( special );
        if ( code != 0 ) {
            chordSet.insert ( code );
        } else {
            LOG ( WARN, "Unknown special in chord: {}", segments [i] );
        }
    }

    return chordSet;
}

std::string hemiola::KeyChords::specialName ( unsigned int key ) const
{
    // Deterministic first match for pressed-key behavior. Parse/match keeps names
    // distinct via per-name special codes even when specials share a physical key.
    if ( m_Dup != KEY_RESERVED && key == m_Dup ) {
        return "dup";
    }
    if ( m_Plural != KEY_RESERVED && key == m_Plural ) {
        return "plural";
    }
    if ( m_Past != KEY_RESERVED && key == m_Past ) {
        return "past";
    }
    return "";
}

std::string hemiola::KeyChords::getWord ( const std::string& chord )
{
    auto chordSet = parseChord ( chord );
    return ( chordSet.empty() || m_ChordMap.count ( chordSet ) > 0 ) ? m_ChordMap [chordSet]
                                                                     : chord;
}
