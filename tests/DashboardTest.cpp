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
#include "KeyMapLoader.h"
#include "KeyTable.h"
#include "Settings.h"

#include <gtest/gtest.h>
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
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    namespace fs = std::filesystem;

    std::string readFile ( const fs::path& path )
    {
        std::ifstream in ( path, std::ios::binary );
        return std::string ( std::istreambuf_iterator<char> ( in ),
                             std::istreambuf_iterator<char>() );
    }

    void writeFile ( const fs::path& path, const std::string& contents )
    {
        fs::create_directories ( path.parent_path() );
        std::ofstream out ( path, std::ios::binary );
        out << contents;
    }

    class TempTree
    {
    public:
        TempTree()
            : m_Root { fs::temp_directory_path()
                       / ( "hemiola-dashboard-test-"
                           + std::to_string (
                               std::chrono::steady_clock::now().time_since_epoch().count() ) ) }
        {
            fs::create_directories ( m_Root / "pi" );
        }

        ~TempTree()
        {
            std::error_code ec;
            fs::permissions ( m_Root / "pi",
                              fs::perms::owner_all | fs::perms::group_all | fs::perms::others_all,
                              fs::perm_options::replace,
                              ec );
            fs::remove_all ( m_Root, ec );
        }

        TempTree ( const TempTree& ) = delete;
        TempTree& operator= ( const TempTree& ) = delete;

        fs::path root() const { return m_Root; }
        fs::path piDir() const { return m_Root / "pi"; }
        fs::path pi() const { return m_Root / "pi" / "settings.yml"; }
        fs::path installed() const { return m_Root / "installed.yml"; }
        fs::path repo() const { return m_Root / "repo" / "settings.yml"; }

    private:
        fs::path m_Root;
    };

    class ScopedPaths
    {
    public:
        ScopedPaths ( const fs::path& pi, const fs::path& installed, const fs::path& repo )
        {
            hemiola::settings::setPathForTest ( "" );
            m_Previous = hemiola::settings::setResolutionPathsForTest (
                { pi.string(), installed.string(), repo.string() } );
            hemiola::settings::resetCache();
        }

        ~ScopedPaths()
        {
            hemiola::settings::setPathForTest ( "" );
            hemiola::settings::setResolutionPathsForTest ( m_Previous );
            hemiola::settings::resetCache();
        }

        ScopedPaths ( const ScopedPaths& ) = delete;
        ScopedPaths& operator= ( const ScopedPaths& ) = delete;

    private:
        hemiola::settings::ResolutionPaths m_Previous;
    };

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

    std::string extractToken ( const std::string& html )
    {
        const std::regex re ( "name=\"token\" value=\"([0-9a-f]+)\"" );
        std::smatch match;
        if ( std::regex_search ( html, match, re ) ) {
            return match [1].str();
        }
        return "";
    }

    std::string extractInputValue ( const std::string& html, const std::string& name )
    {
        const std::regex re ( "name=\"" + name + "\" value=\"([^\"]*)\"" );
        std::smatch match;
        if ( std::regex_search ( html, match, re ) ) {
            return htmlUnescape ( match [1].str() );
        }
        return "";
    }

    std::vector<std::string> extractInputValues ( const std::string& html, const std::string& name )
    {
        std::vector<std::string> values;
        const std::regex re ( "name=\"" + name + "\" value=\"([^\"]*)\"" );
        for ( std::sregex_iterator it ( html.begin(), html.end(), re ), end; it != end; ++it ) {
            values.push_back ( htmlUnescape ( ( *it ) [1].str() ) );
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );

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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );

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

TEST ( DashboardTest, firstSaveCreatesPiFileAndLeavesInstalledAndRepoUnchanged )
{
    TempTree tree;
    const std::string initial = baseConfig();
    writeFile ( tree.installed(), initial );
    const std::string repoContents = "chord_threshold_ms: 125\n";
    writeFile ( tree.repo(), repoContents );
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );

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
          ",",
          { { "begin", "b#" } },
          "unknown character",
          TEST_FIXTURE_DIR "/dumpkeys_fr_azerty.txt" },
    };

    for ( const auto& errorCase : cases ) {
        SCOPED_TRACE ( errorCase.name );
        TempTree tree;
        const std::string initial = baseConfig();
        writeFile ( tree.installed(), initial );
        ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
        auto keyTable = std::make_shared<hemiola::KeyTable>();
        if ( !errorCase.fixture.empty() ) {
            keyTable = std::make_shared<hemiola::KeyTable> (
                hemiola::parseDumpkeys ( readFile ( errorCase.fixture ) ) );
        }
        hemiola::dashboard::Dashboard dashboard ( keyTable );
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::CharMap layout;
    layout [KEY_A] = "q";
    layout [KEY_Q] = "q";
    auto keyTable = std::make_shared<hemiola::KeyTable> ( layout );
    hemiola::dashboard::Dashboard dashboard ( keyTable );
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    hemiola::dashboard::Dashboard dashboard ( keyTable );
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
        ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
        hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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
        ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
        hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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
        ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
        hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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

TEST ( DashboardTest, shippedRoundTripPreservesCommentsOrderMapAndWarnsClashes )
{
    TempTree tree;
    ScopedPaths paths { tree.pi(), shippedConfigPath(), tree.repo() };
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    hemiola::dashboard::Dashboard dashboard ( keyTable );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );
    const auto form = shippedFormFromPage ( page.body );
    ASSERT_EQ ( form.chords.size(), 302u );
    EXPECT_EQ ( form.threshold, "100" );
    EXPECT_NE ( page.body.find ( "type=\"search\"" ), std::string::npos );

    const auto response = dashboard.handlePost ( formEncode ( token, form ) );
    ASSERT_EQ ( response.status, 200 ) << response.body;
    EXPECT_NE ( response.body.find ( "feet" ), std::string::npos );
    EXPECT_NE ( response.body.find ( "few" ), std::string::npos );
    EXPECT_NE ( response.body.find ( "the" ), std::string::npos );
    EXPECT_NE ( response.body.find ( "there" ), std::string::npos );
    EXPECT_NE ( response.body.find ( "clash" ), std::string::npos );
    EXPECT_EQ ( response.body.find ( "sudo systemctl restart hemiola.service" ),
                std::string::npos );

    const auto written = readFile ( tree.pi() );
    const auto shipped = readFile ( shippedConfigPath() );
    // Comment blocks above log_level, chord_threshold_ms, and chords.
    const std::vector<std::string> blocks {
        "# Log level: trace, debug, info, warn, error, critical, or off (case-insensitive).\n"
        "# Defaults to info when missing, unreadable, or invalid.\n",
        "# Chord threshold in milliseconds: positive integer.\n"
        "# Defaults to 100 when missing, unreadable, or invalid.\n",
        "# Each chord must resolve to at least two distinct keys.\n"
        "# Entries below that minimum are skipped with a warning at startup.\n",
    };
    for ( const auto& block : blocks ) {
        EXPECT_NE ( shipped.find ( block ), std::string::npos );
        EXPECT_NE ( written.find ( block ), std::string::npos );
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
    hemiola::settings::resetCache();
    auto before = std::make_shared<hemiola::KeyChords> ( keyTable );
    ASSERT_TRUE ( before->buildMap ( originalNode ) );
    auto after = std::make_shared<hemiola::KeyChords> ( keyTable );
    ASSERT_TRUE ( after->buildMap ( writtenNode ) );
    for ( const auto& row : form.chords ) {
        EXPECT_EQ ( before->getWord ( row.chord ), after->getWord ( row.chord ) ) << row.chord;
    }
}

TEST ( DashboardTest, logLevelChangeWarnsWithRestartCommandAndSavesLowercase )
{
    TempTree tree;
    writeFile ( tree.installed(), baseConfig() );
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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
    ScopedPaths paths { missingPi, tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    hemiola::dashboard::Dashboard dashboard ( keyTable );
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
    const auto page = dashboard.handleGet();
    ASSERT_EQ ( page.status, 200 );
    const auto token = extractToken ( page.body );
    const std::vector<std::pair<std::string, std::string>> rows { { "trailing:", "bg" },
                                                                  { "hash # comment", "bg" },
                                                                  { "quote\"word", "bn" } };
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
    ScopedPaths paths { tree.pi(), tree.installed(), tree.repo() };
    hemiola::dashboard::Dashboard dashboard ( std::make_shared<hemiola::KeyTable>() );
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
