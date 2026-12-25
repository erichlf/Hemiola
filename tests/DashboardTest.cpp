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
// Match the cap compiled into the dashboard HTTP server adapter.
#define CPPHTTPLIB_FORM_URL_ENCODED_PAYLOAD_MAX_LENGTH ( 1024 * 1024 )

#include "Dashboard.h"
#include "DashboardHttp.h"
#include "DashboardInternal.h"
#include "KeyChords.h"
#include "KeyMapLoader.h"
#include "KeyTable.h"
#include "Settings.h"
#include "TestFixtures.h"

#include <gtest/gtest.h>
#include <httplib.h>
#include <sys/stat.h>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    namespace fs = std::filesystem;

    using hemiola::test::readFile;
    using hemiola::test::TempTree;
    using hemiola::test::writeFile;

    static_assert ( CPPHTTPLIB_FORM_URL_ENCODED_PAYLOAD_MAX_LENGTH
                        == hemiola::dashboard::kMaxHttpPayloadBytes,
                    "test client must use the server payload cap" );

    hemiola::dashboard::PathProvider pathsFor ( const fs::path& pi,
                                                const fs::path& installed,
                                                const fs::path& repo )
    {
        return [pi, installed, repo] {
            std::error_code ec;
            if ( fs::exists ( pi, ec ) ) {
                return hemiola::dashboard::SettingsPaths { pi.string(), pi.string() };
            }
            if ( fs::exists ( installed, ec ) ) {
                return hemiola::dashboard::SettingsPaths { installed.string(), pi.string() };
            }
            return hemiola::dashboard::SettingsPaths { repo.string(), pi.string() };
        };
    }

    hemiola::dashboard::PathProvider pathsFor ( const TempTree& tree )
    {
        return pathsFor ( tree.pi(), tree.installed(), tree.repo() );
    }

    std::string htmlUnescape ( std::string text )
    {
        struct Pair
        {
            const char* from;
            const char* to;
        };
        const std::vector<Pair> pairs { { "&quot;", "\"" },
                                        { "&#39;", "'" },
                                        { "&lt;", "<" },
                                        { "&gt;", ">" },
                                        { "&amp;", "&" } };
        for ( const auto& pair : pairs ) {
            std::size_t pos = 0;
            while ( ( pos = text.find ( pair.from, pos ) ) != std::string::npos ) {
                text.replace ( pos, std::strlen ( pair.from ), pair.to );
                pos += std::strlen ( pair.to );
            }
        }
        return text;
    }

    std::string extractInputValue ( const std::string& html, const std::string& name )
    {
        const std::string needle = "name=\"" + name + "\" value=\"";
        const auto start = html.find ( needle );
        if ( start == std::string::npos ) {
            return "";
        }
        const auto valueStart = start + needle.size();
        const auto end = html.find ( '"', valueStart );
        if ( end == std::string::npos ) {
            return "";
        }
        return htmlUnescape ( html.substr ( valueStart, end - valueStart ) );
    }

    std::string extractToken ( const std::string& html )
    {
        return extractInputValue ( html, "token" );
    }

    std::vector<std::string> extractInputValues ( const std::string& html, const std::string& name )
    {
        std::vector<std::string> values;
        const std::string needle = "name=\"" + name + "\" value=\"";
        std::size_t pos = 0;
        while ( ( pos = html.find ( needle, pos ) ) != std::string::npos ) {
            const auto valueStart = pos + needle.size();
            const auto end = html.find ( '"', valueStart );
            if ( end == std::string::npos ) {
                break;
            }
            values.push_back ( htmlUnescape ( html.substr ( valueStart, end - valueStart ) ) );
            pos = end + 1;
        }
        return values;
    }

    std::vector<std::pair<std::string, std::string>> extractRows ( const std::string& html )
    {
        const auto words = extractInputValues ( html, "word" );
        const auto chords = extractInputValues ( html, "chord" );
        std::vector<std::pair<std::string, std::string>> rows;
        for ( std::size_t i = 0; i < std::min ( words.size(), chords.size() ); ++i ) {
            rows.emplace_back ( words [i], chords [i] );
        }
        return rows;
    }

    std::string formEncode ( const std::string& token,
                             const std::string& logLevel,
                             const std::string& threshold,
                             const std::string& dup,
                             const std::string& plural,
                             const std::string& past,
                             const std::vector<std::pair<std::string, std::string>>& rows )
    {
        auto encode = [] ( const std::string& value ) {
            std::ostringstream out;
            out << std::hex << std::uppercase;
            for ( const auto c : value ) {
                const auto uc = static_cast<unsigned char> ( c );
                if ( std::isalnum ( uc ) || c == '-' || c == '_' || c == '.' || c == '~' ) {
                    out << c;
                } else if ( c == ' ' ) {
                    out << '+';
                } else {
                    out << '%' << std::setw ( 2 ) << std::setfill ( '0' )
                        << static_cast<unsigned int> ( uc );
                }
            }
            return out.str();
        };
        std::vector<std::pair<std::string, std::string>> fields {
            { "token", token }, { "log_level", logLevel }, { "chord_threshold_ms", threshold },
            { "dup", dup },     { "plural", plural },      { "past", past },
        };
        for ( const auto& row : rows ) {
            fields.emplace_back ( "word", row.first );
            fields.emplace_back ( "chord", row.second );
        }
        std::string body;
        for ( const auto& [name, value] : fields ) {
            if ( !body.empty() ) {
                body += '&';
            }
            body += encode ( name ) + "=" + encode ( value );
        }
        return body;
    }

    std::string formEncode ( const std::string& token,
                             const hemiola::dashboard::SettingsForm& form )
    {
        std::vector<std::pair<std::string, std::string>> rows;
        for ( const auto& row : form.chords ) {
            rows.emplace_back ( row.word, row.chord );
        }
        return formEncode ( token,
                            form.logLevel,
                            form.threshold,
                            form.dup,
                            form.plural,
                            form.past,
                            rows );
    }

    std::string shippedConfigPath()
    {
        return std::string ( HEMIOLA_SOURCE_DIR ) + "/config/settings.yml";
    }

    hemiola::dashboard::SettingsForm shippedFormFromPage ( const std::string& html )
    {
        hemiola::dashboard::SettingsForm form;
        form.logLevel = extractInputValue ( html, "log_level" );
        form.threshold = extractInputValue ( html, "chord_threshold_ms" );
        form.dup = extractInputValue ( html, "dup" );
        form.plural = extractInputValue ( html, "plural" );
        form.past = extractInputValue ( html, "past" );
        for ( const auto& [word, chord] : extractRows ( html ) ) {
            form.chords.push_back ( { word, chord } );
        }
        return form;
    }

    std::string commentBlockAbove ( const std::string& yaml, const std::string& key )
    {
        const auto keyLine = "\n" + key + ":";
        auto pos = yaml.find ( keyLine );
        if ( pos == std::string::npos ) {
            return "";
        }
        ++pos;
        if ( pos == 0 && yaml.rfind ( key + ":", 0 ) != 0 ) {
            return "";
        }
        std::vector<std::string> lines;
        auto lineStart = pos;
        while ( lineStart > 0 ) {
            const auto previousEnd = lineStart - 1;
            const auto previousStart = yaml.rfind ( '\n', previousEnd - 1 );
            const auto begin = previousStart == std::string::npos ? 0 : previousStart + 1;
            const auto line = yaml.substr ( begin, previousEnd - begin );
            if ( line.empty() || line.front() != '#' ) {
                break;
            }
            lines.push_back ( line );
            lineStart = begin;
        }
        std::reverse ( lines.begin(), lines.end() );
        std::string block;
        for ( const auto& line : lines ) {
            block += line + "\n";
        }
        return block;
    }

    std::string baseConfig ( const std::string& extra = "" )
    {
        return "log_level: info\n"
               "chord_threshold_ms: 100\n"
               "dup: \"=\"\n"
               "plural: \";\"\n"
               "past: \",\"\n"
               "chords:\n"
               "  begin: bg\n"
               "  began: bg + past\n"
               "  earth: e + dup\n"
               + extra;
    }
}

TEST ( DashboardTest, getRendersEffectiveValuesDefaultsAndUnknownKeys )
{
    TempTree tree;
    writeFile ( tree.installed(),
                "custom_key: keep me\n"
                "chords:\n"
                "  begin: bg\n"
                "  earth: e + dup\n" );
    writeFile ( tree.repo(), "log_level: error\n" );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );

    const auto response = dashboard.handleGet();

    ASSERT_EQ ( response.status, 200 );
    EXPECT_EQ ( extractInputValue ( response.body, "log_level" ), "info" );
    EXPECT_EQ ( extractInputValue ( response.body, "chord_threshold_ms" ), "100" );
    EXPECT_EQ ( extractInputValue ( response.body, "dup" ), "=" );
    EXPECT_EQ ( extractInputValue ( response.body, "plural" ), ";" );
    EXPECT_EQ ( extractInputValue ( response.body, "past" ), "," );
    const auto rows = extractRows ( response.body );
    ASSERT_EQ ( rows.size(), 2u );
    EXPECT_EQ ( rows [0].first, "begin" );
    EXPECT_EQ ( rows [0].second, "bg" );
    EXPECT_EQ ( rows [1].first, "earth" );
    EXPECT_EQ ( rows [1].second, "e + dup" );
    EXPECT_FALSE ( extractToken ( response.body ).empty() );
    EXPECT_NE ( response.body.find ( "custom_key" ), std::string::npos );
    EXPECT_NE ( response.body.find ( "keep me" ), std::string::npos );
    EXPECT_EQ ( response.body.find ( "name=\"custom_key\"" ), std::string::npos );
}

TEST ( DashboardTest, getReportsInvalidYamlWithoutFormAndRecovers )
{
    TempTree tree;
    writeFile ( tree.installed(), "chord_threshold_ms: [unclosed\n" );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );

    const auto broken = dashboard.handleGet();
    EXPECT_NE ( broken.status, 200 );
    EXPECT_NE ( broken.body.find ( "Invalid YAML" ), std::string::npos );
    EXPECT_EQ ( broken.body.find ( "<form" ), std::string::npos );
    EXPECT_FALSE ( fs::exists ( tree.pi() ) );

    writeFile ( tree.installed(), baseConfig() );
    const auto recovered = dashboard.handleGet();
    EXPECT_EQ ( recovered.status, 200 );
    EXPECT_NE ( recovered.body.find ( "<form" ), std::string::npos );
    EXPECT_EQ ( extractInputValue ( recovered.body, "chord_threshold_ms" ), "100" );
    EXPECT_EQ ( extractRows ( recovered.body ).size(), 3u );
}

TEST ( DashboardTest, getRejectsNonMapChordsWithoutFormAndRecovers )
{
    TempTree tree;
    const std::string invalid
        = "log_level: info\nchord_threshold_ms: 100\ndup: \"=\"\n"
          "plural: \";\"\npast: \",\"\nchords: [begin]\n";
    writeFile ( tree.installed(), invalid );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );

    const auto broken = dashboard.handleGet();
    EXPECT_NE ( broken.status, 200 );
    EXPECT_NE ( broken.body.find ( "chords" ), std::string::npos );
    EXPECT_EQ ( broken.body.find ( "<form" ), std::string::npos );
    EXPECT_FALSE ( fs::exists ( tree.pi() ) );

    writeFile ( tree.installed(), baseConfig() );
    const auto recovered = dashboard.handleGet();
    EXPECT_EQ ( recovered.status, 200 );
    EXPECT_NE ( recovered.body.find ( "<form" ), std::string::npos );
    EXPECT_EQ ( extractRows ( recovered.body ).size(), 3u );
}

TEST ( DashboardTest, getRejectsNestedChordEntriesWithoutFormAndRecovers )
{
    const std::vector<std::string> invalidChords {
        "chords:\n  begin: [bg]\n",
        "chords:\n  ? [begin]\n  : bg\n",
    };
    for ( const auto& chordBlock : invalidChords ) {
        SCOPED_TRACE ( chordBlock );
        TempTree tree;
        writeFile ( tree.installed(),
                    "log_level: info\nchord_threshold_ms: 100\ndup: \"=\"\n"
                    "plural: \";\"\npast: \",\"\n"
                        + chordBlock );
        hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                                  pathsFor ( tree ) );

        const auto broken = dashboard.handleGet();
        EXPECT_NE ( broken.status, 200 );
        EXPECT_NE ( broken.body.find ( "chords" ), std::string::npos );
        EXPECT_EQ ( broken.body.find ( "<form" ), std::string::npos );
        EXPECT_FALSE ( fs::exists ( tree.pi() ) );
    }
}

TEST ( DashboardTest, firstSaveCreatesPiFileAndLeavesInstalledAndRepoUnchanged )
{
    TempTree tree;
    const std::string initial = baseConfig();
    writeFile ( tree.installed(), initial );
    const std::string repoContents = "chord_threshold_ms: 125\n";
    writeFile ( tree.repo(), repoContents );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );

    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    EXPECT_FALSE ( fs::exists ( tree.pi() ) );
    const auto token = extractToken ( page.body );

    auto form = shippedFormFromPage ( page.body );
    form.threshold = "75";
    form.chords [1].chord = "bg + dup";
    form.chords.push_back ( { "added", "ad" } );
    form.chords.erase ( form.chords.begin() + 2 );  // delete earth row

    const auto saved = dashboard.handlePost ( formEncode ( token, form ) );
    ASSERT_EQ ( saved.status, 200 ) << saved.body;
    ASSERT_TRUE ( fs::exists ( tree.pi() ) );
    EXPECT_EQ ( readFile ( tree.installed() ), initial );
    EXPECT_EQ ( readFile ( tree.repo() ), repoContents );

    const auto savedNode = YAML::LoadFile ( tree.pi().string() );
    EXPECT_EQ ( savedNode ["chord_threshold_ms"].as<int>(), 75 );
    ASSERT_TRUE ( savedNode ["chords"].IsMap() );
    EXPECT_EQ ( savedNode ["chords"]["began"].as<std::string>(), "bg + dup" );
    EXPECT_EQ ( savedNode ["chords"]["added"].as<std::string>(), "ad" );
    EXPECT_FALSE ( savedNode ["chords"]["earth"] );

    const auto nextPage = dashboard.handleGet();
    ASSERT_EQ ( nextPage.status, 200 );
    EXPECT_EQ ( extractInputValue ( nextPage.body, "chord_threshold_ms" ), "75" );
    const auto rows = extractRows ( nextPage.body );
    ASSERT_EQ ( rows.size(), 3u );
    EXPECT_EQ ( rows [0].first, "begin" );
    EXPECT_EQ ( rows [1].first, "began" );
    EXPECT_EQ ( rows [2].first, "added" );
}

TEST ( DashboardTest, validationErrorsLeaveFilesUntouchedAndCreateNoPiFile )
{
    struct ErrorCase
    {
        std::string name;
        std::string logLevel;
        std::string threshold;
        std::string dup;
        std::string plural;
        std::string past;
        std::vector<std::pair<std::string, std::string>> rows;
        std::string expectedText;
        std::string fixture;
    };
    const std::vector<ErrorCase> cases {
        { "bad log level",
          "verbose",
          "100",
          "=",
          ";",
          ",",
          { { "begin", "bg" } },
          "log_level",
          "" },
        { "bad threshold",
          "info",
          "75ms",
          "=",
          ";",
          ",",
          { { "begin", "bg" } },
          "chord_threshold_ms",
          "" },
        { "zero threshold",
          "info",
          "0",
          "=",
          ";",
          ",",
          { { "begin", "bg" } },
          "chord_threshold_ms",
          "" },
        { "empty special", "info", "100", "", ";", ",", { { "begin", "bg" } }, "dup", "" },
        { "special plus", "info", "100", "+", ";", ",", { { "begin", "bg" } }, "dup", "" },
        { "special whitespace", "info", "100", "=", ";", ", ", { { "begin", "bg" } }, "past", "" },
        { "empty word", "info", "100", "=", ";", ",", { { "", "bg" } }, "word", "" },
        { "duplicate word",
          "info",
          "100",
          "=",
          ";",
          ",",
          { { "begin", "bg" }, { "begin", "bn" } },
          "duplicates",
          "" },
        { "empty chord", "info", "100", "=", ";", ",", { { "begin", "" } }, "chord", "" },
        { "unknown special", "info", "100", "=", ";", ",", { { "begin", "bg+foo" } }, "begin", "" },
        { "single letter chord", "info", "100", "=", ";", ",", { { "a", "a" } }, "row 1", "" },
        { "unknown character on non-US map",
          "info",
          "100",
          "=",
          ";",
          "=",
          { { "begin", "b#" } },
          "unknown character",
          TEST_FIXTURE_DIR "/dumpkeys_fr_azerty.txt" },
        { "untypeable word on non-US map",
          "info",
          "100",
          "=",
          ";",
          "=",
          { { "ba#", "bg" } },
          "unknown character",
          TEST_FIXTURE_DIR "/dumpkeys_fr_azerty.txt" },
        { "unmapped special on non-US map",
          "info",
          "100",
          "=",
          ";",
          ",",
          { { "begin", "bg" } },
          "past",
          TEST_FIXTURE_DIR "/dumpkeys_fr_azerty.txt" },
    };

    for ( const auto& errorCase : cases ) {
        SCOPED_TRACE ( errorCase.name );
        TempTree tree;
        const std::string initial = baseConfig();
        writeFile ( tree.installed(), initial );
        auto keyTable = std::make_shared<hemiola::KeyTable>();
        if ( !errorCase.fixture.empty() ) {
            keyTable = std::make_shared<hemiola::KeyTable> (
                hemiola::parseDumpkeys ( readFile ( errorCase.fixture ) ) );
        }
        hemiola::dashboard::Dashboard dashboard ( keyTable, pathsFor ( tree ) );
        const auto page = dashboard.handleGet();
        ASSERT_EQ ( page.status, 200 );
        const auto token = extractToken ( page.body );

        const auto response = dashboard.handlePost ( formEncode ( token,
                                                                  errorCase.logLevel,
                                                                  errorCase.threshold,
                                                                  errorCase.dup,
                                                                  errorCase.plural,
                                                                  errorCase.past,
                                                                  errorCase.rows ) );
        EXPECT_EQ ( response.status, 400 ) << response.body;
        EXPECT_FALSE ( fs::exists ( tree.pi() ) );
        EXPECT_EQ ( readFile ( tree.installed() ), initial );
        const auto lowered = [&response] {
            std::string body = response.body;
            std::transform ( body.begin(), body.end(), body.begin(), [] ( unsigned char c ) {
                return static_cast<char> ( std::tolower ( c ) );
            } );
            return body;
        }();
        EXPECT_NE ( lowered.find ( errorCase.expectedText ), std::string::npos ) << response.body;
    }
}

TEST ( DashboardTest, droppedCandidateGivesWarningAndSaves )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig ( "  begin_alt: bg\n" ) );
    hemiola::CharMap layout;
    layout [KEY_A] = "q";
    layout [KEY_Q] = "q";
    auto keyTable = std::make_shared<hemiola::KeyTable> ( layout );
    hemiola::dashboard::Dashboard dashboard ( keyTable, pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );

    const auto response
        = dashboard.handlePost ( formEncode ( token,
                                              "info",
                                              "100",
                                              "=",
                                              ";",
                                              ",",
                                              { { "foo", "qq" }, { "begin", "bg" } } ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;
    EXPECT_NE ( response.body.find ( "fewer than two distinct keys" ), std::string::npos );
    EXPECT_NE ( response.body.find ( "foo" ), std::string::npos );
    EXPECT_NE ( response.body.find ( "qq" ), std::string::npos );
    const auto saved = YAML::LoadFile ( tree.pi().string() );
    EXPECT_EQ ( saved ["chords"]["foo"].as<std::string>(), "qq" );
}

TEST ( DashboardTest, twoKeySpecialChordIsValidAndSingleLetterIsInvalid )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    hemiola::dashboard::Dashboard dashboard ( keyTable, pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );

    const auto bad = dashboard.handlePost (
        formEncode ( token, "info", "100", "=", ";", ",", { { "a", "a" } } ) );
    EXPECT_EQ ( bad.status, 400 );
    EXPECT_FALSE ( fs::exists ( tree.pi() ) );

    const auto good = dashboard.handlePost (
        formEncode ( token, "info", "100", "=", ";", ",", { { "earth", "e + dup" } } ) );
    ASSERT_EQ ( good.status, 200 ) << good.body;
    const auto saved = YAML::LoadFile ( tree.pi().string() );
    const auto chords = std::make_shared<hemiola::KeyChords> ( keyTable );
    ASSERT_TRUE ( chords->buildMap ( saved ) );
    EXPECT_EQ ( chords->getWord ( "e+dup" ), "earth" );
}

TEST ( DashboardTest, staleTokenIsRejectedForEffectiveFileAndPiChanges )
{
    {
        TempTree tree;
        const std::string initial = baseConfig();
        writeFile ( tree.installed(), initial );
        hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                                  pathsFor ( tree ) );
        const auto page = dashboard.handleGet();
        const auto token = extractToken ( page.body );
        const auto form = shippedFormFromPage ( page.body );
        const std::string edited = initial + "# hand edit\n";
        writeFile ( tree.installed(), edited );

        const auto response = dashboard.handlePost ( formEncode ( token, form ) );
        EXPECT_EQ ( response.status, 409 );
        EXPECT_NE ( response.body.find ( "Reload the page" ), std::string::npos );
        EXPECT_FALSE ( fs::exists ( tree.pi() ) );
        EXPECT_EQ ( readFile ( tree.installed() ), edited );
    }
    {
        TempTree tree;
        writeFile ( tree.installed(), baseConfig() );
        hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                                  pathsFor ( tree ) );
        const auto page = dashboard.handleGet();
        const auto token = extractToken ( page.body );
        const auto form = shippedFormFromPage ( page.body );
        const std::string appeared = "chord_threshold_ms: 111\n";
        writeFile ( tree.pi(), appeared );

        const auto response = dashboard.handlePost ( formEncode ( token, form ) );
        EXPECT_EQ ( response.status, 409 );
        EXPECT_NE ( response.body.find ( "Reload the page" ), std::string::npos );
        EXPECT_EQ ( readFile ( tree.pi() ), appeared );
        EXPECT_EQ ( readFile ( tree.installed() ), baseConfig() );
    }
    {
        TempTree tree;
        const std::string initial = baseConfig();
        writeFile ( tree.pi(), initial );
        writeFile ( tree.installed(), baseConfig ( "  other: xy\n" ) );
        hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                                  pathsFor ( tree ) );
        const auto page = dashboard.handleGet();
        ASSERT_EQ ( page.status, 200 );
        const auto token = extractToken ( page.body );
        const auto form = shippedFormFromPage ( page.body );
        const std::string edited = initial + "# changed\n";
        writeFile ( tree.pi(), edited );

        const auto response = dashboard.handlePost ( formEncode ( token, form ) );
        EXPECT_EQ ( response.status, 409 );
        EXPECT_EQ ( readFile ( tree.pi() ), edited );
    }
}

TEST ( DashboardTest, saveRechecksDiskSnapshotImmediatelyBeforeRename )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    const auto basePaths = pathsFor ( tree );
    const std::string handEdit = "chord_threshold_ms: 123\n";
    std::atomic<bool> armed { false };
    std::atomic<int> callsAfterArm { 0 };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(), [&]() {
        if ( armed.load() && callsAfterArm.fetch_add ( 1 ) == 1 ) {
            writeFile ( tree.pi(), handEdit );
        }
        return basePaths();
    } );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );
    const auto form = shippedFormFromPage ( page.body );
    armed.store ( true );

    const auto response = dashboard.handlePost ( formEncode ( token, form ) );
    EXPECT_EQ ( response.status, 409 ) << response.body;
    EXPECT_NE ( response.body.find ( "Reload the page" ), std::string::npos );
    EXPECT_EQ ( readFile ( tree.pi() ), handEdit );
    int tempCount = 0;
    for ( const auto& entry : fs::directory_iterator ( tree.piDir() ) ) {
        if ( entry.path().filename().string().find ( ".tmp." ) != std::string::npos ) {
            ++tempCount;
        }
    }
    EXPECT_EQ ( tempCount, 0 );
}

TEST ( DashboardTest, unknownTopLevelScalarTypesAndTagsArePreserved )
{
    TempTree tree;
    writeFile ( tree.installed(),
                "log_level: info\n"
                "zeta: 42\n"
                "enabled: true\n"
                "nothing: null\n"
                "tagged: !custom hello\n"
                "pinned: !!str 123\n"
                "quoted_num: \"7\"\n"
                "chord_threshold_ms: 100\n"
                "dup: \"=\"\n"
                "plural: \";\"\n"
                "past: \",\"\n"
                "chords:\n"
                "  begin: bg\n" );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto response = dashboard.handlePost (
        formEncode ( extractToken ( page.body ), shippedFormFromPage ( page.body ) ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;

    const auto written = readFile ( tree.pi() );
    EXPECT_NE ( written.find ( "zeta: 42\n" ), std::string::npos ) << written;
    EXPECT_NE ( written.find ( "enabled: true\n" ), std::string::npos ) << written;
    EXPECT_NE ( written.find ( "nothing: ~\n" ), std::string::npos ) << written;
    EXPECT_NE ( written.find ( "tagged: !custom hello\n" ), std::string::npos ) << written;
    EXPECT_NE ( written.find ( "quoted_num: \"7\"\n" ), std::string::npos ) << written;

    const auto node = YAML::LoadFile ( tree.pi().string() );
    EXPECT_EQ ( node ["zeta"].as<int>(), 42 );
    EXPECT_TRUE ( node ["enabled"].as<bool>() );
    EXPECT_TRUE ( node ["nothing"].IsNull() );
    EXPECT_EQ ( node ["tagged"].Scalar(), "hello" );
    EXPECT_EQ ( node ["tagged"].Tag(), "!custom" );
    EXPECT_EQ ( node ["pinned"].Scalar(), "123" );
    EXPECT_EQ ( node ["pinned"].Tag(), "tag:yaml.org,2002:str" );
    EXPECT_EQ ( node ["quoted_num"].Scalar(), "7" );
}

TEST ( DashboardTest, shippedRoundTripPreservesCommentsOrderMap )
{
    TempTree tree;
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    hemiola::dashboard::Dashboard dashboard (
        keyTable,
        pathsFor ( tree.pi(), shippedConfigPath(), tree.repo() ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );
    const auto form = shippedFormFromPage ( page.body );
    EXPECT_NE ( page.body.find ( "type=\"search\"" ), std::string::npos );

    const auto response = dashboard.handlePost ( formEncode ( token, form ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;
    EXPECT_EQ ( response.body.find ( "sudo systemctl restart hemiola.service" ),
                std::string::npos );

    const auto written = readFile ( tree.pi() );
    const auto shipped = readFile ( shippedConfigPath() );
    // Derive the comment blocks from the shipped file above each known key.
    for ( const std::string key : { "log_level", "chord_threshold_ms", "chords" } ) {
        const auto block = commentBlockAbove ( shipped, key );
        ASSERT_FALSE ( block.empty() ) << key;
        EXPECT_NE ( written.find ( block ), std::string::npos ) << key;
    }
    // Fixed key order.
    const auto logPos = written.find ( "log_level:" );
    const auto thresholdPos = written.find ( "chord_threshold_ms:" );
    const auto dupPos = written.find ( "dup:" );
    const auto pluralPos = written.find ( "plural:" );
    const auto pastPos = written.find ( "past:" );
    const auto chordsPos = written.find ( "chords:" );
    EXPECT_LT ( logPos, thresholdPos );
    EXPECT_LT ( thresholdPos, dupPos );
    EXPECT_LT ( dupPos, pluralPos );
    EXPECT_LT ( pluralPos, pastPos );
    EXPECT_LT ( pastPos, chordsPos );

    const auto originalNode = YAML::LoadFile ( shippedConfigPath() );
    const auto writtenNode = YAML::LoadFile ( tree.pi().string() );
    std::vector<std::string> originalOrder;
    for ( auto it = originalNode ["chords"].begin(); it != originalNode ["chords"].end(); ++it ) {
        originalOrder.push_back ( it->first.as<std::string>() );
    }
    std::vector<std::string> writtenOrder;
    for ( auto it = writtenNode ["chords"].begin(); it != writtenNode ["chords"].end(); ++it ) {
        writtenOrder.push_back ( it->first.as<std::string>() );
    }
    EXPECT_EQ ( writtenOrder, originalOrder );

    // Same effective chord map.
    auto before = std::make_shared<hemiola::KeyChords> ( keyTable );
    ASSERT_TRUE ( before->buildMap ( originalNode ) );
    auto after = std::make_shared<hemiola::KeyChords> ( keyTable );
    ASSERT_TRUE ( after->buildMap ( writtenNode ) );
    for ( const auto& row : form.chords ) {
        EXPECT_EQ ( before->getWord ( row.chord ), after->getWord ( row.chord ) ) << row.chord;
    }
}

TEST ( DashboardTest, clashGivesWarningAndSaves )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    hemiola::dashboard::Dashboard dashboard ( keyTable, pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );

    const auto response
        = dashboard.handlePost ( formEncode ( token,
                                              "info",
                                              "100",
                                              "=",
                                              ";",
                                              ",",
                                              { { "begin", "bg" }, { "begun", "bg" } } ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;
    EXPECT_NE ( htmlUnescape ( response.body ).find ( "clashes with word \"begin\"" ),
                std::string::npos );
    ASSERT_TRUE ( fs::exists ( tree.pi() ) );
    const auto saved = YAML::LoadFile ( tree.pi().string() );
    EXPECT_EQ ( saved ["chords"]["begin"].as<std::string>(), "bg" );
    EXPECT_EQ ( saved ["chords"]["begun"].as<std::string>(), "bg" );
}

TEST ( DashboardTest, logLevelChangeWarnsWithRestartCommandAndSavesLowercase )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    const auto token = extractToken ( page.body );
    auto form = shippedFormFromPage ( page.body );
    form.logLevel = "DEBUG";
    form.threshold = "75";

    const auto response = dashboard.handlePost ( formEncode ( token, form ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;
    EXPECT_NE ( response.body.find ( "log_level" ), std::string::npos );
    EXPECT_NE ( response.body.find ( "sudo systemctl restart hemiola.service" ),
                std::string::npos );
    const auto saved = YAML::LoadFile ( tree.pi().string() );
    EXPECT_EQ ( saved ["log_level"].as<std::string>(), "debug" );
    EXPECT_EQ ( saved ["chord_threshold_ms"].as<int>(), 75 );
}

TEST ( DashboardTest, logLevelRestartWarningNormalizesInvalidLoadedValue )
{
    struct Case
    {
        std::string loaded;
        std::string submitted;
        bool expectWarning;
    };
    const std::vector<Case> cases {
        { "banana", "info", false },
        { "DEBUG", "debug", false },
        { "banana", "debug", true },
    };
    for ( const auto& testCase : cases ) {
        SCOPED_TRACE ( testCase.loaded + " -> " + testCase.submitted );
        TempTree tree;
        writeFile ( tree.installed(),
                    "log_level: " + testCase.loaded
                        + "\nchord_threshold_ms: 100\ndup: \"=\"\nplural: \";\"\n"
                          "past: \",\"\nchords:\n  begin: bg\n  earth: e + dup\n" );
        hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                                  pathsFor ( tree ) );
        const auto page = dashboard.handleGet();
        ASSERT_EQ ( page.status, 200 );
        auto form = shippedFormFromPage ( page.body );
        form.logLevel = testCase.submitted;

        const auto response
            = dashboard.handlePost ( formEncode ( extractToken ( page.body ), form ) );
        ASSERT_EQ ( response.status, 200 ) << response.body;
        const bool warned
            = response.body.find ( "sudo systemctl restart hemiola.service" ) != std::string::npos;
        EXPECT_EQ ( warned, testCase.expectWarning ) << response.body;
    }
}

TEST ( DashboardTest, searchInputSuppressesImplicitFormSubmissionOnEnter )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );

    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto searchPos = page.body.find ( "<input id=\"search\"" );
    ASSERT_NE ( searchPos, std::string::npos );
    const auto tagEnd = page.body.find ( '>', searchPos );
    ASSERT_NE ( tagEnd, std::string::npos );
    const auto searchTag = page.body.substr ( searchPos, tagEnd - searchPos + 1 );
    EXPECT_NE ( searchTag.find ( "onkeydown" ), std::string::npos ) << searchTag;
    EXPECT_NE ( searchTag.find ( "Enter" ), std::string::npos ) << searchTag;
    EXPECT_NE ( searchTag.find ( "preventDefault" ), std::string::npos ) << searchTag;
}

TEST ( DashboardTest, saveButtonIsRenderedNextToAddRowAndAtBottom )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );

    const auto addPos = page.body.find ( "id=\"add-row\"" );
    ASSERT_NE ( addPos, std::string::npos );
    const auto paragraphStart = page.body.rfind ( "<p>", addPos );
    const auto paragraphEnd = page.body.find ( "</p>", addPos );
    ASSERT_NE ( paragraphStart, std::string::npos );
    ASSERT_NE ( paragraphEnd, std::string::npos );
    const auto addParagraph = page.body.substr ( paragraphStart, paragraphEnd - paragraphStart );
    EXPECT_NE ( addParagraph.find ( "type=\"submit\"" ), std::string::npos ) << addParagraph;
    EXPECT_NE ( addParagraph.find ( ">Save<" ), std::string::npos ) << addParagraph;

    const auto tableEnd = page.body.find ( "</table>" );
    ASSERT_NE ( tableEnd, std::string::npos );
    const auto bottomSave = page.body.find ( "id=\"save\"", tableEnd );
    ASSERT_NE ( bottomSave, std::string::npos );
    const auto bottomStart = page.body.rfind ( "<button", bottomSave );
    const auto bottomEnd = page.body.find ( "</button>", bottomSave );
    ASSERT_NE ( bottomStart, std::string::npos );
    ASSERT_NE ( bottomEnd, std::string::npos );
    const auto bottomButton
        = page.body.substr ( bottomStart, bottomEnd - bottomStart + std::strlen ( "</button>" ) );
    EXPECT_NE ( bottomButton.find ( "type=\"submit\"" ), std::string::npos ) << bottomButton;
    EXPECT_NE ( bottomButton.find ( ">Save<" ), std::string::npos ) << bottomButton;
}

TEST ( DashboardTest, addRowInsertsNewChordRowAtTop )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );

    const auto addRowStart = page.body.find ( "function addRow()" );
    ASSERT_NE ( addRowStart, std::string::npos );
    const auto nextFunction = page.body.find ( "function removeRow", addRowStart );
    ASSERT_NE ( nextFunction, std::string::npos );
    const auto addRowFn = page.body.substr ( addRowStart, nextFunction - addRowStart );
    const bool insertsAtTop = addRowFn.find ( ".prepend(" ) != std::string::npos
                              || ( addRowFn.find ( ".insertBefore(" ) != std::string::npos
                                   && addRowFn.find ( "firstChild" ) != std::string::npos );
    EXPECT_TRUE ( insertsAtTop ) << addRowFn;
    EXPECT_EQ ( addRowFn.find ( "appendChild" ), std::string::npos ) << addRowFn;
}

TEST ( DashboardTest, unknownTopLevelKeysArePreservedAfterKnownKeysInLoadedOrder )
{
    TempTree tree;
    writeFile ( tree.installed(),
                "zeta: 1\n"
                "log_level: info\n"
                "alpha: \"two\"\n"
                "chord_threshold_ms: 100\n"
                "dup: \"=\"\n"
                "plural: \";\"\n"
                "past: \",\"\n"
                "chords:\n"
                "  begin: bg\n" );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );
    const auto form = shippedFormFromPage ( page.body );
    const auto response = dashboard.handlePost ( formEncode ( token, form ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;

    const auto written = readFile ( tree.pi() );
    const auto chordsPos = written.find ( "chords:" );
    const auto zetaPos = written.find ( "zeta:" );
    const auto alphaPos = written.find ( "alpha:" );
    ASSERT_NE ( chordsPos, std::string::npos );
    ASSERT_NE ( zetaPos, std::string::npos );
    ASSERT_NE ( alphaPos, std::string::npos );
    EXPECT_LT ( chordsPos, zetaPos );
    EXPECT_LT ( zetaPos, alphaPos );
    const auto node = YAML::LoadFile ( tree.pi().string() );
    EXPECT_EQ ( node ["zeta"].as<int>(), 1 );
    EXPECT_EQ ( node ["alpha"].as<std::string>(), "two" );
}

TEST ( DashboardTest, atomicSaveUsesMode0660AndLeavesNoTempFiles )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    const auto token = extractToken ( page.body );
    auto form = shippedFormFromPage ( page.body );
    form.threshold = "75";
    const auto response = dashboard.handlePost ( formEncode ( token, form ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;

    struct stat info {};
    ASSERT_EQ ( ::stat ( tree.pi().c_str(), &info ), 0 );
    EXPECT_EQ ( info.st_mode & 0777, 0660 );
    int tempCount = 0;
    for ( const auto& entry : fs::directory_iterator ( tree.piDir() ) ) {
        if ( entry.path().filename().string().find ( ".tmp." ) != std::string::npos ) {
            ++tempCount;
        }
    }
    EXPECT_EQ ( tempCount, 0 );
}

TEST ( DashboardTest, saveFailureNamesMissingDirectoryAndChangesNothing )
{
    TempTree tree;
    const std::string initial = baseConfig();
    writeFile ( tree.installed(), initial );
    const auto missingPi = tree.root() / "missing" / "settings.yml";
    hemiola::dashboard::Dashboard dashboard (
        std::make_shared<hemiola::KeyTable>(),
        pathsFor ( missingPi, tree.installed(), tree.repo() ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );
    const auto form = shippedFormFromPage ( page.body );
    const auto response = dashboard.handlePost ( formEncode ( token, form ) );
    EXPECT_EQ ( response.status, 500 );
    EXPECT_NE ( response.body.find ( ( tree.root() / "missing" ).string() ), std::string::npos );
    EXPECT_FALSE ( fs::exists ( missingPi ) );
    EXPECT_EQ ( readFile ( tree.installed() ), initial );
}

TEST ( DashboardTest, concurrentSavesNeverLeavePartialFile )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    const auto token = extractToken ( page.body );
    auto form = shippedFormFromPage ( page.body );
    form.threshold = "75";
    const auto body = formEncode ( token, form );

    hemiola::dashboard::Response first;
    hemiola::dashboard::Response second;
    std::thread a ( [&] { first = dashboard.handlePost ( body ); } );
    std::thread b ( [&] { second = dashboard.handlePost ( body ); } );
    a.join();
    b.join();

    const std::vector<int> statuses { first.status, second.status };
    EXPECT_EQ ( std::count ( statuses.begin(), statuses.end(), 200 ), 1 );
    EXPECT_EQ ( std::count ( statuses.begin(), statuses.end(), 409 ), 1 );
    const auto node = YAML::LoadFile ( tree.pi().string() );
    EXPECT_EQ ( node ["chord_threshold_ms"].as<int>(), 75 );
    EXPECT_EQ ( node ["chords"]["begin"].as<std::string>(), "bg" );
}

TEST ( DashboardTest, hiddenRowsStayInFormAndAreSaved )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig ( "  hidden: hd\n" ) );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    // Search filtering hides rows only; add, delete, and all row inputs stay in the form.
    EXPECT_NE ( page.body.find ( "type=\"search\"" ), std::string::npos );
    EXPECT_NE ( page.body.find ( "filterRows" ), std::string::npos );
    EXPECT_NE ( page.body.find ( "display" ), std::string::npos );
    EXPECT_NE ( page.body.find ( "addRow" ), std::string::npos );
    EXPECT_NE ( page.body.find ( "removeRow" ), std::string::npos );
    const auto token = extractToken ( page.body );
    const auto form = shippedFormFromPage ( page.body );
    ASSERT_EQ ( form.chords.size(), 4u );

    const auto response = dashboard.handlePost ( formEncode ( token, form ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;
    const auto saved = YAML::LoadFile ( tree.pi().string() );
    for ( const auto& row : form.chords ) {
        EXPECT_EQ ( saved ["chords"][row.word].as<std::string>(), row.chord ) << row.word;
    }
}

TEST ( DashboardTest, specialsMayShareAValue )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto response
        = dashboard.handlePost ( formEncode ( extractToken ( page.body ),
                                              "info",
                                              "100",
                                              "=",
                                              "=",
                                              ",",
                                              { { "begin", "bg" }, { "earth", "e + dup" } } ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;
    const auto saved = YAML::LoadFile ( tree.pi().string() );
    EXPECT_EQ ( saved ["dup"].as<std::string>(), "=" );
    EXPECT_EQ ( saved ["plural"].as<std::string>(), "=" );
}

TEST ( DashboardTest, specialSegmentsAreCaseInsensitive )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    hemiola::dashboard::Dashboard dashboard ( keyTable, pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );
    const auto response = dashboard.handlePost (
        formEncode ( token, "info", "100", "=", ";", ",", { { "earth", "e + DUP" } } ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;
    const auto saved = YAML::LoadFile ( tree.pi().string() );
    EXPECT_EQ ( saved ["chords"]["earth"].as<std::string>(), "e + DUP" );
    hemiola::KeyChords chords ( keyTable );
    ASSERT_TRUE ( chords.buildMap ( saved ) );
    EXPECT_EQ ( chords.getWord ( "e+dup" ), "earth" );
}

TEST ( DashboardTest, saveRacingHandEditAndReaderNeverLeavesPartialFile )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );
    const auto firstPage = dashboard.handleGet();
    ASSERT_EQ ( firstPage.status, 200 );
    auto form = shippedFormFromPage ( firstPage.body );
    ASSERT_EQ (
        dashboard.handlePost ( formEncode ( extractToken ( firstPage.body ), form ) ).status,
        200 );

    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );
    form.threshold = "75";
    const auto saveBody = formEncode ( token, form );

    std::atomic<bool> start { false };
    std::atomic<bool> done { false };
    std::atomic<bool> partial { false };
    std::thread reader ( [&] {
        while ( !start.load() ) {
        }
        while ( !done.load() ) {
            const auto bytes = readFile ( tree.pi() );
            if ( bytes.empty() ) {
                partial.store ( true );
                continue;
            }
            try {
                const auto node = YAML::Load ( bytes );
                if ( !node || !node.IsMap() || !node ["chords"] ) {
                    partial.store ( true );
                }
            } catch ( ... ) {
                partial.store ( true );
            }
        }
    } );

    hemiola::dashboard::Response response;
    std::thread saver ( [&] {
        while ( !start.load() ) {
        }
        response = dashboard.handlePost ( saveBody );
    } );
    std::thread handEdit ( [&] {
        while ( !start.load() ) {
        }
        static std::atomic<int> seq { 0 };
        const auto temp = tree.piDir() / ( ".hand." + std::to_string ( seq.fetch_add ( 1 ) ) );
        writeFile ( temp, baseConfig ( "  hand: hn\n" ) );
        fs::rename ( temp, tree.pi() );
    } );

    start.store ( true );
    saver.join();
    handEdit.join();
    done.store ( true );
    reader.join();

    EXPECT_TRUE ( response.status == 200 || response.status == 409 ) << response.body;
    EXPECT_FALSE ( partial.load() );
    const auto finalNode = YAML::LoadFile ( tree.pi().string() );
    ASSERT_TRUE ( finalNode && finalNode.IsMap() );
    EXPECT_TRUE ( finalNode ["chords"] );
    int tempCount = 0;
    for ( const auto& entry : fs::directory_iterator ( tree.piDir() ) ) {
        if ( entry.path().filename().string().find ( ".tmp." ) != std::string::npos ) {
            ++tempCount;
        }
    }
    EXPECT_EQ ( tempCount, 0 );
}

TEST ( DashboardTest, scalarQuotingRoundTripsTrickyWords )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>(),
                                              pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );
    const std::vector<std::pair<std::string, std::string>> rows { { "null", "bg" },
                                                                  { "[bracket", "bg" },
                                                                  { "'quote", "bn" } };
    const auto response
        = dashboard.handlePost ( formEncode ( token, "info", "100", "=", ";", ",", rows ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;
    const auto saved = YAML::LoadFile ( tree.pi().string() );
    for ( const auto& row : rows ) {
        ASSERT_TRUE ( saved ["chords"][row.first] ) << row.first;
        EXPECT_EQ ( saved ["chords"][row.first].as<std::string>(), row.second );
    }
    const auto reloaded = dashboard.handleGet();
    ASSERT_EQ ( reloaded.status, 200 );
    const auto loadedRows = extractRows ( reloaded.body );
    ASSERT_EQ ( loadedRows.size(), rows.size() );
    for ( std::size_t i = 0; i < rows.size(); ++i ) {
        EXPECT_EQ ( loadedRows [i].first, rows [i].first );
        EXPECT_EQ ( loadedRows [i].second, rows [i].second );
    }
}

TEST ( DashboardTest, scalarValueEndingInColonIsQuoted )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    hemiola::CharMap layout;
    layout [KEY_EQUAL] = "x:";
    auto keyTable = std::make_shared<hemiola::KeyTable> ( layout );
    hemiola::dashboard::Dashboard dashboard ( keyTable, pathsFor ( tree ) );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto response = dashboard.handlePost ( formEncode ( extractToken ( page.body ),
                                                              "info",
                                                              "100",
                                                              "x:",
                                                              ";",
                                                              ",",
                                                              { { "begin", "bg" } } ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;
    const auto saved = YAML::LoadFile ( tree.pi().string() );
    ASSERT_TRUE ( saved ["dup"] );
    EXPECT_EQ ( saved ["dup"].as<std::string>(), "x:" );
    const auto reloaded = dashboard.handleGet();
    ASSERT_EQ ( reloaded.status, 200 );
    EXPECT_EQ ( extractInputValue ( reloaded.body, "dup" ), "x:" );
}

TEST ( DashboardTest, httpServerAcceptsBrowserSizedFormBodySetsNosniffAndRejectsOversized )
{
    TempTree tree;
    writeFile ( tree.installed(), readFile ( shippedConfigPath() ) );
    hemiola::dashboard::DashboardHttpServer server ( std::make_shared<hemiola::KeyTable>(),
                                                     pathsFor ( tree ) );
    const int port = server.bindToAnyPort ( "127.0.0.1" );
    ASSERT_GT ( port, 0 );
    std::thread listener ( [&server] { server.listenAfterBind(); } );
    struct ServerStopper
    {
        hemiola::dashboard::DashboardHttpServer& server;
        std::thread& listener;
        ~ServerStopper()
        {
            server.stop();
            if ( listener.joinable() ) {
                listener.join();
            }
        }
    } stopper { server, listener };
    server.waitUntilReady();

    httplib::Client client ( "127.0.0.1", port );
    client.set_connection_timeout ( 30, 0 );
    client.set_read_timeout ( 30, 0 );
    const auto page = client.Get ( "/" );
    ASSERT_TRUE ( page ) << static_cast<int> ( page.error() );
    ASSERT_EQ ( page->status, 200 );
    EXPECT_EQ ( page->get_header_value ( "X-Content-Type-Options" ), "nosniff" );

    const auto token = extractToken ( page->body );
    ASSERT_FALSE ( token.empty() );
    const auto form = shippedFormFromPage ( page->body );
    const auto body = formEncode ( token, form );
    ASSERT_GT ( body.size(), 8192u );
    const auto saved = client.Post ( "/api/settings", body, "application/x-www-form-urlencoded" );
    ASSERT_TRUE ( saved ) << static_cast<int> ( saved.error() );
    EXPECT_EQ ( saved->status, 200 ) << saved->body;
    EXPECT_EQ ( saved->get_header_value ( "X-Content-Type-Options" ), "nosniff" );
    EXPECT_FALSE ( readFile ( tree.pi() ).empty() );

    const std::string oversized ( hemiola::dashboard::kMaxHttpPayloadBytes + 1, 'a' );
    const auto rejected
        = client.Post ( "/api/settings", oversized, "application/x-www-form-urlencoded" );
    ASSERT_TRUE ( rejected ) << static_cast<int> ( rejected.error() );
    EXPECT_EQ ( rejected->status, 413 );
}

TEST ( DashboardTest, parseFormFieldsAndValidateFormShareChordRules )
{
    hemiola::CharMap layout;
    layout [KEY_A] = "q";
    layout [KEY_Q] = "q";
    auto keyTable = std::make_shared<hemiola::KeyTable> ( layout );

    const auto incomplete = hemiola::dashboard::parseFormFields ( "token=abc&word=begin" );
    EXPECT_FALSE ( incomplete.rowsComplete );

    const auto parsed = hemiola::dashboard::parseFormFields (
        "token=abc&log_level=DEBUG&chord_threshold_ms=75&dup=%3D&plural=%3B&past=%2C"
        "&word=begin&chord=bg&word=begun&chord=bg&word=foo&chord=qq" );
    ASSERT_TRUE ( parsed.rowsComplete );
    EXPECT_EQ ( parsed.token, "abc" );
    ASSERT_EQ ( parsed.form.chords.size(), 3u );

    const auto result = hemiola::dashboard::validateForm ( parsed, keyTable );
    EXPECT_TRUE ( result.errors.empty() );
    EXPECT_EQ ( result.logLevel, "debug" );
    EXPECT_EQ ( result.threshold, std::chrono::milliseconds ( 75 ) );
    for ( std::size_t i = 0; i < hemiola::kSpecialDefinitions.size(); ++i ) {
        EXPECT_EQ ( result.specialKeys [i], hemiola::kSpecialDefinitions [i].defaultKey );
    }
    EXPECT_EQ ( result.effectiveMap.size(), 2u );
    auto warningText = result.warnings;
    const auto hasWarning = [&warningText] ( const std::string& text ) {
        return std::any_of ( warningText.begin(),
                             warningText.end(),
                             [&text] ( const auto& warning ) {
                                 return warning.find ( text ) != std::string::npos;
                             } );
    };
    EXPECT_TRUE ( hasWarning ( "clashes with word \"begin\"" ) );
    EXPECT_TRUE ( hasWarning ( "fewer than two distinct keys" ) );
}

TEST ( DashboardTest, duplicateWordValidationReportsExactErrorForEachDuplicate )
{
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    const auto parsed = hemiola::dashboard::parseFormFields (
        "token=t&log_level=info&chord_threshold_ms=100&dup=%3D&plural=%3B&past=%2C"
        "&word=begin&chord=bg&word=begin&chord=bg&word=begin&chord=bg" );
    ASSERT_TRUE ( parsed.rowsComplete );

    const auto result = hemiola::dashboard::validateForm ( parsed, keyTable );
    const std::vector<std::string> expected {
        "Chord row 2: word \"begin\" duplicates another word",
        "Chord row 3: word \"begin\" duplicates another word",
    };
    EXPECT_EQ ( result.errors, expected );
    EXPECT_TRUE ( result.warnings.empty() );
}

TEST ( DashboardTest, httpServerGetErrorResponseSetsNosniff )
{
    TempTree tree;
    hemiola::dashboard::DashboardHttpServer server ( std::make_shared<hemiola::KeyTable>(),
                                                     pathsFor ( tree ) );
    const int port = server.bindToAnyPort ( "127.0.0.1" );
    ASSERT_GT ( port, 0 );
    std::thread listener ( [&server] { server.listenAfterBind(); } );
    struct ServerStopper
    {
        hemiola::dashboard::DashboardHttpServer& server;
        std::thread& listener;
        ~ServerStopper()
        {
            server.stop();
            if ( listener.joinable() ) {
                listener.join();
            }
        }
    } stopper { server, listener };
    server.waitUntilReady();

    httplib::Client client ( "127.0.0.1", port );
    client.set_connection_timeout ( 5, 0 );
    client.set_read_timeout ( 5, 0 );
    const auto page = client.Get ( "/" );
    ASSERT_TRUE ( page ) << static_cast<int> ( page.error() );
    EXPECT_EQ ( page->status, 500 );
    EXPECT_EQ ( page->get_header_value ( "X-Content-Type-Options" ), "nosniff" );
}
