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
#include "Dashboard.h"

#include "KeyChords.h"
#include "Logger.h"
#include "Settings.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace
{
    constexpr const char* kLogBlock
        = "# Log level: trace, debug, info, warn, error, critical, or off (case-insensitive).\n"
          "# Defaults to info when missing, unreadable, or invalid.\n";
    constexpr const char* kThresholdBlock
        = "# Chord threshold in milliseconds: positive integer.\n"
          "# Defaults to 100 when missing, unreadable, or invalid.\n";
    constexpr const char* kChordsBlock
        = "# Each chord must resolve to at least two distinct keys.\n"
          "# Entries below that minimum are skipped with a warning at startup.\n";

    const std::array<std::string, 3> kSpecialNames { "dup", "plural", "past" };
    const std::array<std::string, 3> kDefaultSpecials { "=", ";", "," };
    const std::array<std::string, 6> kKnownKeys { "log_level",
                                                  "chord_threshold_ms",
                                                  "dup",
                                                  "plural",
                                                  "past",
                                                  "chords" };

    std::string toLower ( std::string text )
    {
        std::transform ( text.begin(), text.end(), text.begin(), [] ( unsigned char c ) {
            return static_cast<char> ( std::tolower ( c ) );
        } );
        return text;
    }

    bool validLogLevel ( const std::string& value )
    {
        const auto lowered = toLower ( value );
        return lowered == "trace" || lowered == "debug" || lowered == "info" || lowered == "warn"
               || lowered == "error" || lowered == "critical" || lowered == "off";
    }

    std::string htmlEscape ( std::string_view text )
    {
        std::string out;
        out.reserve ( text.size() );
        for ( const auto c : text ) {
            switch ( c ) {
                case '&':
                    out += "&amp;";
                    break;
                case '<':
                    out += "&lt;";
                    break;
                case '>':
                    out += "&gt;";
                    break;
                case '"':
                    out += "&quot;";
                    break;
                case '\'':
                    out += "&#39;";
                    break;
                default:
                    out.push_back ( c );
                    break;
            }
        }
        return out;
    }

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
            const auto part = body.substr ( start, amp == std::string::npos ? std::string::npos
                                                                           : amp - start );
            if ( !part.empty() ) {
                const auto eq = part.find ( '=' );
                if ( eq == std::string::npos ) {
                    params.emplace_back ( percentDecode ( part ), "" );
                } else {
                    params.emplace_back ( percentDecode ( std::string_view ( part ).substr ( 0, eq ) ),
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

    std::string hexEncode ( const std::string& bytes )
    {
        static constexpr char digits[] = "0123456789abcdef";
        std::string out;
        out.reserve ( bytes.size() * 2 );
        for ( const auto c : bytes ) {
            const auto uc = static_cast<unsigned char> ( c );
            out.push_back ( digits [uc >> 4] );
            out.push_back ( digits [uc & 0x0f] );
        }
        return out;
    }

    void appendLengthPrefixed ( std::string& out, const std::string& bytes )
    {
        const auto length = static_cast<std::uint64_t> ( bytes.size() );
        for ( int shift = 56; shift >= 0; shift -= 8 ) {
            out.push_back ( static_cast<char> ( ( length >> shift ) & 0xffu ) );
        }
        out += bytes;
    }

    bool readFileBytes ( const std::string& path, std::string& bytes )
    {
        std::ifstream in ( path, std::ios::binary );
        if ( !in ) {
            return false;
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        if ( in.bad() ) {
            return false;
        }
        bytes = buffer.str();
        return true;
    }

    bool fileExists ( const std::string& path )
    {
        std::error_code ec;
        return std::filesystem::exists ( path, ec );
    }

    bool needsQuoting ( const std::string& value )
    {
        if ( value.empty() ) {
            return true;
        }
        if ( std::isspace ( static_cast<unsigned char> ( value.front() ) )
             || std::isspace ( static_cast<unsigned char> ( value.back() ) ) ) {
            return true;
        }
        if ( value.back() == ':' ) {
            return true;
        }
        const auto first = value.front();
        const std::string indicators = "-?:,[]{}#&*!|>'\"%@`";
        if ( indicators.find ( first ) != std::string::npos ) {
            return true;
        }
        for ( std::size_t i = 0; i < value.size(); ++i ) {
            const auto uc = static_cast<unsigned char> ( value [i] );
            if ( uc < 0x20 || uc == 0x7f ) {
                return true;
            }
            if ( value [i] == ':' && i + 1 < value.size()
                 && std::isspace ( static_cast<unsigned char> ( value [i + 1] ) ) != 0 ) {
                return true;
            }
            if ( value [i] == '#' && i > 0
                 && std::isspace ( static_cast<unsigned char> ( value [i - 1] ) ) ) {
                return true;
            }
        }
        const auto lowered = toLower ( value );
        if ( lowered == "null" || lowered == "~" || lowered == "true" || lowered == "false"
             || lowered == "yes" || lowered == "no" || lowered == "on" || lowered == "off" ) {
            return true;
        }
        // Quote anything that looks numeric so it stays a string when parsed back.
        char* end = nullptr;
        errno = 0;
        std::strtod ( value.c_str(), &end );
        if ( end != nullptr && *end == '\0' ) {
            return true;
        }
        return false;
    }

    std::string quoteScalar ( const std::string& value )
    {
        if ( !needsQuoting ( value ) ) {
            return value;
        }
        std::string out = "\"";
        for ( const auto c : value ) {
            switch ( c ) {
                case '\\':
                    out += "\\\\";
                    break;
                case '"':
                    out += "\\\"";
                    break;
                case '\n':
                    out += "\\n";
                    break;
                case '\r':
                    out += "\\r";
                    break;
                case '\t':
                    out += "\\t";
                    break;
                default:
                    if ( static_cast<unsigned char> ( c ) < 0x20 ) {
                        std::ostringstream escape;
                        escape << "\\x" << std::hex << std::setw ( 2 ) << std::setfill ( '0' )
                               << static_cast<unsigned int> ( static_cast<unsigned char> ( c ) );
                        out += escape.str();
                    } else {
                        out.push_back ( c );
                    }
                    break;
            }
        }
        out += "\"";
        return out;
    }

    std::string yamlScalarOrDump ( const YAML::Node& node )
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

    bool isKnownKey ( const std::string& key )
    {
        return std::find ( kKnownKeys.begin(), kKnownKeys.end(), key ) != kKnownKeys.end();
    }

    int writeAll ( int fd, const std::string& contents )
    {
        const char* data = contents.data();
        std::size_t remaining = contents.size();
        while ( remaining > 0 ) {
            const auto written = ::write ( fd, data, remaining );
            if ( written < 0 ) {
                if ( errno == EINTR ) {
                    continue;
                }
                return -1;
            }
            data += written;
            remaining -= static_cast<std::size_t> ( written );
        }
        return 0;
    }

    std::string buildPage ( const hemiola::dashboard::SettingsForm& form,
                            const std::vector<hemiola::dashboard::UnknownSetting>& unknownKeys,
                            const std::string& token,
                            const std::string& effectivePath,
                            const std::string& targetPath )
    {
        std::ostringstream html;
        html << "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Hemiola Settings</title>"
                "<style>"
                "body{font-family:sans-serif;margin:1rem}"
                ".chord-row{display:table-row}"
                "table{border-collapse:collapse}"
                "td{padding:2px 4px}"
                ".error{color:#a00}"
                ".warning{color:#8a5a00}"
                ".hidden-row{display:none}"
                "</style></head><body><h1>Hemiola Settings</h1>";
        html << "<p>Effective settings file: <code>" << htmlEscape ( effectivePath ) << "</code></p>";
        html << "<p>Save target: <code>" << htmlEscape ( targetPath ) << "</code></p>";
        html << "<form method=\"post\" action=\"/api/settings\">";
        html << "<input type=\"hidden\" name=\"token\" value=\"" << htmlEscape ( token ) << "\">";
        html << "<p><label>log_level <input name=\"log_level\" value=\""
             << htmlEscape ( form.logLevel ) << "\"></label></p>";
        html << "<p><label>chord_threshold_ms <input name=\"chord_threshold_ms\" value=\""
             << htmlEscape ( form.threshold ) << "\"></label></p>";
        html << "<p><label>dup <input name=\"dup\" value=\"" << htmlEscape ( form.dup )
             << "\"></label></p>";
        html << "<p><label>plural <input name=\"plural\" value=\"" << htmlEscape ( form.plural )
             << "\"></label></p>";
        html << "<p><label>past <input name=\"past\" value=\"" << htmlEscape ( form.past )
             << "\"></label></p>";
        html << "<h2>Chords</h2>";
        html << "<p><label>Search <input id=\"search\" type=\"search\" oninput=\"filterRows()\"></label>"
                " <button type=\"button\" id=\"add-row\" onclick=\"addRow()\">Add row</button></p>";
        html << "<table id=\"chords\"><thead><tr><th>Word</th><th>Chord</th><th></th></tr></thead>"
                "<tbody>";
        for ( const auto& row : form.chords ) {
            html << "<tr class=\"chord-row\"><td><input name=\"word\" value=\""
                 << htmlEscape ( row.word ) << "\"></td><td><input name=\"chord\" value=\""
                 << htmlEscape ( row.chord )
                 << "\"></td><td><button type=\"button\" onclick=\"removeRow(this)\">Delete</button>"
                    "</td></tr>";
        }
        html << "</tbody></table>";
        if ( !unknownKeys.empty() ) {
            html << "<h2>Other settings (read-only)</h2><dl>";
            for ( const auto& entry : unknownKeys ) {
                html << "<dt>" << htmlEscape ( entry.key ) << "</dt><dd><pre>"
                     << htmlEscape ( entry.renderedValue ) << "</pre></dd>";
            }
            html << "</dl>";
        }
        html << "<p><button type=\"submit\" id=\"save\">Save</button></p>";
        html << "</form>";
        html << "<script>"
                "function filterRows(){var q=document.getElementById('search').value.toLowerCase();"
                "document.querySelectorAll('tr.chord-row').forEach(function(r){"
                "var w=r.querySelector('[name=word]').value.toLowerCase();"
                "var c=r.querySelector('[name=chord]').value.toLowerCase();"
                "r.style.display=(w.indexOf(q)!==-1||c.indexOf(q)!==-1)?'':'none';});}"
                "function addRow(){var t=document.querySelector('#chords tbody');"
                "var tr=document.createElement('tr');tr.className='chord-row';"
                "tr.innerHTML='<td><input name=\"word\"></td><td><input name=\"chord\"></td>"
                "<td><button type=\"button\" onclick=\"removeRow(this)\">Delete</button></td>';"
                "t.appendChild(tr);}"
                "function removeRow(b){b.closest('tr').remove();}"
                "</script>";
        html << "</body></html>";
        return html.str();
    }

    std::string buildResultPage ( const std::string& title,
                                  const std::vector<std::string>& warnings,
                                  const std::string& message )
    {
        std::ostringstream html;
        html << "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>" << title
             << "</title></head><body><h1>" << title << "</h1><p>" << htmlEscape ( message )
             << "</p>";
        if ( !warnings.empty() ) {
            html << "<ul class=\"warnings\">";
            for ( const auto& warning : warnings ) {
                html << "<li class=\"warning\">" << htmlEscape ( warning ) << "</li>";
            }
            html << "</ul>";
        }
        html << "<p><a href=\"/\">Back to settings</a></p></body></html>";
        return html.str();
    }
}  // namespace

hemiola::dashboard::Dashboard::Dashboard ( std::shared_ptr<KeyTable> keyTable )
    : m_KeyTable ( std::move ( keyTable ) )
{}

hemiola::dashboard::Dashboard::LoadedPage hemiola::dashboard::Dashboard::loadPage()
{
    LoadedPage page;
    page.effectivePath = settings::path();
    page.targetPath = settings::savePath();

    if ( !readFileBytes ( page.effectivePath, page.effectiveBytes ) ) {
        page.error = "Unable to read effective settings file " + page.effectivePath;
        return page;
    }

    YAML::Node node;
    try {
        node = YAML::Load ( page.effectiveBytes );
    } catch ( const std::exception& exc ) {
        page.error = "Invalid YAML in " + page.effectivePath + ": " + exc.what();
        return page;
    }
    if ( !node || !node.IsMap() ) {
        page.error = "Effective settings file " + page.effectivePath
                     + " is not a YAML map";
        return page;
    }

    const auto logNode = node ["log_level"];
    if ( logNode && logNode.IsScalar() ) {
        page.form.logLevel = logNode.as<std::string>();
    } else {
        page.form.logLevel = "info";
    }

    const auto thresholdNode = node ["chord_threshold_ms"];
    page.form.threshold = "100";
    if ( thresholdNode && thresholdNode.IsScalar() ) {
        const auto raw = thresholdNode.as<std::string>();
        if ( const auto parsed = parseChordThresholdMs ( raw ) ) {
            page.form.threshold = std::to_string ( parsed->count() );
        }
    }

    std::array<std::string, 3> specialValues = kDefaultSpecials;
    for ( std::size_t i = 0; i < kSpecialNames.size(); ++i ) {
        const auto specialNode = node [kSpecialNames [i]];
        if ( specialNode && specialNode.IsScalar() ) {
            specialValues [i] = specialNode.as<std::string>();
        }
    }
    page.form.dup = specialValues [0];
    page.form.plural = specialValues [1];
    page.form.past = specialValues [2];

    const auto chordsNode = node ["chords"];
    if ( chordsNode && chordsNode.IsMap() ) {
        for ( auto it = chordsNode.begin(); it != chordsNode.end(); ++it ) {
            const auto key = it->first;
            const auto value = it->second;
            if ( key.IsScalar() && value.IsScalar() ) {
                page.form.chords.push_back (
                    { key.as<std::string>(), value.as<std::string>() } );
            }
        }
    }

    for ( auto it = node.begin(); it != node.end(); ++it ) {
        if ( !it->first.IsScalar() ) {
            continue;
        }
        const auto key = it->first.as<std::string>();
        if ( isKnownKey ( key ) ) {
            continue;
        }
        UnknownSetting unknown;
        unknown.key = key;
        unknown.renderedValue = yamlScalarOrDump ( it->second );
        page.unknownKeys.push_back ( std::move ( unknown ) );
    }

    bool tokenOk = false;
    page.token = makeToken ( page.effectiveBytes, page.targetPath, tokenOk );
    if ( !tokenOk ) {
        page.error = "Unable to read the save target state " + page.targetPath;
        return page;
    }
    page.ok = true;
    return page;
}

std::string hemiola::dashboard::Dashboard::makeToken ( const std::string& effectiveBytes,
                                                        const std::string& targetPath,
                                                        bool& ok ) const
{
    std::string snapshot;
    appendLengthPrefixed ( snapshot, "hemiola-settings-v1" );
    appendLengthPrefixed ( snapshot, effectiveBytes );
    const bool targetExists = fileExists ( targetPath );
    snapshot.push_back ( targetExists ? '\x01' : '\x00' );
    if ( targetExists ) {
        std::string targetBytes;
        if ( !readFileBytes ( targetPath, targetBytes ) ) {
            ok = false;
            return "";
        }
        appendLengthPrefixed ( snapshot, targetBytes );
    }
    ok = true;
    return hexEncode ( snapshot );
}

bool hemiola::dashboard::Dashboard::currentDiskSnapshot ( std::string& snapshot,
                                                          std::string& effectiveBytes,
                                                          std::string& targetPath ) const
{
    const auto effectivePath = settings::path();
    targetPath = settings::savePath();
    if ( !readFileBytes ( effectivePath, effectiveBytes ) ) {
        return false;
    }
    bool ok = false;
    snapshot = makeToken ( effectiveBytes, targetPath, ok );
    return ok;
}

std::string hemiola::dashboard::Dashboard::writeSettingsFile (
    const SettingsForm& form, const YAML::Node& effectiveNode ) const
{
    std::string out;
    out += kLogBlock;
    out += "log_level: " + quoteScalar ( toLower ( form.logLevel ) ) + "\n";
    out += kThresholdBlock;
    const auto threshold = parseChordThresholdMs ( form.threshold );
    out += "chord_threshold_ms: "
           + std::to_string ( threshold ? threshold->count() : 100 ) + "\n";
    out += "dup: " + quoteScalar ( form.dup ) + "\n";
    out += "plural: " + quoteScalar ( form.plural ) + "\n";
    out += "past: " + quoteScalar ( form.past ) + "\n";
    out += kChordsBlock;
    if ( form.chords.empty() ) {
        out += "chords: {}\n";
    } else {
        out += "chords:\n";
        for ( const auto& row : form.chords ) {
            out += "  " + quoteScalar ( row.word ) + ": " + quoteScalar ( row.chord ) + "\n";
        }
    }
    if ( effectiveNode && effectiveNode.IsMap() ) {
        for ( auto it = effectiveNode.begin(); it != effectiveNode.end(); ++it ) {
            if ( !it->first.IsScalar() ) {
                continue;
            }
            const auto key = it->first.as<std::string>();
            if ( isKnownKey ( key ) ) {
                continue;
            }
            const auto value = it->second;
            if ( value && value.IsScalar() ) {
                out += quoteScalar ( key ) + ": " + quoteScalar ( yamlScalarOrDump ( value ) )
                       + "\n";
            } else {
                out += quoteScalar ( key ) + ":\n";
                out += indentDump ( YAML::Dump ( value ), "  " );
            }
        }
    }
    return out;
}

bool hemiola::dashboard::Dashboard::saveAtomically ( const std::string& targetPath,
                                                     const std::string& contents,
                                                     std::string& error ) const
{
    const auto path = std::filesystem::path ( targetPath );
    const auto directory = path.parent_path();
    if ( directory.empty() ) {
        error = "Save directory is missing: " + targetPath;
        return false;
    }
    std::error_code ec;
    if ( !std::filesystem::is_directory ( directory, ec ) ) {
        error = "Save directory is missing: " + directory.string();
        return false;
    }

    const auto base = path.filename().string().empty() ? std::string ( "settings.yml" )
                                                       : path.filename().string();
    const auto pid = static_cast<long long> ( ::getpid() );
    std::string tempPath;
    int fd = -1;
    for ( int attempt = 0; attempt < 100 && fd < 0; ++attempt ) {
        static std::atomic<unsigned long> sequence { 0 };
        const auto seq = sequence.fetch_add ( 1, std::memory_order_relaxed );
        tempPath = ( directory / ( "." + base + ".tmp." + std::to_string ( pid ) + "."
                                    + std::to_string ( seq ) ) )
                       .string();
        fd = ::open ( tempPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_TRUNC, 0660 );
    }
    if ( fd < 0 ) {
        error = "Cannot write to save directory " + directory.string() + ": "
                + std::strerror ( errno );
        return false;
    }

    auto fail = [&] ( const std::string& reason ) {
        error = "Failed to write " + targetPath + " in " + directory.string() + ": " + reason;
        if ( fd >= 0 ) {
            ::close ( fd );
            fd = -1;
        }
        ::unlink ( tempPath.c_str() );
        return false;
    };

    if ( ::fchmod ( fd, 0660 ) != 0 ) {
        return fail ( std::strerror ( errno ) );
    }
    if ( writeAll ( fd, contents ) != 0 ) {
        return fail ( std::strerror ( errno ) );
    }
    if ( ::fsync ( fd ) != 0 ) {
        return fail ( std::strerror ( errno ) );
    }
    if ( ::close ( fd ) != 0 ) {
        const auto reason = std::strerror ( errno );
        fd = -1;
        return fail ( reason );
    }
    fd = -1;
    if ( ::rename ( tempPath.c_str(), targetPath.c_str() ) != 0 ) {
        return fail ( std::strerror ( errno ) );
    }
    return true;
}

hemiola::dashboard::Response hemiola::dashboard::Dashboard::handleGet()
{
    std::lock_guard<std::mutex> lock { m_Mutex };
    auto page = loadPage();
    if ( !page.ok ) {
        Response response;
        response.status = 500;
        response.body = buildResultPage ( "Hemiola Settings Error", {}, page.error );
        return response;
    }
    Response response;
    response.body = buildPage (
        page.form, page.unknownKeys, page.token, page.effectivePath, page.targetPath );
    return response;
}

hemiola::dashboard::Response hemiola::dashboard::Dashboard::handlePost (
    const std::string& formBody )
{
    std::lock_guard<std::mutex> lock { m_Mutex };
    const auto params = parseForm ( formBody );

    std::string token;
    SettingsForm form;
    std::vector<std::string> words;
    std::vector<std::string> chords;
    bool hasLog = false;
    bool hasThreshold = false;
    bool hasDup = false;
    bool hasPlural = false;
    bool hasPast = false;
    for ( const auto& [name, value] : params ) {
        if ( name == "token" ) {
            token = value;
        } else if ( name == "log_level" ) {
            form.logLevel = value;
            hasLog = true;
        } else if ( name == "chord_threshold_ms" ) {
            form.threshold = value;
            hasThreshold = true;
        } else if ( name == "dup" ) {
            form.dup = value;
            hasDup = true;
        } else if ( name == "plural" ) {
            form.plural = value;
            hasPlural = true;
        } else if ( name == "past" ) {
            form.past = value;
            hasPast = true;
        } else if ( name == "word" ) {
            words.push_back ( value );
        } else if ( name == "chord" ) {
            chords.push_back ( value );
        }
    }
    if ( words.size() != chords.size() ) {
        Response response;
        response.status = 400;
        response.body = buildResultPage (
            "Invalid Submission", {}, "Chord row fields are incomplete. Reload the page and retry." );
        return response;
    }
    for ( std::size_t i = 0; i < words.size(); ++i ) {
        form.chords.push_back ( { words [i], chords [i] } );
    }

    // Version token check before any validation or write.
    std::string currentSnapshot;
    std::string currentBytes;
    std::string targetPath;
    if ( !currentDiskSnapshot ( currentSnapshot, currentBytes, targetPath )
         || token != currentSnapshot ) {
        Response response;
        response.status = 409;
        response.body = buildResultPage (
            "Settings Changed", {}, "Settings changed on disk. Reload the page before saving." );
        LOG ( WARN, "Settings save refused: stale version token" );
        return response;
    }

    YAML::Node effectiveNode;
    try {
        effectiveNode = YAML::Load ( currentBytes );
    } catch ( const std::exception& exc ) {
        Response response;
        response.status = 409;
        response.body = buildResultPage (
            "Settings Changed", {}, "Settings cannot be parsed. Reload the page before saving." );
        LOG ( WARN, "Settings save refused: invalid effective settings: {}", exc.what() );
        return response;
    }

    std::vector<std::string> errors;
    std::vector<std::string> warnings;

    if ( !hasLog || !validLogLevel ( form.logLevel ) ) {
        errors.push_back (
            "log_level: must be one of trace, debug, info, warn, error, critical, or off" );
    }
    std::optional<std::chrono::milliseconds> thresholdValue;
    if ( !hasThreshold ) {
        errors.push_back ( "chord_threshold_ms: must be a positive whole number" );
    } else {
        thresholdValue = parseChordThresholdMs ( form.threshold );
        if ( !thresholdValue ) {
            errors.push_back ( "chord_threshold_ms: must be a positive whole number" );
        }
    }

    auto validateSpecial = [&errors] ( const std::string& name,
                                       const std::string& value,
                                       bool present ) {
        bool invalid = !present || value.empty();
        for ( const auto c : value ) {
            if ( c == '+'
                 || std::isspace ( static_cast<unsigned char> ( c ) ) != 0 ) {
                invalid = true;
            }
        }
        if ( invalid ) {
            errors.push_back ( name + ": special must not be empty, contain '+', or contain "
                                      "whitespace" );
        }
    };
    validateSpecial ( "dup", form.dup, hasDup );
    validateSpecial ( "plural", form.plural, hasPlural );
    validateSpecial ( "past", form.past, hasPast );

    if ( errors.empty() ) {
        const std::array<std::string, 3> markers { form.dup, form.plural, form.past };
        const auto specialKeys = resolveSpecialKeys ( m_KeyTable, markers );
        ChordMap effectiveMap;

        for ( std::size_t i = 0; i < form.chords.size(); ++i ) {
            const auto& row = form.chords [i];
            const auto rowNumber = std::to_string ( i + 1 );
            if ( row.word.empty() ) {
                errors.push_back ( "Chord row " + rowNumber + ": word is empty" );
                continue;
            }
            for ( std::size_t j = 0; j < i; ++j ) {
                if ( form.chords [j].word == row.word ) {
                    errors.push_back ( "Chord row " + rowNumber + ": word \"" + row.word
                                       + "\" duplicates another word" );
                    break;
                }
            }
            const bool onlyWhitespace = std::all_of (
                row.chord.begin(), row.chord.end(), [] ( unsigned char c ) {
                    return std::isspace ( c ) != 0;
                } );
            if ( row.chord.empty() || onlyWhitespace ) {
                errors.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                   + "\"): chord is empty" );
                continue;
            }

            const auto parsed = parseChordCandidates (
                row.chord, m_KeyTable, specialKeys, markers );
            if ( !parsed.unknownCharacters.empty() ) {
                errors.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                   + "\"): unknown character \""
                                   + parsed.unknownCharacters.front() + "\"" );
                continue;
            }
            if ( !parsed.unknownSpecials.empty() ) {
                errors.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                   + "\"): unknown special \""
                                   + parsed.unknownSpecials.front() + "\"" );
                continue;
            }

            bool keptAny = false;
            for ( const auto& candidate : parsed.candidates ) {
                if ( candidate.size() < 2 ) {
                    warnings.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                         + "\"): chord \"" + row.chord
                                         + "\" candidate resolves to fewer than two distinct keys; "
                                           "dropping that candidate" );
                    continue;
                }
                keptAny = true;
                const auto found = effectiveMap.find ( candidate );
                if ( found == effectiveMap.end() ) {
                    effectiveMap.emplace ( candidate, row.word );
                } else if ( found->second != row.word ) {
                    warnings.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                         + "\"): chord \"" + row.chord
                                         + "\" clashes with word \"" + found->second
                                         + "\"; the earlier word wins" );
                }
            }
            if ( !keptAny ) {
                errors.push_back ( "Chord row " + rowNumber + " (\"" + row.word
                                   + "\"): chord \"" + row.chord
                                   + "\" resolves to fewer than two distinct keys" );
            }
        }
    }

    if ( !errors.empty() ) {
        std::ostringstream message;
        for ( const auto& error : errors ) {
            message << error << "\n";
        }
        Response response;
        response.status = 400;
        response.body = buildResultPage ( "Invalid Settings", warnings, message.str() );
        LOG ( WARN, "Settings validation refused: {}", errors.front() );
        return response;
    }

    const auto loadedLogNode = effectiveNode ? effectiveNode ["log_level"] : YAML::Node {};
    std::string loadedLog = "info";
    if ( loadedLogNode && loadedLogNode.IsScalar() ) {
        loadedLog = toLower ( loadedLogNode.as<std::string>() );
    }
    if ( toLower ( form.logLevel ) != loadedLog ) {
        warnings.push_back ( "log_level changed; it takes effect only after a hemiola restart. Run: "
                             "sudo systemctl restart hemiola.service" );
    }

    const auto contents = writeSettingsFile ( form, effectiveNode );
    std::string saveError;
    if ( !saveAtomically ( targetPath, contents, saveError ) ) {
        Response response;
        response.status = 500;
        response.body = buildResultPage ( "Settings Save Failed", warnings, saveError );
        LOG ( ERROR, "Settings save failed: {}", saveError );
        return response;
    }

    Response response;
    response.body = buildResultPage (
        "Settings Saved", warnings, "Saved settings to " + targetPath );
    LOG ( INFO, "Saved settings to {}", targetPath );
    return response;
}
