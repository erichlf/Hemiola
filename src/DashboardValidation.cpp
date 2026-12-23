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
#include "DashboardInternal.h"
#include "InternalHelpers.h"
#include "KeyChords.h"
#include "Logger.h"
#include "Settings.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{
    std::string percentDecode ( std::string_view input )
    {
        std::string out;
        out.reserve ( input.size() );
        for ( std::size_t i = 0; i < input.size(); ++i ) {
            const auto c = input [i];
            if ( c == '+' ) {
                out.push_back ( ' ' );
            } else if ( c == '%' && i + 2 < input.size() ) {
                const auto hi = input [i + 1];
                const auto lo = input [i + 2];
                auto hexValue = [] ( char h ) -> int {
                    if ( h >= '0' && h <= '9' ) {
                        return h - '0';
                    }
                    if ( h >= 'a' && h <= 'f' ) {
                        return h - 'a' + 10;
                    }
                    if ( h >= 'A' && h <= 'F' ) {
                        return h - 'A' + 10;
                    }
                    return -1;
                };
                const auto high = hexValue ( hi );
                const auto low = hexValue ( lo );
                if ( high >= 0 && low >= 0 ) {
                    out.push_back ( static_cast<char> ( ( high << 4 ) | low ) );
                    i += 2;
                } else {
                    out.push_back ( c );
                }
            } else {
                out.push_back ( c );
            }
        }
        return out;
    }

    std::vector<std::pair<std::string, std::string>> parseForm ( const std::string& body )
    {
        std::vector<std::pair<std::string, std::string>> params;
        std::size_t start = 0;
        while ( start <= body.size() ) {
            const auto amp = body.find ( '&', start );
            const auto part
                = body.substr ( start, amp == std::string::npos ? std::string::npos : amp - start );
            if ( !part.empty() ) {
                const auto eq = part.find ( '=' );
                if ( eq == std::string::npos ) {
                    params.emplace_back ( percentDecode ( part ), "" );
                } else {
                    params.emplace_back (
                        percentDecode ( std::string_view ( part ).substr ( 0, eq ) ),
                        percentDecode ( std::string_view ( part ).substr ( eq + 1 ) ) );
                }
            }
            if ( amp == std::string::npos ) {
                break;
            }
            start = amp + 1;
        }
        return params;
    }
}  // namespace

std::string hemiola::dashboard::normalizeLogLevel ( std::string_view name )
{
    if ( hemiola::logLevelFromName ( name ) ) {
        return hemiola::detail::toLower ( name );
    }
    return hemiola::kDefaultLogLevel;
}

hemiola::dashboard::ParsedForm hemiola::dashboard::parseFormFields ( std::string_view body )
{
    ParsedForm parsed;
    std::vector<std::string> words;
    std::vector<std::string> chords;
    for ( const auto& [name, value] : parseForm ( std::string ( body ) ) ) {
        if ( name == "token" ) {
            parsed.token = value;
        } else if ( name == "log_level" ) {
            parsed.form.logLevel = value;
            parsed.hasLogLevel = true;
        } else if ( name == "chord_threshold_ms" ) {
            parsed.form.threshold = value;
            parsed.hasThreshold = true;
        } else if ( name == "dup" ) {
            parsed.form.dup = value;
            parsed.hasDup = true;
        } else if ( name == "plural" ) {
            parsed.form.plural = value;
            parsed.hasPlural = true;
        } else if ( name == "past" ) {
            parsed.form.past = value;
            parsed.hasPast = true;
        } else if ( name == "word" ) {
            words.push_back ( value );
        } else if ( name == "chord" ) {
            chords.push_back ( value );
        }
    }
    parsed.rowsComplete = words.size() == chords.size();
    if ( parsed.rowsComplete ) {
        for ( std::size_t i = 0; i < words.size(); ++i ) {
            parsed.form.chords.push_back ( { words [i], chords [i] } );
        }
    }
    return parsed;
}

hemiola::dashboard::ValidationResult hemiola::dashboard::validateForm (
    const ParsedForm& parsed,
    const std::shared_ptr<KeyTable>& keyTable )
{
    ValidationResult result;
    const auto& form = parsed.form;

    if ( !parsed.hasLogLevel || !hemiola::logLevelFromName ( form.logLevel ) ) {
        result.errors.push_back (
            "log_level: must be one of trace, debug, info, warn, error, critical, or off" );
    } else {
        result.logLevel = hemiola::detail::toLower ( form.logLevel );
    }

    if ( !parsed.hasThreshold ) {
        result.errors.push_back ( "chord_threshold_ms: must be a positive whole number" );
    } else if ( const auto thresholdValue = parseChordThresholdMs ( form.threshold ) ) {
        result.threshold = *thresholdValue;
    } else {
        result.errors.push_back ( "chord_threshold_ms: must be a positive whole number" );
    }

    result.specialMarkers = { form.dup, form.plural, form.past };
    const std::array<bool, 3> specialPresent {
        parsed.hasDup,
        parsed.hasPlural,
        parsed.hasPast,
    };
    for ( std::size_t i = 0; i < kSpecialDefinitions.size(); ++i ) {
        const auto name = std::string ( kSpecialDefinitions [i].name );
        const auto& value = result.specialMarkers [i];
        bool invalid = !specialPresent [i] || value.empty();
        for ( const auto c : value ) {
            if ( c == '+' || std::isspace ( static_cast<unsigned char> ( c ) ) != 0 ) {
                invalid = true;
            }
        }
        if ( invalid ) {
            result.errors.push_back ( name
                                      + ": special must not be empty, contain '+', or contain "
                                        "whitespace" );
        }
    }

    if ( !result.errors.empty() ) {
        return result;
    }

    result.specialKeys = resolveSpecialKeys ( keyTable, result.specialMarkers );
    for ( std::size_t i = 0; i < kSpecialDefinitions.size(); ++i ) {
        if ( result.specialKeys [i] == KEY_RESERVED ) {
            result.errors.push_back ( std::string ( kSpecialDefinitions [i].name ) + ": special \""
                                      + result.specialMarkers [i]
                                      + "\" cannot be emitted by the discovered key map" );
        }
    }
    if ( !result.errors.empty() ) {
        return result;
    }

    std::unordered_set<std::string> seenWords;
    seenWords.reserve ( form.chords.size() );
    for ( std::size_t i = 0; i < form.chords.size(); ++i ) {
        const auto& row = form.chords [i];
        const auto rowNumber = std::to_string ( i + 1 );
        if ( row.word.empty() ) {
            result.errors.push_back ( "Chord row " + rowNumber + ": word is empty" );
            continue;
        }
        if ( !seenWords.insert ( row.word ).second ) {
            result.errors.push_back ( "Chord row " + rowNumber + ": word \"" + row.word
                                      + "\" duplicates another word" );
        }
        std::string unknownWordCharacter;
        for ( const auto& character : hemiola::detail::utf8Characters ( row.word ) ) {
            if ( keyTable->getKeyCodes ( character ).empty() ) {
                unknownWordCharacter = character;
                break;
            }
        }
        if ( !unknownWordCharacter.empty() ) {
            result.errors.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                      + "\"): word contains unknown character \""
                                      + unknownWordCharacter + "\"" );
            continue;
        }
        const bool onlyWhitespace
            = std::all_of ( row.chord.begin(), row.chord.end(), [] ( unsigned char c ) {
                  return std::isspace ( c ) != 0;
              } );
        if ( row.chord.empty() || onlyWhitespace ) {
            result.errors.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                      + "\"): chord is empty" );
            continue;
        }

        auto resolved = parseChordEntry ( row.word,
                                          row.chord,
                                          keyTable,
                                          result.specialKeys,
                                          result.specialMarkers );
        if ( !resolved.unknownCharacters.empty() ) {
            result.errors.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                      + "\"): unknown character \""
                                      + resolved.unknownCharacters.front() + "\"" );
            continue;
        }
        if ( !resolved.unknownSpecials.empty() ) {
            result.errors.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                      + "\"): unknown special \"" + resolved.unknownSpecials.front()
                                      + "\"" );
            continue;
        }

        applyChordEntry ( resolved, result.effectiveMap );
        bool keptAny = false;
        for ( const auto& candidate : resolved.candidates ) {
            if ( !candidate.kept ) {
                result.warnings.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                            + "\"): chord \"" + row.chord
                                            + "\" candidate resolves to fewer than two distinct "
                                              "keys; dropping that candidate" );
                continue;
            }
            keptAny = true;
            if ( !candidate.clashesWith.empty() ) {
                result.warnings.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                            + "\"): chord \"" + row.chord
                                            + "\" clashes with word \"" + candidate.clashesWith
                                            + "\"; the earlier word wins" );
            }
        }
        if ( !keptAny ) {
            result.errors.push_back ( "Chord row " + rowNumber + " (\"" + row.word + "\"): chord \""
                                      + row.chord + "\" resolves to fewer than two distinct keys" );
        }
    }
    return result;
}
