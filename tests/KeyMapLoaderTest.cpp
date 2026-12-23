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
#include "Exceptions.h"
#include "KeyMapLoader.h"
#include "KeyTable.h"
#include "Logger.h"
#include "Utils.h"

#include <gtest/gtest.h>
#include <linux/input-event-codes.h>
#include <spdlog/sinks/ringbuffer_sink.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    std::string readFixture ( const std::string& name )
    {
        const std::string path = std::string ( TEST_FIXTURE_DIR ) + "/" + name;
        std::ifstream file ( path );
        if ( !file ) {
            throw std::runtime_error ( "failed to open fixture: " + path );
        }
        return std::string ( std::istreambuf_iterator<char> ( file ),
                             std::istreambuf_iterator<char>() );
    }

    class KeyMapLoaderTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            m_Sink = std::make_shared<spdlog::sinks::ringbuffer_sink_mt> ( 128 );
            m_Logger = std::make_shared<spdlog::logger> ( "keymap_loader_test", m_Sink );
            m_Logger->set_level ( spdlog::level::trace );
            m_Previous = spdlog::default_logger();
            spdlog::set_default_logger ( m_Logger );
        }

        void TearDown() override { spdlog::set_default_logger ( m_Previous ); }

        bool hasLog ( spdlog::level::level_enum level, const std::vector<std::string>& fragments )
        {
            for ( const auto& entry : m_Sink->last_raw() ) {
                if ( entry.level != level ) {
                    continue;
                }
                const std::string payload ( entry.payload.data(), entry.payload.size() );
                const bool allFound
                    = std::all_of ( fragments.begin(),
                                    fragments.end(),
                                    [&payload] ( const std::string& text ) {
                                        return payload.find ( text ) != std::string::npos;
                                    } );
                if ( allFound ) {
                    return true;
                }
            }
            return false;
        }

        bool hasFallbackLog ( const std::vector<std::string>& fragments )
        {
            return hasLog ( spdlog::level::warn, fragments )
                   || hasLog ( spdlog::level::err, fragments );
        }

        std::shared_ptr<spdlog::sinks::ringbuffer_sink_mt> m_Sink;
        std::shared_ptr<spdlog::logger> m_Logger;
        std::shared_ptr<spdlog::logger> m_Previous;
    };
}  // namespace

TEST_F ( KeyMapLoaderTest, parsesBaseLevelPrintableEntries )
{
    const auto parsed = hemiola::parseDumpkeys ( readFixture ( "dumpkeys_us.txt" ) );

    EXPECT_EQ ( parsed.at ( KEY_A ), "a" );
    EXPECT_EQ ( parsed.at ( KEY_1 ), "1" );
    EXPECT_EQ ( parsed.at ( KEY_SLASH ), "/" );
    EXPECT_EQ ( parsed.at ( KEY_SPACE ), " " );
    EXPECT_EQ ( parsed.at ( KEY_KP1 ), "|" );
    EXPECT_EQ ( parsed.count ( KEY_ESC ), 0u );
    EXPECT_EQ ( parsed.count ( KEY_F1 ), 0u );
}

TEST_F ( KeyMapLoaderTest, ignoresPrefixedMalformedAndNonPrintableLines )
{
    const auto azerty = hemiola::parseDumpkeys ( readFixture ( "dumpkeys_fr_azerty.txt" ) );

    EXPECT_EQ ( azerty.at ( KEY_Q ), "a" );
    EXPECT_EQ ( azerty.at ( KEY_A ), "q" );
    EXPECT_EQ ( azerty.at ( KEY_1 ), "&" );
    EXPECT_EQ ( azerty.at ( KEY_GRAVE ), "\xC2\xB2" );
    EXPECT_EQ ( azerty.at ( KEY_KP1 ), "{" );

    const auto garbage = hemiola::parseDumpkeys ( readFixture ( "dumpkeys_garbage.txt" ) );
    EXPECT_TRUE ( garbage.empty() );

    const auto mixed = hemiola::parseDumpkeys (
        "keycode 30 = 0x0061 0x0041\n"
        "shift keycode 30 = 0x0041\n"
        "keycodex 31 = 0x0073\n"
        "keycode 31 = 0x0073zz\n"
        "keycode 32 = 0x007f\n"
        "keycode 33 = 0x00e9\n" );
    EXPECT_EQ ( mixed.size(), 2u );
    EXPECT_EQ ( mixed.at ( KEY_A ), "a" );
    EXPECT_EQ ( mixed.at ( KEY_F ), "\xC3\xA9" );
}

TEST_F ( KeyMapLoaderTest, preservesNonAsciiBaseSymbols )
{
    const auto parsed = hemiola::parseDumpkeys (
        "keycode 41 = 0x00b2\n"
        "keycode 30 = 0x00e9\n"
        "keycode 31 = 0x010000e9\n"
        "keycode 32 = 0x0080\n"
        "keycode 33 = 0x0100\n" );

    EXPECT_EQ ( parsed.size(), 3u );
    EXPECT_EQ ( parsed.at ( KEY_GRAVE ), "\xC2\xB2" );
    EXPECT_EQ ( parsed.at ( KEY_A ), "\xC3\xA9" );
    EXPECT_EQ ( parsed.at ( KEY_S ), "\xC3\xA9" );
}

TEST_F ( KeyMapLoaderTest, ignoresUnicodeControlCodepoints )
{
    const auto parsed = hemiola::parseDumpkeys (
        "keycode 30 = 0x0100000a\n"
        "keycode 31 = 0x0100001b\n"
        "keycode 32 = 0x01000000\n"
        "keycode 33 = 0x010000e9\n" );

    EXPECT_EQ ( parsed.size(), 1u );
    EXPECT_EQ ( parsed.count ( KEY_A ), 0u );
    EXPECT_EQ ( parsed.count ( KEY_S ), 0u );
    EXPECT_EQ ( parsed.count ( KEY_D ), 0u );
    EXPECT_EQ ( parsed.at ( KEY_F ), "\xC3\xA9" );
}

TEST_F ( KeyMapLoaderTest, ignoresOverflowingKeycodeInEitherOrder )
{
    const std::string overflow = "keycode 4294967326 = 0x007a\n";

    const auto genuineFirst = hemiola::parseDumpkeys ( "keycode 30 = 0x0061\n" + overflow );
    EXPECT_EQ ( genuineFirst.size(), 1u );
    EXPECT_EQ ( genuineFirst.at ( KEY_A ), "a" );

    const auto overflowFirst = hemiola::parseDumpkeys ( overflow + "keycode 30 = 0x0061\n" );
    EXPECT_EQ ( overflowFirst.size(), 1u );
    EXPECT_EQ ( overflowFirst.at ( KEY_A ), "a" );
}

TEST_F ( KeyMapLoaderTest, acceptsPlusPrefixAndClearsMarker )
{
    const auto parsed = hemiola::parseDumpkeys (
        "keycode 30 = +0x0061\n"
        "keycode 31 = 0x0b73\n"
        "keycode 32 = 0x0b00\n" );

    EXPECT_EQ ( parsed.size(), 2u );
    EXPECT_EQ ( parsed.at ( KEY_A ), "a" );
    EXPECT_EQ ( parsed.at ( KEY_S ), "s" );
}

TEST_F ( KeyMapLoaderTest, usFixtureDiscoveredTableMatchesDefaultTable )
{
    const auto parsed = hemiola::parseDumpkeys ( readFixture ( "dumpkeys_us.txt" ) );
    const hemiola::KeyTable discovered ( parsed );
    const hemiola::KeyTable defaults;

    for ( const auto& [key, expected] : hemiola::KeyTable::defaultCharKeys() ) {
        EXPECT_EQ ( discovered.charKeys ( key ), expected );
        EXPECT_EQ ( discovered.getKeyCode ( expected ), key );
        EXPECT_EQ ( defaults.charKeys ( key ), expected );
    }
    EXPECT_FALSE ( discovered.isCharKey ( KEY_KP1 ) );
    EXPECT_FALSE ( discovered.isCharKey ( KEY_102ND ) );
}

TEST_F ( KeyMapLoaderTest, azertyAndDvorakChangeCharactersAndReverseMap )
{
    const hemiola::KeyTable azerty (
        hemiola::parseDumpkeys ( readFixture ( "dumpkeys_fr_azerty.txt" ) ) );
    EXPECT_EQ ( azerty.charKeys ( KEY_Q ), "a" );
    EXPECT_EQ ( azerty.charKeys ( KEY_A ), "q" );
    EXPECT_EQ ( azerty.charKeys ( KEY_1 ), "&" );
    EXPECT_EQ ( azerty.getKeyCode ( "a" ), KEY_Q );
    EXPECT_EQ ( azerty.getKeyCode ( "q" ), KEY_A );
    EXPECT_EQ ( azerty.getKeyCode ( "&" ), KEY_1 );
    EXPECT_TRUE ( azerty.isCharKey ( KEY_GRAVE ) );
    EXPECT_EQ ( azerty.charKeys ( KEY_GRAVE ), "\xC2\xB2" );
    EXPECT_EQ ( azerty.getKeyCode ( "`" ), KEY_RESERVED );
    EXPECT_EQ ( azerty.getKeyCode ( "\xC2\xB2" ), KEY_GRAVE );

    const hemiola::KeyTable dvorak (
        hemiola::parseDumpkeys ( readFixture ( "dumpkeys_dvorak.txt" ) ) );
    EXPECT_EQ ( dvorak.charKeys ( KEY_S ), "o" );
    EXPECT_EQ ( dvorak.charKeys ( KEY_SEMICOLON ), "s" );
    EXPECT_EQ ( dvorak.getKeyCode ( "o" ), KEY_S );
    EXPECT_EQ ( dvorak.getKeyCode ( "s" ), KEY_SEMICOLON );
    EXPECT_FALSE ( dvorak.isCharKey ( KEY_KP1 ) );
}

TEST_F ( KeyMapLoaderTest, reverseLookupKeepsEveryKeyCodeForCharacter )
{
    hemiola::CharMap layout;
    layout [KEY_A] = "q";
    layout [KEY_Q] = "q";
    const hemiola::KeyTable table ( layout );

    const auto codes = table.getKeyCodes ( "q" );
    ASSERT_EQ ( codes.size(), 2u );
    EXPECT_NE ( std::find ( codes.begin(), codes.end(), KEY_A ), codes.end() );
    EXPECT_NE ( std::find ( codes.begin(), codes.end(), KEY_Q ), codes.end() );
    EXPECT_TRUE ( table.getKeyCodes ( "missing" ).empty() );
}

TEST_F ( KeyMapLoaderTest, discoveredTableKeepsDefaultPrintableKeysMissingFromMap )
{
    hemiola::CharMap partial;
    partial [KEY_Q] = "@";
    const hemiola::KeyTable table ( partial );

    EXPECT_EQ ( table.charKeys ( KEY_A ), "a" );
    EXPECT_EQ ( table.charKeys ( KEY_W ), "w" );
    EXPECT_EQ ( table.charKeys ( KEY_Q ), "@" );
    EXPECT_EQ ( table.getKeyCode ( "a" ), KEY_A );
    EXPECT_EQ ( table.getKeyCode ( "@" ), KEY_Q );
}

TEST_F ( KeyMapLoaderTest, specialKeysKeepPlaceholdersForDiscoveredTable )
{
    const std::vector<std::pair<unsigned int, std::string>> specialKeys = {
        { KEY_ENTER, "<ENTER/>" },   { KEY_ESC, "<ESC/>" },     { KEY_BACKSPACE, "<BACKSPACE/>" },
        { KEY_TAB, "<TAB/>" },       { KEY_SPACE, "<SPACE/>" }, { KEY_CAPSLOCK, "<CAPSLOCK/>" },
        { KEY_DELETE, "<DELETE/>" },
    };

    hemiola::CharMap discovered;
    for ( const auto& special : specialKeys ) {
        discovered [special.first] = "X";
        EXPECT_TRUE ( hemiola::KeyTable::isSpecialCharKey ( special.first ) );
    }
    EXPECT_FALSE ( hemiola::KeyTable::isSpecialCharKey ( KEY_A ) );
    discovered [KEY_A] = "q";
    discovered [KEY_KP1] = "1";

    const hemiola::KeyTable table ( discovered );
    const hemiola::KeyTable defaults;
    for ( const auto& [key, placeholder] : specialKeys ) {
        EXPECT_TRUE ( table.isCharKey ( key ) );
        EXPECT_EQ ( table.charKeys ( key ), placeholder );
        EXPECT_TRUE ( defaults.isCharKey ( key ) );
        EXPECT_EQ ( defaults.charKeys ( key ), placeholder );
    }
    EXPECT_EQ ( table.charKeys ( KEY_A ), "q" );
    EXPECT_FALSE ( table.isCharKey ( KEY_KP1 ) );
    EXPECT_EQ ( table.getKeyCode ( "1" ), KEY_1 );
}

TEST_F ( KeyMapLoaderTest, discoveredTableKeepsHidAndModifierTables )
{
    const hemiola::KeyTable discovered (
        hemiola::parseDumpkeys ( readFixture ( "dumpkeys_fr_azerty.txt" ) ) );
    const hemiola::KeyTable defaults;
    m_Logger->set_level ( spdlog::level::off );

    for ( unsigned int key = 0; key <= KEY_MAX; ++key ) {
        EXPECT_EQ ( discovered.scanToHex ( key ), defaults.scanToHex ( key ) );
        EXPECT_EQ ( discovered.modToHex ( key ), defaults.modToHex ( key ) );
    }
    EXPECT_EQ ( discovered.scanToHex ( KEY_KP1 ), 0x59 );
    EXPECT_EQ ( discovered.scanToHex ( KEY_102ND ), 0x64 );
}

TEST_F ( KeyMapLoaderTest, buildKeyMapReturnsFilteredMapAndLogsInfo )
{
    const auto us = hemiola::buildKeyMap ( readFixture ( "dumpkeys_us.txt" ) );
    ASSERT_TRUE ( us.has_value() );
    EXPECT_EQ ( us->size(), 47u );
    EXPECT_EQ ( us->at ( KEY_A ), "a" );
    EXPECT_EQ ( us->count ( KEY_SPACE ), 0u );
    EXPECT_EQ ( us->count ( KEY_KP1 ), 0u );
    EXPECT_EQ ( us->count ( KEY_102ND ), 0u );
    for ( const auto& entry : *us ) {
        EXPECT_GT ( hemiola::KeyTable::defaultCharKeys().count ( entry.first ), 0u );
        EXPECT_FALSE ( hemiola::KeyTable::isSpecialCharKey ( entry.first ) );
    }
    EXPECT_TRUE ( hasLog ( spdlog::level::info, { "Discovered keymap", "47" } ) );

    const auto azerty = hemiola::buildKeyMap ( readFixture ( "dumpkeys_fr_azerty.txt" ) );
    ASSERT_TRUE ( azerty.has_value() );
    EXPECT_EQ ( azerty->at ( KEY_Q ), "a" );
    EXPECT_EQ ( azerty->at ( KEY_A ), "q" );
    EXPECT_EQ ( azerty->at ( KEY_1 ), "&" );
    EXPECT_EQ ( azerty->at ( KEY_GRAVE ), "\xC2\xB2" );
    EXPECT_EQ ( azerty->count ( KEY_KP1 ), 0u );

    const auto dvorak = hemiola::buildKeyMap ( readFixture ( "dumpkeys_dvorak.txt" ) );
    ASSERT_TRUE ( dvorak.has_value() );
    EXPECT_EQ ( dvorak->at ( KEY_S ), "o" );
    EXPECT_EQ ( dvorak->at ( KEY_SEMICOLON ), "s" );
    EXPECT_EQ ( dvorak->count ( KEY_KP1 ), 0u );
}

TEST_F ( KeyMapLoaderTest, buildKeyMapRejectsEmptyInput )
{
    const auto result = hemiola::buildKeyMap ( readFixture ( "dumpkeys_empty.txt" ) );

    EXPECT_FALSE ( result.has_value() );
    EXPECT_TRUE ( hasFallbackLog ( { "no base", "(entries: 0)" } ) );
}

TEST_F ( KeyMapLoaderTest, buildKeyMapRejectsGarbageInput )
{
    const auto result = hemiola::buildKeyMap ( readFixture ( "dumpkeys_garbage.txt" ) );

    EXPECT_FALSE ( result.has_value() );
    EXPECT_TRUE ( hasFallbackLog ( { "no base", "(entries: 0)" } ) );
}

TEST_F ( KeyMapLoaderTest, buildKeyMapRejectsShortInput )
{
    const auto result = hemiola::buildKeyMap ( readFixture ( "dumpkeys_short.txt" ) );

    EXPECT_FALSE ( result.has_value() );
    EXPECT_TRUE ( hasFallbackLog ( { "fewer than 30", "(entries: 29)" } ) );
}

TEST_F ( KeyMapLoaderTest, buildKeyMapRejectsMissingLetterInput )
{
    const auto result = hemiola::buildKeyMap ( readFixture ( "dumpkeys_missing_letter.txt" ) );

    EXPECT_FALSE ( result.has_value() );
    EXPECT_TRUE ( hasFallbackLog ( { "missing base letters", "'z'", "(entries: 46)" } ) );
}

TEST_F ( KeyMapLoaderTest, executeThrowsOnFailedExitStatus )
{
    try {
        ( void )hemiola::execute ( "printf ok; exit 7" );
        FAIL() << "expected ExecutionException";
    } catch ( const hemiola::ExecutionException& exc ) {
        EXPECT_EQ ( exc.code(), 7 );
    }
    EXPECT_EQ ( hemiola::execute ( "printf ok" ), "ok" );
}

TEST_F ( KeyMapLoaderTest, discoverKeyMapFallsBackOnFailedPipeline )
{
    const auto result = hemiola::discoverKeyMap ( "printf 'keycode 30 = 0x0067\\n'; exit 1",
                                                  std::chrono::milliseconds ( 1000 ) );

    EXPECT_FALSE ( result.has_value() );
    EXPECT_TRUE ( hasFallbackLog ( { "Failed to execute dumpkeys", "code 1", "(entries: 0)" } ) );
}

TEST_F ( KeyMapLoaderTest, discoverKeyMapFallsBackWhenPipelineStageFails )
{
    const std::string command = "(/bin/cat " + std::string ( TEST_FIXTURE_DIR )
                                + "/dumpkeys_us.txt; exit 1) | /bin/grep '^keycode'";
    const auto result = hemiola::discoverKeyMap ( command, std::chrono::milliseconds ( 1000 ) );

    EXPECT_FALSE ( result.has_value() );
    EXPECT_TRUE ( hasFallbackLog ( { "Failed to execute dumpkeys", "code 1", "(entries: 0)" } ) );
}

TEST_F ( KeyMapLoaderTest, discoverKeyMapFallsBackOnHungCommand )
{
    const auto start = std::chrono::steady_clock::now();
    const auto result = hemiola::discoverKeyMap ( "sleep 5", std::chrono::milliseconds ( 50 ) );
    const auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_FALSE ( result.has_value() );
    EXPECT_LT ( elapsed, std::chrono::seconds ( 2 ) );
    EXPECT_TRUE (
        hasFallbackLog ( { "Failed to execute dumpkeys", "timed out", "(entries: 0)" } ) );
}
