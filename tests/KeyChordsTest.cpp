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
#include "KeyTable.h"
#include "Logger.h"
#include "Settings.h"
#include "TempConfig.h"
#include "TestFixtures.h"

#include <gtest/gtest.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/null_sink.h>
#include <spdlog/spdlog.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace
{
    struct LogEntry
    {
        spdlog::level::level_enum level;
        std::string message;
    };

    class RecordingSink : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        const std::vector<LogEntry>& entries() const { return m_Entries; }

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override
        {
            m_Entries.push_back (
                { msg.level, std::string ( msg.payload.data(), msg.payload.size() ) } );
        }

        void flush_() override {}

    private:
        std::vector<LogEntry> m_Entries;
    };

    std::vector<LogEntry> buildMapWithLogging ( const std::shared_ptr<hemiola::KeyChords>& chords )
    {
        std::vector<LogEntry> entries;
        {
            auto sink = std::make_shared<RecordingSink>();
            hemiola::Logger logger ( sink );
            chords->buildMap();
            spdlog::default_logger()->flush();
            spdlog::shutdown();
            entries = sink->entries();
        }
        // Keep later logging in this test binary safe after shutdown.
        spdlog::set_default_logger (
            std::make_shared<spdlog::logger> ( "",
                                               std::make_shared<spdlog::sinks::null_sink_mt>() ) );
        return entries;
    }

    bool hasWarn ( const std::vector<LogEntry>& entries )
    {
        for ( const auto& entry : entries ) {
            if ( entry.level == spdlog::level::warn ) {
                return true;
            }
        }
        return false;
    }

    std::vector<std::string> warningsContaining ( const std::vector<LogEntry>& entries,
                                                  const std::string& text )
    {
        std::vector<std::string> matches;
        for ( const auto& entry : entries ) {
            if ( entry.level == spdlog::level::warn
                 && entry.message.find ( text ) != std::string::npos ) {
                matches.push_back ( entry.message );
            }
        }
        return matches;
    }

    using hemiola::test::ScopedCurrentPath;
    using hemiola::test::ScopedSettingsPath;
    using hemiola::test::TempDir;
}

class KeyChordsTest : public ::testing::Test
{
protected:
    void SetUp() override { rebuild(); }

    void configure ( const std::string& yaml = "",
                     const std::shared_ptr<hemiola::KeyTable>& keyTable = nullptr )
    {
        m_Config.reset();
        if ( !yaml.empty() ) {
            m_Config = std::make_unique<TempConfig> ( yaml );
        }
        m_KeyTable = keyTable ? keyTable : std::make_shared<hemiola::KeyTable>();
        m_KeyChords = std::make_shared<hemiola::KeyChords> ( m_KeyTable );
    }

    void rebuild ( const std::string& yaml = "",
                   const std::shared_ptr<hemiola::KeyTable>& keyTable = nullptr )
    {
        configure ( yaml, keyTable );
        m_KeyChords->buildMap();
    }

    void expectDefaultState ( hemiola::KeyChords& chords )
    {
        EXPECT_EQ ( chords.specialName ( KEY_EQUAL ), "dup" );
        EXPECT_EQ ( chords.specialName ( KEY_SEMICOLON ), "plural" );
        EXPECT_EQ ( chords.specialName ( KEY_COMMA ), "past" );
        EXPECT_EQ ( chords.getWord ( "bg" ), "bg" );
    }

    std::unique_ptr<TempConfig> m_Config;
    std::shared_ptr<hemiola::KeyTable> m_KeyTable;
    std::shared_ptr<hemiola::KeyChords> m_KeyChords;
};

TEST_F ( KeyChordsTest, pastEntryNameResolvesToComma )
{
    EXPECT_EQ ( m_KeyChords->getWord ( "bg," ), "began" );
    EXPECT_EQ ( m_KeyChords->getWord ( "bg" ), "begin" );
    EXPECT_EQ ( m_KeyChords->getWord ( "bg+past" ), "began" );
}

TEST_F ( KeyChordsTest, pluralEntryNameIsCaseInsensitive )
{
    EXPECT_EQ ( m_KeyChords->getWord ( "do;" ), "does" );
    EXPECT_EQ ( m_KeyChords->getWord ( "do+plural" ), "does" );
    EXPECT_EQ ( m_KeyChords->getWord ( "do+PLURAL" ), "does" );
}

TEST_F ( KeyChordsTest, multipleSeparatorsKeepFinalSegment )
{
    EXPECT_EQ ( m_KeyChords->getWord ( "bg+past+dup" ), "bg+past+dup" );
}

TEST_F ( KeyChordsTest, unknownSegmentIsSkipped )
{
    EXPECT_EQ ( m_KeyChords->getWord ( "bg+foo" ), "begin" );
}

TEST_F ( KeyChordsTest, specialNameMapsConfiguredKeys )
{
    EXPECT_EQ ( m_KeyChords->specialName ( KEY_COMMA ), "past" );
    EXPECT_EQ ( m_KeyChords->specialName ( KEY_EQUAL ), "dup" );
    EXPECT_EQ ( m_KeyChords->specialName ( KEY_SEMICOLON ), "plural" );
    EXPECT_TRUE ( m_KeyChords->specialName ( KEY_A ).empty() );
}

TEST_F ( KeyChordsTest, defaultSpecialsUseKeyCodes )
{
    rebuild ( "chords:\n  ab: \"ab+past\"\n" );
    // Second build over the cached node must still use default specials
    m_KeyChords->buildMap();

    EXPECT_EQ ( m_KeyChords->specialName ( KEY_EQUAL ), "dup" );
    EXPECT_EQ ( m_KeyChords->specialName ( KEY_SEMICOLON ), "plural" );
    EXPECT_EQ ( m_KeyChords->specialName ( KEY_COMMA ), "past" );
    EXPECT_TRUE ( m_KeyChords->specialName ( KEY_A ).empty() );
    EXPECT_EQ ( m_KeyChords->getWord ( "ab," ), "ab" );
    EXPECT_EQ ( m_KeyChords->getWord ( "ab+past" ), "ab" );
}

TEST_F ( KeyChordsTest, sharedKeyKeepsConfiguredNamesDistinct )
{
    rebuild (
        "dup: \",\"\npast: \",\"\nchords:\n  begin: bg\n  began: \"bg+past\"\n  begdup: "
        "\"bg+dup\"\n" );

    EXPECT_EQ ( m_KeyChords->getWord ( "bg+past" ), "began" );
    EXPECT_EQ ( m_KeyChords->getWord ( "bg+dup" ), "begdup" );
}

TEST_F ( KeyChordsTest, rebuildReplacesTemporaryConfig )
{
    rebuild ( "past: \",\"\nchords:\n  begin: bg\n  began: \"bg+past\"\n" );
    rebuild ( "past: \",\"\nchords:\n  begin: bg\n  begun: \"bg+past\"\n" );

    EXPECT_EQ ( m_KeyChords->getWord ( "bg+past" ), "begun" );
}

TEST_F ( KeyChordsTest, unmappedMarkerFailsBuildAndKeepsLastGoodMap )
{
    hemiola::CharMap layout;
    layout [KEY_COMMA] = ";";
    auto keyTable = std::make_shared<hemiola::KeyTable> ( layout );
    ASSERT_EQ ( keyTable->getKeyCode ( "," ), KEY_RESERVED );
    auto chords = std::make_shared<hemiola::KeyChords> ( keyTable );
    ASSERT_TRUE ( chords->buildMap (
        YAML::Load ( "past: \";\"\nplural: \"=\"\nchords:\n  begin: bg\n" ) ) );

    EXPECT_FALSE (
        chords->buildMap ( YAML::Load ( "past: \",\"\nchords:\n  begin: other\n" ) ) );
    EXPECT_EQ ( chords->getWord ( "bg" ), "begin" );
    EXPECT_EQ ( chords->specialName ( KEY_SEMICOLON ), "past" );
}

TEST_F ( KeyChordsTest, buildMapFromNodeRejectsUnknownCharactersAndSpecials )
{
    rebuild ( "chords:\n  begin: bg\n" );
    auto chords = m_KeyChords;

    EXPECT_FALSE ( chords->buildMap ( YAML::Load ( "chords:\n  begin: b#\n" ) ) );
    EXPECT_EQ ( chords->getWord ( "bg" ), "begin" );

    EXPECT_FALSE ( chords->buildMap ( YAML::Load ( "chords:\n  begin: \"bg + foo\"\n" ) ) );
    EXPECT_EQ ( chords->getWord ( "bg" ), "begin" );
}

TEST_F ( KeyChordsTest, buildMapFromNodeRejectsNonMapAndNestedChords )
{
    rebuild ( "chords:\n  begin: bg\n" );
    auto chords = m_KeyChords;

    EXPECT_FALSE ( chords->buildMap ( YAML::Load ( "chords: [begin]\n" ) ) );
    EXPECT_EQ ( chords->getWord ( "bg" ), "begin" );

    EXPECT_FALSE ( chords->buildMap ( YAML::Load ( "chords:\n  begin: [bg]\n" ) ) );
    EXPECT_EQ ( chords->getWord ( "bg" ), "begin" );
}

TEST_F ( KeyChordsTest, chordMatchingChecksEveryKeyCodeForDuplicateSymbol )
{
    hemiola::CharMap layout;
    layout [KEY_A] = "q";
    layout [KEY_Q] = "q";
    auto keyTable = std::make_shared<hemiola::KeyTable> ( layout );

    rebuild ( "chords:\n  begin: qb\n", keyTable );

    EXPECT_EQ ( m_KeyChords->getWord ( "qb" ), "begin" );
}

TEST_F ( KeyChordsTest, malformedYamlUsesDefaultsAndWarns )
{
    configure ( "chord_threshold_ms: [unclosed\n" );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    expectDefaultState ( *m_KeyChords );
    EXPECT_TRUE ( hasWarn ( entries ) );
}

TEST_F ( KeyChordsTest, missingSettingsFileUsesDefaultsAndWarns )
{
    TempDir emptyDir;
    ScopedCurrentPath currentPath { emptyDir.root() };
    ScopedSettingsPath settingsPath { "config/settings.yml" };

    configure();
    hemiola::settings::resetCache();
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    expectDefaultState ( *m_KeyChords );
    EXPECT_TRUE ( hasWarn ( entries ) );
}

TEST_F ( KeyChordsTest, nonScalarSpecialUsesDefaultsAndWarns )
{
    configure ( "dup: [=]\nchords:\n  begin: bg\n" );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    expectDefaultState ( *m_KeyChords );
    EXPECT_TRUE ( hasWarn ( entries ) );
}

TEST_F ( KeyChordsTest, nonMapChordsWarnsAndUsesDefaults )
{
    configure ( "chords: [begin]\n" );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    expectDefaultState ( *m_KeyChords );
    EXPECT_TRUE ( hasWarn ( entries ) );
}

TEST_F ( KeyChordsTest, nonScalarChordValueWarnsAndUsesDefaults )
{
    configure ( "chords:\n  begin: [bg]\n" );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    expectDefaultState ( *m_KeyChords );
    EXPECT_TRUE ( hasWarn ( entries ) );
}

TEST_F ( KeyChordsTest, rebuildAfterFailureUsesDefaults )
{
    TempConfig custom { "dup: \"q\"\npast: \"x\"\nchords:\n  begin: bg\n" };
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    auto chords = std::make_shared<hemiola::KeyChords> ( keyTable );
    chords->buildMap();
    EXPECT_EQ ( chords->specialName ( KEY_Q ), "dup" );
    EXPECT_EQ ( chords->specialName ( KEY_X ), "past" );
    EXPECT_EQ ( chords->getWord ( "bg" ), "begin" );

    TempConfig malformed { "chord_threshold_ms: [unclosed\n" };
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( chords ) );
    expectDefaultState ( *chords );
    EXPECT_TRUE ( hasWarn ( entries ) );
}

TEST_F ( KeyChordsTest, buildMapFromNodeBuildsExplicitConfig )
{
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    auto chords = std::make_shared<hemiola::KeyChords> ( keyTable );
    const auto node = YAML::Load ( "past: \",\"\nchords:\n  begin: bg\n  began: bg+past\n" );

    EXPECT_TRUE ( chords->buildMap ( node ) );
    EXPECT_EQ ( chords->getWord ( "bg" ), "begin" );
    EXPECT_EQ ( chords->getWord ( "bg+past" ), "began" );
}

TEST_F ( KeyChordsTest, buildMapFromNodeFailureKeepsLastGoodMap )
{
    rebuild ( "past: \",\"\nchords:\n  begin: bg\n" );
    auto chords = m_KeyChords;
    const auto bad = YAML::Load ( "dup: [=]\nchords:\n  begin: other\n" );

    EXPECT_FALSE ( chords->buildMap ( bad ) );
    EXPECT_EQ ( chords->getWord ( "bg" ), "begin" );
    EXPECT_EQ ( chords->specialName ( KEY_COMMA ), "past" );
}

TEST_F ( KeyChordsTest, parseChordCandidatesReportsUnknownCharacterAndSpecial )
{
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    const std::array<std::string, 3> markers { "=", ";", "," };
    const auto keys = hemiola::resolveSpecialKeys ( keyTable, markers );

    const auto unknownChar = hemiola::parseChordCandidates ( "b#", keyTable, keys, markers );
    ASSERT_EQ ( unknownChar.unknownCharacters.size(), 1u );
    EXPECT_EQ ( unknownChar.unknownCharacters.front(), "#" );
    EXPECT_TRUE ( unknownChar.unknownSpecials.empty() );

    const auto unknownSpecial = hemiola::parseChordCandidates ( "bg+foo", keyTable, keys, markers );
    ASSERT_EQ ( unknownSpecial.unknownSpecials.size(), 1u );
    EXPECT_EQ ( unknownSpecial.unknownSpecials.front(), "foo" );
    EXPECT_TRUE ( unknownSpecial.unknownCharacters.empty() );

    const auto valid = hemiola::parseChordCandidates ( "e + dup", keyTable, keys, markers );
    EXPECT_TRUE ( valid.unknownCharacters.empty() );
    EXPECT_TRUE ( valid.unknownSpecials.empty() );
    ASSERT_EQ ( valid.candidates.size(), 1u );
    EXPECT_EQ ( valid.candidates.front().size(), 2u );
}

TEST_F ( KeyChordsTest, settingsLoadCachesSuccessUntilReset )
{
    TempConfig config { "chord_threshold_ms: 75\nchords:\n  begin: bg\n" };
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 75 );

    {
        std::ofstream out { "config/settings.yml" };
        out << "chord_threshold_ms: 125\nchords:\n  begin: bgn\n";
    }
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 75 );
    {
        hemiola::KeyChords chords { std::make_shared<hemiola::KeyTable>() };
        chords.buildMap();
        EXPECT_EQ ( chords.getWord ( "bg" ), "begin" );
    }

    hemiola::settings::resetCache();
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 125 );
    {
        hemiola::KeyChords chords { std::make_shared<hemiola::KeyTable>() };
        chords.buildMap();
        EXPECT_EQ ( chords.getWord ( "bg" ), "bg" );
    }

    hemiola::settings::resetCache();
    {
        std::ofstream out { "config/settings.yml" };
        out << "chord_threshold_ms: [unclosed\n";
    }
    EXPECT_THROW ( hemiola::settings::load(), YAML::Exception );

    {
        std::ofstream out { "config/settings.yml" };
        out << "chord_threshold_ms: 150\n";
    }
    EXPECT_EQ ( hemiola::settings::load() ["chord_threshold_ms"].as<int>(), 150 );
}

TEST_F ( KeyChordsTest, settingsLoadReturnsIndependentCopy )
{
    TempConfig config { "chord_threshold_ms: 75\nchords:\n  begin: bg\n" };
    auto loaded = hemiola::settings::load();
    loaded ["chord_threshold_ms"] = 999;
    loaded ["chords"]["begin"] = "mutated";
    loaded ["missing_key"] = "inserted";

    const auto reloaded = hemiola::settings::load();
    EXPECT_EQ ( reloaded ["chord_threshold_ms"].as<int>(), 75 );
    EXPECT_EQ ( reloaded ["chords"]["begin"].as<std::string>(), "bg" );
    EXPECT_FALSE ( reloaded ["missing_key"] );
}

TEST_F ( KeyChordsTest, loadsSettingsFromRelativeFallback )
{
    struct RestoreCwd
    {
        std::filesystem::path original { std::filesystem::current_path() };
        ~RestoreCwd() { std::filesystem::current_path ( original ); }
    } restore;

    std::filesystem::current_path ( HEMIOLA_SOURCE_DIR );
    ScopedSettingsPath settingsPath { "config/settings.yml" };

    auto keyTable = std::make_shared<hemiola::KeyTable>();
    auto chords = std::make_shared<hemiola::KeyChords> ( keyTable );
    hemiola::settings::resetCache();
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( chords ) );

    EXPECT_TRUE ( warningsContaining ( entries, "fewer than two distinct keys" ).empty() );
    EXPECT_EQ ( chords->getWord ( "hem" ), "hemiola" );
}

TEST_F ( KeyChordsTest, singleKeyChordIsDroppedWithWarning )
{
    configure ( "chords:\n  foo: a\n  begin: bg\n" );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    const auto warnings = warningsContaining ( entries, "foo" );
    ASSERT_EQ ( warnings.size(), 1u );
    EXPECT_NE ( warnings.front().find ( "\"a\"" ), std::string::npos );
    EXPECT_EQ ( m_KeyChords->getWord ( "a" ), "a" );
    EXPECT_EQ ( m_KeyChords->getWord ( "bg" ), "begin" );
}

TEST_F ( KeyChordsTest, repeatedCharacterChordIsDroppedWithWarning )
{
    configure ( "chords:\n  foo: aa\n" );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    const auto warnings = warningsContaining ( entries, "foo" );
    ASSERT_EQ ( warnings.size(), 1u );
    EXPECT_NE ( warnings.front().find ( "\"aa\"" ), std::string::npos );
    EXPECT_EQ ( m_KeyChords->getWord ( "aa" ), "aa" );
}

TEST_F ( KeyChordsTest, emptyAndWhitespaceChordsAreDroppedWithWarnings )
{
    configure ( "chords:\n  empty: \"\"\n  blank: \"   \"\n  begin: bg\n" );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    const auto emptyWarnings = warningsContaining ( entries, "empty" );
    ASSERT_EQ ( emptyWarnings.size(), 1u );
    EXPECT_NE ( emptyWarnings.front().find ( "\"\"" ), std::string::npos );
    const auto blankWarnings = warningsContaining ( entries, "blank" );
    ASSERT_EQ ( blankWarnings.size(), 1u );
    EXPECT_NE ( blankWarnings.front().find ( "\"   \"" ), std::string::npos );
    EXPECT_EQ ( m_KeyChords->getWord ( "bg" ), "begin" );
}

TEST_F ( KeyChordsTest, singleKeySpecialChordsAreDroppedWithWarnings )
{
    configure ( "chords:\n  a: \"+past\"\n  marker: \",\"\n  begin: bg\n" );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    const auto pastWarnings = warningsContaining ( entries, "+past" );
    ASSERT_EQ ( pastWarnings.size(), 1u );
    EXPECT_NE ( pastWarnings.front().find ( "\"a\"" ), std::string::npos );
    const auto markerWarnings = warningsContaining ( entries, "\",\"" );
    ASSERT_EQ ( markerWarnings.size(), 1u );
    EXPECT_NE ( markerWarnings.front().find ( "\"marker\"" ), std::string::npos );
    EXPECT_EQ ( m_KeyChords->getWord ( "+past" ), "+past" );
    EXPECT_EQ ( m_KeyChords->getWord ( "," ), "," );
    EXPECT_EQ ( m_KeyChords->getWord ( "bg" ), "begin" );
}

TEST_F ( KeyChordsTest, singleLetterWithSpecialKeepsEntry )
{
    configure ( "chords:\n  earth: e + dup\n" );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    EXPECT_FALSE ( hasWarn ( entries ) );
    EXPECT_EQ ( m_KeyChords->getWord ( "e+dup" ), "earth" );
}

TEST_F ( KeyChordsTest, singleCharacterWordKeepsValidChord )
{
    configure ( "chords:\n  a: bg\n" );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    EXPECT_FALSE ( hasWarn ( entries ) );
    EXPECT_EQ ( m_KeyChords->getWord ( "bg" ), "a" );
}

TEST_F ( KeyChordsTest, mixedCandidateChordDropsOnlySingleKeyCandidates )
{
    hemiola::CharMap layout;
    layout [KEY_A] = "q";
    layout [KEY_Q] = "q";
    auto keyTable = std::make_shared<hemiola::KeyTable> ( layout );

    configure ( "chords:\n  foo: qq\n  begin: bg\n", keyTable );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    const auto warnings = warningsContaining ( entries, "foo" );
    ASSERT_EQ ( warnings.size(), 1u );
    EXPECT_NE ( warnings.front().find ( "\"qq\"" ), std::string::npos );
    EXPECT_NE ( warnings.front().find ( "only" ), std::string::npos );
    EXPECT_EQ ( warnings.front().find ( "will be skipped" ), std::string::npos );
    EXPECT_EQ ( m_KeyChords->getWord ( "qq" ), "foo" );
    EXPECT_EQ ( m_KeyChords->getWord ( "q" ), "q" );
    EXPECT_EQ ( m_KeyChords->getWord ( "a" ), "a" );
    EXPECT_EQ ( m_KeyChords->getWord ( "bg" ), "begin" );
}

TEST_F ( KeyChordsTest, multipleDroppedCandidatesLogOneWarning )
{
    hemiola::CharMap layout;
    layout [KEY_A] = "q";
    layout [KEY_Q] = "q";
    auto keyTable = std::make_shared<hemiola::KeyTable> ( layout );

    configure ( "chords:\n  foo: q\n", keyTable );
    std::vector<LogEntry> entries;
    EXPECT_NO_THROW ( entries = buildMapWithLogging ( m_KeyChords ) );

    const auto warnings = warningsContaining ( entries, "foo" );
    ASSERT_EQ ( warnings.size(), 1u );
    EXPECT_NE ( warnings.front().find ( "\"q\"" ), std::string::npos );
    EXPECT_EQ ( m_KeyChords->getWord ( "q" ), "q" );
}
