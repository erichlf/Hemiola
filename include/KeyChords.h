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

#include <linux/input.h>

#include <array>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace YAML
{
    class Node;
}

namespace hemiola
{
    struct Hasher
    {
        inline std::size_t operator() ( const std::set<unsigned int>& a ) const
        {
            std::size_t h = 0;

            for ( auto e : a ) {
                h ^= std::hash<unsigned int> {}( e ) + 0x9e3779b9 + ( h << 6 ) + ( h >> 2 );
            }
            return h;
        }
    };

    using ChordMap = std::unordered_map<std::set<unsigned int>, std::string, Hasher>;

    struct SpecialKeyDefinition
    {
        const char* name;
        unsigned int code;
        unsigned int defaultKey;
        const char* defaultMarker;
    };

    inline constexpr unsigned int kSpecialDupCode = 0x10000u;
    inline constexpr unsigned int kSpecialPluralCode = 0x10001u;
    inline constexpr unsigned int kSpecialPastCode = 0x10002u;

    /*!
     * @brief special key names, codes, default key codes and default markers in schema order
     */
    inline constexpr std::array<SpecialKeyDefinition, 3> kSpecialDefinitions { {
        { "dup", kSpecialDupCode, KEY_EQUAL, "=" },
        { "plural", kSpecialPluralCode, KEY_SEMICOLON, ";" },
        { "past", kSpecialPastCode, KEY_COMMA, "," },
    } };

    struct ChordParseResult
    {
        std::vector<std::set<unsigned int>> candidates;
        std::vector<std::string> unknownCharacters;
        std::vector<std::string> unknownSpecials;
    };

    struct ChordCandidateResult
    {
        std::set<unsigned int> keys;
        bool kept = false;
        std::string clashesWith;
    };

    struct ChordEntryResult
    {
        std::string word;
        std::string chord;
        std::vector<std::string> unknownCharacters;
        std::vector<std::string> unknownSpecials;
        std::vector<ChordCandidateResult> candidates;
    };

    std::array<unsigned int, 3> resolveSpecialKeys ( const std::shared_ptr<KeyTable>& keyTable,
                                                     const std::array<std::string, 3>& markers );

    ChordParseResult parseChordCandidates ( const std::string& chord,
                                            const std::shared_ptr<KeyTable>& keyTable,
                                            const std::array<unsigned int, 3>& specialKeys,
                                            const std::array<std::string, 3>& specialMarkers );

    /*!
     * @brief Parse one chord entry and classify each candidate by the two-distinct-keys rule
     */
    ChordEntryResult parseChordEntry ( const std::string& word,
                                       const std::string& chord,
                                       const std::shared_ptr<KeyTable>& keyTable,
                                       const std::array<unsigned int, 3>& specialKeys,
                                       const std::array<std::string, 3>& specialMarkers );

    /*!
     * @brief Insert kept candidates into map with first-wins order and record clashes
     */
    void applyChordEntry ( ChordEntryResult& entry, ChordMap& map );

    /*!
     * @brief class which contains the map of chords to words
     */
    class KeyChords
    {
    public:
        explicit KeyChords ( std::shared_ptr<KeyTable> keyTable );
        ~KeyChords() = default;

        /*!
         * @brief Given a chord return the corresponding string. If the chord doesn't exist return
         * the original chord.
         * @param
         */
        std::string getWord ( const std::string& chord ) const;

        /*!
         * @brief Builds our chord map from user input
         */
        void buildMap();

        /*!
         * @brief Build the chord map from an explicit settings node
         * @return false on failure, leaving the last good map untouched
         */
        bool buildMap ( const YAML::Node& config );

        /*!
         * @brief Map a key code to the configured special entry name.
         * @param key the key code to look up
         * @return "dup", "plural" or "past" for a configured special key, otherwise "".
         * @note If multiple specials share one physical key, this returns the first configured
         *       name. Parse/match uses per-name special codes so shared-key chord names remain
         *       distinct.
         */
        std::string specialName ( unsigned int key ) const;

        /*!
         * @brief True when key is configured as any special.
         */
        bool isSpecial ( unsigned int key ) const;

        /*!
         * @brief Translate the given chord to a word
         * @param chord The chord to translate
         * @return The word corresponding to the chord
         */
        std::string getWord ( const std::string& chord );

    private:
        /*!
         * @brief split chord into individual characters
         * @param chord the chord to split into characters
         * @return every candidate key code set representing the chord
         */
        std::vector<std::set<unsigned int>> parseChord ( std::string chord );

        /*!
         * map of chords to words
         * @TODO: read this in from a yaml file
         */
        ChordMap m_ChordMap;

        /*!
         * Configured key codes for dup, plural and past, in that order
         */
        std::array<unsigned int, 3> m_SpecialKeys;

        /*!
         * Configured marker strings for dup, plural and past, in that order
         */
        std::array<std::string, 3> m_SpecialMarkers;

        /*!
         * Object holding the key table
         */
        std::shared_ptr<KeyTable> m_KeyTable;
    };
}
