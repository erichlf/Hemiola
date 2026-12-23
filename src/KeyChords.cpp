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
#include "Settings.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <vector>

using namespace hemiola;

const static char SEPARATOR { '+' };

static constexpr unsigned int SPECIAL_DUP { 0x10000u };
static constexpr unsigned int SPECIAL_PLURAL { 0x10001u };
static constexpr unsigned int SPECIAL_PAST { 0x10002u };

struct SpecialDef
{
    const char* name;
    unsigned int code;
    unsigned int defaultKey;
    const char* defaultMarker;
};

static const std::array<SpecialDef, 3> SPECIALS { {
    { "dup", SPECIAL_DUP, KEY_EQUAL, "=" },
    { "plural", SPECIAL_PLURAL, KEY_SEMICOLON, ";" },
    { "past", SPECIAL_PAST, KEY_COMMA, "," },
} };

static unsigned int specialCodeForName ( const std::string& name )
{
    for ( const auto& special : SPECIALS ) {
        if ( name == special.name ) {
            return special.code;
        }
    }
    return 0;
}

hemiola::KeyChords::KeyChords ( std::shared_ptr<KeyTable> keyTable )
    : m_ChordMap {}
    , m_SpecialKeys { KEY_RESERVED, KEY_RESERVED, KEY_RESERVED }
    , m_KeyTable ( keyTable )
{}

void hemiola::KeyChords::buildMap()
{
    try {
        const auto config = settings::load();

        for ( std::size_t i = 0; i < SPECIALS.size(); ++i ) {
            const auto& special = SPECIALS [i];
            m_SpecialMarkers [i] = special.defaultMarker;
            if ( config [special.name] ) {
                m_SpecialMarkers [i] = config [special.name].as<std::string>();
                m_SpecialKeys [i] = m_KeyTable->getKeyCode ( m_SpecialMarkers [i] );
                if ( m_SpecialKeys [i] == KEY_RESERVED ) {
                    m_SpecialKeys [i] = special.code;
                }
            } else {
                LOG ( DEBUG, "Using default {} key", special.name );
                m_SpecialKeys [i] = special.defaultKey;
            }
        }

        if ( config ["chords"] && config ["chords"].IsMap() ) {
            for ( auto it = config ["chords"].begin(); it != config ["chords"].end(); ++it ) {
                const auto key = it->first;
                const auto value = it->second;
                if ( key.Type() == YAML::NodeType::Scalar
                     && value.Type() == YAML::NodeType::Scalar ) {
                    // TODO parse the value
                    const auto word = key.as<std::string>();
                    const auto chordValue = value.as<std::string>();
                    const auto chords = parseChord ( chordValue );
                    bool dropped = false;
                    bool kept = false;
                    for ( const auto& chord : chords ) {
                        if ( chord.size() < 2 ) {
                            dropped = true;
                            continue;
                        }
                        kept = true;
                        if ( m_ChordMap.count ( chord ) == 0 ) {
                            m_ChordMap [chord] = word;
                        } else {
                            LOG ( WARN,
                                  "The provided chord ({}) clashes with another chord ({}).",
                                  word,
                                  m_ChordMap.at ( chord ) );
                        }
                    }
                    if ( dropped && kept ) {
                        LOG ( WARN,
                              "Chord \"{}\" for word \"{}\" has a candidate that resolves to "
                              "fewer than two distinct keys; skipping only that candidate.",
                              chordValue,
                              word );
                    } else if ( dropped ) {
                        LOG ( WARN,
                              "Chord \"{}\" for word \"{}\" resolves to fewer than two distinct "
                              "keys and will be skipped.",
                              chordValue,
                              word );
                    }
                } else {
                    LOG ( WARN, "Nested chords are not supported." );
                }
            }
        }
    } catch ( ... ) {
        LOG ( WARN, "Failed to load settings; using default chord map" );
        m_ChordMap.clear();
        for ( std::size_t i = 0; i < SPECIALS.size(); ++i ) {
            m_SpecialKeys [i] = SPECIALS [i].defaultKey;
            m_SpecialMarkers [i] = SPECIALS [i].defaultMarker;
        }
    }
}

std::vector<std::set<unsigned int>> hemiola::KeyChords::parseChord ( std::string chord )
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

    auto codesForChar = [this] ( const std::string& token ) {
        std::vector<unsigned int> codes;
        const auto keys = m_KeyTable->getKeyCodes ( token );
        if ( !keys.empty() ) {
            for ( const auto key : keys ) {
                unsigned int code = key;
                // only convert to special code when this key maps to exactly one configured
                // special
                unsigned int matches = 0;
                for ( std::size_t i = 0; i < SPECIALS.size(); ++i ) {
                    if ( m_SpecialKeys [i] != KEY_RESERVED && key == m_SpecialKeys [i] ) {
                        code = SPECIALS [i].code;
                        ++matches;
                    }
                }
                codes.push_back ( matches == 1 ? code : key );
            }
        } else {
            unsigned int code = KEY_RESERVED;
            unsigned int matches = 0;
            for ( std::size_t i = 0; i < SPECIALS.size(); ++i ) {
                if ( !m_SpecialMarkers [i].empty() && token == m_SpecialMarkers [i] ) {
                    code = SPECIALS [i].code;
                    ++matches;
                }
            }
            codes.push_back ( matches == 1 ? code : KEY_RESERVED );
        }
        std::sort ( codes.begin(), codes.end() );
        codes.erase ( std::unique ( codes.begin(), codes.end() ), codes.end() );
        return codes;
    };

    std::vector<std::set<unsigned int>> candidates { std::set<unsigned int> {} };
    // empty spaces have been removed so don't worry about them
    for ( auto c : segments.front() ) {
        const auto codes = codesForChar ( std::string { c } );
        std::vector<std::set<unsigned int>> next;
        for ( const auto& existing : candidates ) {
            for ( const auto code : codes ) {
                auto expanded = existing;
                expanded.insert ( code );
                next.push_back ( std::move ( expanded ) );
            }
        }
        std::sort ( next.begin(), next.end() );
        next.erase ( std::unique ( next.begin(), next.end() ), next.end() );
        candidates = std::move ( next );
    }

    std::set<unsigned int> specialCodes;
    for ( std::size_t i = 1; i < segments.size(); ++i ) {
        auto special = segments [i];
        std::transform ( special.begin(), special.end(), special.begin(), [] ( unsigned char c ) {
            return std::tolower ( c );
        } );

        const auto code = specialCodeForName ( special );
        if ( code != 0 ) {
            specialCodes.insert ( code );
        } else {
            LOG ( WARN, "Unknown special in chord: {}", segments [i] );
        }
    }

    for ( auto& candidate : candidates ) {
        candidate.insert ( specialCodes.begin(), specialCodes.end() );
    }

    return candidates;
}

std::string hemiola::KeyChords::specialName ( unsigned int key ) const
{
    // Deterministic first match for pressed-key behavior. Parse/match keeps names
    // distinct via per-name special codes even when specials share a physical key.
    for ( std::size_t i = 0; i < SPECIALS.size(); ++i ) {
        if ( m_SpecialKeys [i] != KEY_RESERVED && key == m_SpecialKeys [i] ) {
            return SPECIALS [i].name;
        }
    }
    return "";
}

bool hemiola::KeyChords::isSpecial ( unsigned int key ) const
{
    return !specialName ( key ).empty();
}

std::string hemiola::KeyChords::getWord ( const std::string& chord )
{
    const auto candidates = parseChord ( chord );
    for ( const auto& chordSet : candidates ) {
        const auto it = m_ChordMap.find ( chordSet );
        if ( it != m_ChordMap.end() ) {
            return it->second;
        }
    }
    if ( candidates.empty() || candidates.front().empty() ) {
        return "";
    }
    return chord;
}
