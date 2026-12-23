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

#include "InternalHelpers.h"
#include "Logger.h"
#include "Settings.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <vector>

using namespace hemiola;

const static char SEPARATOR { '+' };

static unsigned int specialCodeForName ( const std::string& name )
{
    for ( const auto& special : kSpecialDefinitions ) {
        if ( name == special.name ) {
            return special.code;
        }
    }
    return 0;
}

namespace
{
    std::vector<unsigned int> codesForToken ( const std::string& token,
                                              const std::shared_ptr<KeyTable>& keyTable,
                                              const std::array<unsigned int, 3>& specialKeys,
                                              const std::array<std::string, 3>& specialMarkers,
                                              bool& known )
    {
        std::vector<unsigned int> codes;
        const auto keys = keyTable->getKeyCodes ( token );
        if ( !keys.empty() ) {
            known = true;
            for ( const auto key : keys ) {
                unsigned int code = key;
                // only convert to special code when this key maps to exactly one configured
                // special
                unsigned int matches = 0;
                for ( std::size_t i = 0; i < kSpecialDefinitions.size(); ++i ) {
                    if ( specialKeys [i] != KEY_RESERVED && key == specialKeys [i] ) {
                        code = kSpecialDefinitions [i].code;
                        ++matches;
                    }
                }
                codes.push_back ( matches == 1 ? code : key );
            }
        } else {
            unsigned int code = KEY_RESERVED;
            unsigned int matches = 0;
            for ( std::size_t i = 0; i < kSpecialDefinitions.size(); ++i ) {
                if ( specialKeys [i] != KEY_RESERVED && !specialMarkers [i].empty()
                     && token == specialMarkers [i] ) {
                    code = kSpecialDefinitions [i].code;
                    ++matches;
                }
            }
            known = matches == 1;
            codes.push_back ( known ? code : KEY_RESERVED );
        }
        std::sort ( codes.begin(), codes.end() );
        codes.erase ( std::unique ( codes.begin(), codes.end() ), codes.end() );
        return codes;
    }

    bool buildState ( const YAML::Node& config,
                      const std::shared_ptr<KeyTable>& keyTable,
                      ChordMap& chordMap,
                      std::array<unsigned int, 3>& specialKeys,
                      std::array<std::string, 3>& specialMarkers )
    {
        ChordMap map;
        std::array<unsigned int, 3> keys { KEY_RESERVED, KEY_RESERVED, KEY_RESERVED };
        std::array<std::string, 3> markers {};

        for ( std::size_t i = 0; i < kSpecialDefinitions.size(); ++i ) {
            const auto& special = kSpecialDefinitions [i];
            markers [i] = special.defaultMarker;
            const auto node = config [special.name];
            if ( node ) {
                if ( !node.IsScalar() ) {
                    LOG ( WARN, "Invalid {} setting; expected a scalar", special.name );
                    return false;
                }
                try {
                    markers [i] = node.as<std::string>();
                } catch ( ... ) {
                    LOG ( WARN, "Invalid {} setting; expected a scalar", special.name );
                    return false;
                }
            } else {
                LOG ( DEBUG, "Using default {} key", special.name );
                markers [i] = special.defaultMarker;
            }
            keys [i] = keyTable->getKeyCode ( markers [i] );
            if ( keys [i] == KEY_RESERVED ) {
                LOG ( WARN,
                      "Invalid {} setting; key map cannot emit marker \"{}\"",
                      special.name,
                      markers [i] );
                return false;
            }
        }

        const auto chordsNode = config ["chords"];
        if ( chordsNode ) {
            if ( !chordsNode.IsMap() ) {
                LOG ( WARN, "Invalid chords setting; expected a map" );
                return false;
            }
            for ( auto it = chordsNode.begin(); it != chordsNode.end(); ++it ) {
                const auto key = it->first;
                const auto value = it->second;
                if ( key.Type() != YAML::NodeType::Scalar
                     || value.Type() != YAML::NodeType::Scalar ) {
                    LOG ( WARN, "Nested chords are not supported." );
                    return false;
                }
                const auto word = key.as<std::string>();
                const auto chordValue = value.as<std::string>();
                auto resolved
                    = hemiola::parseChordEntry ( word, chordValue, keyTable, keys, markers );
                if ( !resolved.unknownCharacters.empty() ) {
                    LOG ( WARN,
                          "Chord \"{}\" for word \"{}\" uses unknown character \"{}\"",
                          chordValue,
                          word,
                          resolved.unknownCharacters.front() );
                    return false;
                }
                if ( !resolved.unknownSpecials.empty() ) {
                    LOG ( WARN, "Unknown special in chord: {}", resolved.unknownSpecials.front() );
                    return false;
                }
                hemiola::applyChordEntry ( resolved, map );
                bool dropped = false;
                bool kept = false;
                for ( const auto& candidate : resolved.candidates ) {
                    if ( !candidate.kept ) {
                        dropped = true;
                        continue;
                    }
                    kept = true;
                    if ( !candidate.clashesWith.empty() ) {
                        LOG ( WARN,
                              "The provided chord ({}) clashes with another chord ({}).",
                              word,
                              candidate.clashesWith );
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
            }
        }

        chordMap = std::move ( map );
        specialKeys = keys;
        specialMarkers = markers;
        return true;
    }
}  // namespace

std::array<unsigned int, 3> hemiola::resolveSpecialKeys (
    const std::shared_ptr<KeyTable>& keyTable,
    const std::array<std::string, 3>& markers )
{
    std::array<unsigned int, 3> keys { KEY_RESERVED, KEY_RESERVED, KEY_RESERVED };
    for ( std::size_t i = 0; i < kSpecialDefinitions.size(); ++i ) {
        keys [i] = keyTable->getKeyCode ( markers [i] );
    }
    return keys;
}

hemiola::ChordParseResult hemiola::parseChordCandidates (
    const std::string& chord,
    const std::shared_ptr<KeyTable>& keyTable,
    const std::array<unsigned int, 3>& specialKeys,
    const std::array<std::string, 3>& specialMarkers )
{
    std::string cleaned = chord;
    cleaned.erase ( std::remove_if ( cleaned.begin(),
                                     cleaned.end(),
                                     [] ( unsigned char c ) { return std::isspace ( c ) != 0; } ),
                    cleaned.end() );

    std::vector<std::string> segments;
    std::size_t start = 0;
    for ( auto sep = cleaned.find ( SEPARATOR ); sep != std::string::npos;
          sep = cleaned.find ( SEPARATOR, start ) ) {
        segments.push_back ( cleaned.substr ( start, sep - start ) );
        start = sep + 1;
    }
    segments.push_back ( cleaned.substr ( start ) );

    ChordParseResult result;
    result.candidates.emplace_back();
    for ( const auto& token : detail::utf8Characters ( segments.front() ) ) {
        bool known = false;
        const auto codes = codesForToken ( token, keyTable, specialKeys, specialMarkers, known );
        if ( !known && result.unknownCharacters.empty() ) {
            result.unknownCharacters.push_back ( token );
        }
        std::vector<std::set<unsigned int>> next;
        for ( const auto& existing : result.candidates ) {
            for ( const auto code : codes ) {
                auto expanded = existing;
                expanded.insert ( code );
                next.push_back ( std::move ( expanded ) );
            }
        }
        std::sort ( next.begin(), next.end() );
        next.erase ( std::unique ( next.begin(), next.end() ), next.end() );
        result.candidates = std::move ( next );
    }

    std::set<unsigned int> specialCodes;
    for ( std::size_t i = 1; i < segments.size(); ++i ) {
        const auto special = detail::toLower ( segments [i] );
        const auto code = specialCodeForName ( special );
        if ( code != 0 ) {
            specialCodes.insert ( code );
        } else {
            result.unknownSpecials.push_back ( segments [i] );
        }
    }

    for ( auto& candidate : result.candidates ) {
        candidate.insert ( specialCodes.begin(), specialCodes.end() );
    }
    return result;
}

hemiola::ChordEntryResult hemiola::parseChordEntry (
    const std::string& word,
    const std::string& chord,
    const std::shared_ptr<KeyTable>& keyTable,
    const std::array<unsigned int, 3>& specialKeys,
    const std::array<std::string, 3>& specialMarkers )
{
    const auto parsed = parseChordCandidates ( chord, keyTable, specialKeys, specialMarkers );
    ChordEntryResult entry;
    entry.word = word;
    entry.chord = chord;
    entry.unknownCharacters = parsed.unknownCharacters;
    entry.unknownSpecials = parsed.unknownSpecials;
    for ( const auto& candidate : parsed.candidates ) {
        ChordCandidateResult result;
        result.keys = candidate;
        result.kept = candidate.size() >= 2;
        entry.candidates.push_back ( std::move ( result ) );
    }
    return entry;
}

void hemiola::applyChordEntry ( ChordEntryResult& entry, ChordMap& map )
{
    for ( auto& candidate : entry.candidates ) {
        if ( !candidate.kept ) {
            continue;
        }
        const auto found = map.find ( candidate.keys );
        if ( found == map.end() ) {
            map.emplace ( candidate.keys, entry.word );
        } else if ( found->second != entry.word ) {
            candidate.clashesWith = found->second;
        }
    }
}

bool hemiola::KeyChords::buildMap ( const YAML::Node& config )
{
    ChordMap map;
    std::array<unsigned int, 3> keys { KEY_RESERVED, KEY_RESERVED, KEY_RESERVED };
    std::array<std::string, 3> markers {};
    if ( !buildState ( config, m_KeyTable, map, keys, markers ) ) {
        return false;
    }
    m_ChordMap = std::move ( map );
    m_SpecialKeys = keys;
    m_SpecialMarkers = markers;
    return true;
}

hemiola::KeyChords::KeyChords ( std::shared_ptr<KeyTable> keyTable )
    : m_ChordMap {}
    , m_SpecialKeys { KEY_RESERVED, KEY_RESERVED, KEY_RESERVED }
    , m_KeyTable ( keyTable )
{}

void hemiola::KeyChords::buildMap()
{
    bool loaded = false;
    try {
        const auto config = settings::load();
        ChordMap map;
        std::array<unsigned int, 3> keys { KEY_RESERVED, KEY_RESERVED, KEY_RESERVED };
        std::array<std::string, 3> markers {};
        loaded = buildState ( config, m_KeyTable, map, keys, markers );
        if ( loaded ) {
            m_ChordMap = std::move ( map );
            m_SpecialKeys = keys;
            m_SpecialMarkers = markers;
        }
    } catch ( ... ) {
        loaded = false;
    }
    if ( !loaded ) {
        LOG ( WARN, "Failed to load settings; using default chord map" );
        m_ChordMap.clear();
        for ( std::size_t i = 0; i < kSpecialDefinitions.size(); ++i ) {
            m_SpecialKeys [i] = kSpecialDefinitions [i].defaultKey;
            m_SpecialMarkers [i] = kSpecialDefinitions [i].defaultMarker;
        }
    }
}

std::vector<std::set<unsigned int>> hemiola::KeyChords::parseChord ( std::string chord )
{
    const auto parsed = parseChordCandidates ( chord, m_KeyTable, m_SpecialKeys, m_SpecialMarkers );
    for ( const auto& unknown : parsed.unknownSpecials ) {
        LOG ( WARN, "Unknown special in chord: {}", unknown );
    }
    return parsed.candidates;
}

std::string hemiola::KeyChords::specialName ( unsigned int key ) const
{
    // Deterministic first match for pressed-key behavior. Parse/match keeps names
    // distinct via per-name special codes even when specials share a physical key.
    for ( std::size_t i = 0; i < kSpecialDefinitions.size(); ++i ) {
        if ( m_SpecialKeys [i] != KEY_RESERVED && key == m_SpecialKeys [i] ) {
            return kSpecialDefinitions [i].name;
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
