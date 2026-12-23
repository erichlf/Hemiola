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
#include "Settings.h"

#include <yaml-cpp/yaml.h>

#include <array>
#include <sstream>
#include <string>

namespace
{
    // Source of truth: the comment lines above log_level, chord_threshold_ms, and
    // chords in config/settings.yml. Keep these emitted blocks in sync with that file;
    // the shipped-config round-trip test derives its expectations from the file.
    std::string logCommentBlock()
    {
        return "# Log level: trace, debug, info, warn, error, critical, or off "
               "(case-insensitive).\n"
               "# Defaults to "
               + std::string ( hemiola::kDefaultLogLevel )
               + " when missing, unreadable, or invalid.\n";
    }

    std::string thresholdCommentBlock()
    {
        return "# Chord threshold in milliseconds: positive integer.\n"
               "# Defaults to "
               + std::to_string ( hemiola::kDefaultChordThreshold.count() )
               + " when missing, unreadable, or invalid.\n";
    }

    constexpr const char* kChordsBlock
        = "# Each chord must resolve to at least two distinct keys.\n"
          "# Entries below that minimum are skipped with a warning at startup.\n";

    std::string emitYamlScalar ( const std::string& value )
    {
        YAML::Emitter emitter;
        emitter << value;
        return emitter.c_str();
    }

    std::string emitYamlNode ( const YAML::Node& node )
    {
        YAML::Emitter emitter;
        if ( node.IsScalar() && node.Tag() == "!" ) {
            emitter << YAML::DoubleQuoted << node.Scalar();
        } else {
            emitter << node;
        }
        return emitter.c_str();
    }

    std::string indentDump ( const std::string& dumped, const std::string& indent )
    {
        std::istringstream in ( dumped );
        std::string line;
        std::string out;
        while ( std::getline ( in, line ) ) {
            if ( !line.empty() && line.back() == '\r' ) {
                line.pop_back();
            }
            out += indent + line + "\n";
        }
        return out;
    }
}  // namespace

bool hemiola::dashboard::isKnownSettingKey ( const std::string& key )
{
    if ( key == "log_level" || key == "chord_threshold_ms" || key == "chords" ) {
        return true;
    }
    for ( const auto& special : kSpecialDefinitions ) {
        if ( key == special.name ) {
            return true;
        }
    }
    return false;
}

std::string hemiola::dashboard::yamlScalarOrDump ( const YAML::Node& node )
{
    if ( !node ) {
        return "";
    }
    if ( node.IsScalar() ) {
        std::string value;
        try {
            value = node.as<std::string>();
        } catch ( ... ) {
            value = node.Scalar();
        }
        return value;
    }
    return YAML::Dump ( node );
}

std::string hemiola::dashboard::Dashboard::writeSettingsFile (
    const SettingsForm& form,
    const YAML::Node& effectiveNode ) const
{
    std::string out;
    out += logCommentBlock();
    out += "log_level: " + emitYamlScalar ( normalizeLogLevel ( form.logLevel ) ) + "\n";
    out += thresholdCommentBlock();
    const auto threshold = parseChordThresholdMs ( form.threshold );
    out += "chord_threshold_ms: "
           + std::to_string ( threshold ? threshold->count() : kDefaultChordThreshold.count() )
           + "\n";
    const std::array<std::string, 3> specialValues { form.dup, form.plural, form.past };
    for ( std::size_t i = 0; i < kSpecialDefinitions.size(); ++i ) {
        out += std::string ( kSpecialDefinitions [i].name ) + ": "
               + emitYamlScalar ( specialValues [i] ) + "\n";
    }
    out += kChordsBlock;
    if ( form.chords.empty() ) {
        out += "chords: {}\n";
    } else {
        out += "chords:\n";
        for ( const auto& row : form.chords ) {
            out += "  " + emitYamlScalar ( row.word ) + ": " + emitYamlScalar ( row.chord ) + "\n";
        }
    }
    if ( effectiveNode && effectiveNode.IsMap() ) {
        for ( auto it = effectiveNode.begin(); it != effectiveNode.end(); ++it ) {
            if ( !it->first.IsScalar() ) {
                continue;
            }
            const auto key = it->first.as<std::string>();
            if ( isKnownSettingKey ( key ) ) {
                continue;
            }
            const auto value = it->second;
            if ( value && ( value.IsScalar() || value.IsNull() ) ) {
                out += emitYamlScalar ( key ) + ": " + emitYamlNode ( value ) + "\n";
            } else {
                out += emitYamlScalar ( key ) + ":\n";
                out += indentDump ( YAML::Dump ( value ), "  " );
            }
        }
    }
    return out;
}
