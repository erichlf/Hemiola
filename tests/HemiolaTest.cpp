/*
  MIT License
  Copyright (c) 2021-2022 Erich L Foster
  Pission is hereby granted, free of charge, to any person obtaining a copy
  of this software and associated documentation files (the "Software"), to deal
  in the Software without restriction, including without limitation the rights
  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  copies of the Software, and to pit persons to whom the Software is
  furnished to do so, subject to the following conditions:
  The above copyright notice and this pission notice shall be included in all
  copies or substantial portions of the Software.
  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  SOFTWARE.
*/
#include "FakeInputHID.h"
#include "Hemiola.h"
#include "KeyChords.h"
#include "KeyReport.h"
#include "KeyTable.h"
#include "KeyboardEvents.h"
#include "Logger.h"
#include "OutputHID.h"
#include "SettingsReload.h"
#include "TempConfig.h"
#include "TestFixtures.h"
#include "Utils.h"

#include <fmt/core.h>
#include <fmt/ranges.h>
#include <gtest/gtest.h>
#include <linux/input-event-codes.h>
#include <linux/input.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/null_sink.h>
#include <spdlog/spdlog.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
    class RecordingSink : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        const std::vector<std::string>& messages() const { return m_Messages; }

        bool contains ( const std::string& text ) const
        {
            std::lock_guard<std::mutex> lock ( m_MessagesMutex );
            for ( const auto& message : m_Messages ) {
                if ( message.find ( text ) != std::string::npos ) {
                    return true;
                }
            }
            return false;
        }

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override
        {
            std::lock_guard<std::mutex> lock ( m_MessagesMutex );
            m_Messages.emplace_back ( msg.payload.data(), msg.payload.size() );
        }

        void flush_() override {}

    private:
        mutable std::mutex m_MessagesMutex;
        std::vector<std::string> m_Messages;
    };

    std::string messageBody ( const std::string& formatted )
    {
        const auto marker = formatted.find ( "] " );
        return marker == std::string::npos ? formatted : formatted.substr ( marker + 2 );
    }
}  // namespace

// Injected test threshold plus margin for the timer thread to wake and emit.
static constexpr auto kTestTimeThreshold = std::chrono::milliseconds ( 300 );
static constexpr auto kExpiryWait = std::chrono::milliseconds ( 450 );
// Bound for a helper thread to finish, so a regression fails the test instead of hanging.
static constexpr auto kThreadTimeout = std::chrono::seconds ( 2 );

class TestOutputHID : public hemiola::OutputHID
{
public:
    TestOutputHID() = default;
    TestOutputHID ( const TestOutputHID& ) = delete;
    TestOutputHID ( TestOutputHID&& ) = delete;
    TestOutputHID& operator= ( const TestOutputHID& ) = delete;
    TestOutputHID& operator= ( TestOutputHID&& ) = delete;

    ~TestOutputHID() = default;

    void open() override {}

    void write ( const hemiola::KeyReport& report ) const override
    {
        m_Reports.push_back ( report );
    }

    unsigned int writes() const { return m_Reports.size(); }

    const std::vector<hemiola::KeyReport>& reports() const { return m_Reports; }

private:
    mutable std::vector<hemiola::KeyReport> m_Reports;
};

class ThrowingOutputHID : public hemiola::OutputHID
{
public:
    void open() override {}

    void write ( const hemiola::KeyReport& ) const override { throw std::runtime_error ( "boom" ); }
};

struct HemiolaHarness
{
    TempConfig config;
    std::shared_ptr<hemiola::KeyTable> keyTable = std::make_shared<hemiola::KeyTable>();
    std::shared_ptr<hemiola::KeyChords> chords = std::make_shared<hemiola::KeyChords> ( keyTable );
    std::shared_ptr<TestOutputHID> output = std::make_shared<TestOutputHID>();
    std::shared_ptr<hemiola::Hemiola> hemiola;

    explicit HemiolaHarness ( const std::string& yaml )
        : config ( yaml )
    {
        chords->buildMap();
        hemiola
            = std::make_shared<hemiola::Hemiola> ( keyTable, chords, output, kTestTimeThreshold );
    }
};

static uint8_t firstKey ( const hemiola::KeyReport& report )
{
    for ( uint16_t usage = 0; usage < 256; ++usage ) {
        if ( usage >= 0xE0 && usage <= 0xE7 ) {
            continue;
        }
        if ( report.isKeySet ( static_cast<uint8_t> ( usage ) ) ) {
            return static_cast<uint8_t> ( usage );
        }
    }
    return 0;
}

static std::vector<uint8_t> pressedKeys ( const TestOutputHID& output )
{
    std::vector<uint8_t> keys;
    for ( const auto& report : output.reports() ) {
        if ( const auto key = firstKey ( report ); key != 0 ) {
            keys.push_back ( key );
        }
    }
    return keys;
}

static void feedEvents ( const std::shared_ptr<hemiola::KeyTable>& keyTable,
                         hemiola::Hemiola& hemiola,
                         const std::queue<input_event>& events )
{
    auto device = std::make_shared<hemiola::FakeInputHID>();
    device->setData ( events );
    device->setDisconnect ( true );
    hemiola::KeyboardEvents keyboardEvents ( keyTable, device );
    keyboardEvents.capture (
        [&hemiola] ( hemiola::KeyReport report, unsigned int key ) {
            hemiola.handleEvent ( report, key );
        },
        [] ( std::exception_ptr ) {} );
}

class HemiolaTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        // No config here: tests needing specials use HemiolaHarness, which builds the map.
        m_KeyTable = std::make_shared<hemiola::KeyTable>();
        m_KeyChords = std::make_shared<hemiola::KeyChords> ( m_KeyTable );
        m_Output = std::make_shared<TestOutputHID>();

        m_Hemiola = std::make_shared<hemiola::Hemiola> ( m_KeyTable,
                                                         m_KeyChords,
                                                         m_Output,
                                                         kTestTimeThreshold );
    }

public:
    void addKey ( unsigned int key ) { m_Hemiola->addKey ( key ); }

    void run() { m_Hemiola->run(); }

    void stop() { m_Hemiola->stop(); }

    void destroy() { m_Hemiola.reset(); }

    unsigned int writes() const { return m_Output->writes(); }

    const auto& captured() { return m_Hemiola->captured(); }

    std::unique_ptr<hemiola::Hemiola> createHemiola()
    {
        return std::make_unique<hemiola::Hemiola> ( m_KeyTable,
                                                    m_KeyChords,
                                                    m_Output,
                                                    kTestTimeThreshold );
    }

    std::string getWord ( const std::string& chord ) { return m_KeyChords->getWord ( chord ); }

private:
    std::shared_ptr<hemiola::KeyTable> m_KeyTable;
    std::shared_ptr<hemiola::KeyChords> m_KeyChords;
    std::shared_ptr<TestOutputHID> m_Output;
    std::shared_ptr<hemiola::Hemiola> m_Hemiola;
};

TEST_F ( HemiolaTest, addKeyTest )
{
    EXPECT_EQ ( this->captured().empty(), true );

    this->addKey ( KEY_H );
    this->addKey ( KEY_E );
    this->addKey ( KEY_M );
    this->addKey ( KEY_I );
    this->addKey ( KEY_O );
    this->addKey ( KEY_L );
    this->addKey ( KEY_A );
    EXPECT_EQ ( this->captured().size(), 7u );
    EXPECT_EQ ( this->captured().count ( KEY_H ), 1u );
    EXPECT_EQ ( this->captured().count ( KEY_E ), 1u );
    EXPECT_EQ ( this->captured().count ( KEY_M ), 1u );
    EXPECT_EQ ( this->captured().count ( KEY_I ), 1u );
    EXPECT_EQ ( this->captured().count ( KEY_O ), 1u );
    EXPECT_EQ ( this->captured().count ( KEY_L ), 1u );
    EXPECT_EQ ( this->captured().count ( KEY_A ), 1u );

    this->addKey ( KEY_SPACE );
    EXPECT_EQ ( this->captured().empty(), true );

    this->addKey ( KEY_RIGHTCTRL );
    this->addKey ( KEY_C );
    this->addKey ( KEY_RIGHTCTRL );
    EXPECT_EQ ( this->captured().empty(), true );

    this->addKey ( KEY_A );
    EXPECT_EQ ( this->captured().size(), 1u );
    EXPECT_EQ ( this->captured().count ( KEY_A ), 1u );
}

TEST_F ( HemiolaTest, traceLoggingDoesNotExposeKeyCodes )
{
    std::vector<std::string> messages;
    {
        auto sink = std::make_shared<RecordingSink>();
        hemiola::Logger logger ( sink, "trace" );
        HemiolaHarness h { "past: \",\"\nchords:\n  x: x\n" };

        h.hemiola->addKey ( KEY_Q );
        hemiola::KeyReport press {};
        press.setKey ( h.keyTable->scanToHex ( KEY_Q ) );
        h.hemiola->handleEvent ( press, KEY_Q );

        spdlog::default_logger()->flush();
        spdlog::shutdown();
        messages = sink->messages();
    }
    spdlog::set_default_logger (
        std::make_shared<spdlog::logger> ( "", std::make_shared<spdlog::sinks::null_sink_mt>() ) );

    const auto scanCode = std::to_string ( KEY_Q );
    for ( const auto& formatted : messages ) {
        const auto body = messageBody ( formatted );
        EXPECT_EQ ( body.find ( "KEY:" ), std::string::npos ) << formatted;
        EXPECT_EQ ( body.find ( scanCode ), std::string::npos ) << formatted;
    }
}

TEST_F ( HemiolaTest, backspaceKeyTest )
{
    this->addKey ( KEY_RIGHTSHIFT );
    this->addKey ( KEY_A );
    this->addKey ( KEY_RIGHTSHIFT );
    EXPECT_EQ ( this->captured().size(), 2u );
    EXPECT_EQ ( this->captured().count ( KEY_A ), 1u );

    this->addKey ( KEY_BACKSPACE );
    EXPECT_EQ ( this->captured().empty(), true );

    this->addKey ( KEY_RIGHTSHIFT );
    this->addKey ( KEY_A );
    this->addKey ( KEY_B );
    this->addKey ( KEY_RIGHTSHIFT );
    EXPECT_EQ ( this->captured().size(), 3u );
    EXPECT_EQ ( this->captured().count ( KEY_A ), 1u );
    EXPECT_EQ ( this->captured().count ( KEY_B ), 1u );

    this->addKey ( KEY_BACKSPACE );
    EXPECT_EQ ( this->captured().size(), 2u );
    EXPECT_EQ ( this->captured().count ( KEY_A ), 1u );

    // One more backspace removes the remaining regular key and clears ordinary modifiers.
    this->addKey ( KEY_BACKSPACE );
    EXPECT_TRUE ( this->captured().empty() );

    this->addKey ( KEY_RIGHTSHIFT );
    this->addKey ( KEY_RIGHTALT );
    this->addKey ( KEY_A );
    this->addKey ( KEY_RIGHTALT );
    this->addKey ( KEY_RIGHTSHIFT );
    EXPECT_EQ ( this->captured().size(), 3u );
    EXPECT_EQ ( this->captured().count ( KEY_A ), 1u );

    this->addKey ( KEY_BACKSPACE );
    EXPECT_TRUE ( this->captured().empty() );
}

TEST_F ( HemiolaTest, configuredControlKeySpecialsAreCaptured )
{
    HemiolaHarness h {
        "dup: \"<SPACE/>\"\nplural: \"<ENTER/>\"\n"
        "past: \"<BACKSPACE/>\"\nchords:\n  begin: bg\n"
    };

    h.hemiola->addKey ( KEY_SPACE );
    h.hemiola->addKey ( KEY_ENTER );
    h.hemiola->addKey ( KEY_BACKSPACE );

    EXPECT_EQ ( h.hemiola->captured().size(), 3u );
    EXPECT_EQ ( h.hemiola->captured().count ( KEY_SPACE ), 1u );
    EXPECT_EQ ( h.hemiola->captured().count ( KEY_ENTER ), 1u );
    EXPECT_EQ ( h.hemiola->captured().count ( KEY_BACKSPACE ), 1u );
}

TEST_F ( HemiolaTest, handleEventForwardsPrintableConfiguredSpecialOutput )
{
    HemiolaHarness h { "past: \",\"\nchords:\n  begin: bg\n  began: \"bg + past\"\n" };

    hemiola::KeyReport press {};
    press.setKey ( h.keyTable->scanToHex ( KEY_B ) );
    h.hemiola->handleEvent ( press, KEY_B );

    hemiola::KeyReport comma {};
    comma.setKey ( h.keyTable->scanToHex ( KEY_COMMA ) );
    h.hemiola->handleEvent ( comma, KEY_COMMA );

    ASSERT_EQ ( h.output->reports().size(), 2u );
    EXPECT_EQ ( firstKey ( h.output->reports() [0] ), h.keyTable->scanToHex ( KEY_B ) );
    EXPECT_EQ ( firstKey ( h.output->reports() [1] ), h.keyTable->scanToHex ( KEY_COMMA ) );
    EXPECT_EQ ( h.hemiola->captured().count ( KEY_COMMA ), 1u );
}

TEST_F ( HemiolaTest, handleEventSuppressesConfiguredModifierSpecialOutput )
{
    HemiolaHarness h { "past: RALT\nchords:\n  bg+past: began\n" };

    hemiola::KeyReport mod {};
    mod.setModifier ( h.keyTable->modToHex ( KEY_RIGHTALT ) );
    h.hemiola->handleEvent ( mod, KEY_RIGHTALT );

    EXPECT_TRUE ( h.output->reports().empty() );
    EXPECT_EQ ( h.hemiola->captured().count ( KEY_RIGHTALT ), 1u );
}

TEST_F ( HemiolaTest, handleEventSuppressesConfiguredControlKeySpecialOutput )
{
    HemiolaHarness h { "past: \"<ENTER/>\"\nchords:\n  begin: bg\n" };

    hemiola::KeyReport enter {};
    enter.setKey ( h.keyTable->scanToHex ( KEY_ENTER ) );
    h.hemiola->handleEvent ( enter, KEY_ENTER );

    EXPECT_TRUE ( h.output->reports().empty() );
    EXPECT_EQ ( h.hemiola->captured().count ( KEY_ENTER ), 1u );
}

TEST_F ( HemiolaTest, suppressedControlSpecialIsNotForwardedOnTrailingEvents )
{
    HemiolaHarness h { "past: \"<ENTER/>\"\nchords:\n  begin: bg\n" };

    std::queue<input_event> events;
    events.push ( input_event { .type = EV_KEY, .code = KEY_ENTER, .value = EV_MAKE } );
    events.push ( input_event { .type = EV_SYN, .code = SYN_REPORT, .value = 0 } );
    events.push ( input_event { .type = EV_MSC, .code = MSC_SCAN, .value = KEY_ENTER } );
    events.push ( input_event { .type = EV_KEY, .code = KEY_ENTER, .value = EV_REPEAT } );
    events.push ( input_event { .type = EV_KEY, .code = KEY_ENTER, .value = EV_BREAK } );
    feedEvents ( h.keyTable, *h.hemiola, events );

    EXPECT_TRUE ( pressedKeys ( *h.output ).empty() );
    EXPECT_EQ ( h.hemiola->captured().count ( KEY_ENTER ), 1u );
}

TEST_F ( HemiolaTest, nonKeyEventsDoNotDuplicateOrdinaryKeyForwarding )
{
    HemiolaHarness h { "past: \"<ENTER/>\"\nchords:\n  begin: bg\n" };

    std::queue<input_event> events;
    events.push ( input_event { .type = EV_KEY, .code = KEY_A, .value = EV_MAKE } );
    events.push ( input_event { .type = EV_SYN, .code = SYN_REPORT, .value = 0 } );
    events.push ( input_event { .type = EV_KEY, .code = KEY_A, .value = EV_BREAK } );
    events.push ( input_event { .type = EV_SYN, .code = SYN_REPORT, .value = 0 } );
    feedEvents ( h.keyTable, *h.hemiola, events );

    const std::vector<uint8_t> expected { h.keyTable->scanToHex ( KEY_A ) };
    EXPECT_EQ ( pressedKeys ( *h.output ), expected );
}

TEST_F ( HemiolaTest, backspaceRemovesCapturedSpecialModifier )
{
    HemiolaHarness h { "past: RSHIFT\nchords:\n  bg+past: began\n" };

    h.hemiola->addKey ( KEY_A );
    h.hemiola->addKey ( KEY_RIGHTSHIFT );
    ASSERT_EQ ( h.hemiola->captured().size(), 2u );

    h.hemiola->addKey ( KEY_BACKSPACE );
    EXPECT_EQ ( h.hemiola->captured().count ( KEY_RIGHTSHIFT ), 0u );
    EXPECT_EQ ( h.hemiola->captured().count ( KEY_A ), 1u );

    h.hemiola->addKey ( KEY_BACKSPACE );
    EXPECT_TRUE ( h.hemiola->captured().empty() );
}

TEST_F ( HemiolaTest, backspaceCleanupPreservesOnlySpecials )
{
    HemiolaHarness h { "past: \",\"\nchords:\n  begin: bg\n  began: \"bg + past\"\n" };

    h.hemiola->addKey ( KEY_COMMA );
    h.hemiola->addKey ( KEY_A );
    ASSERT_EQ ( h.hemiola->captured().size(), 2u );

    // remove regular key; special should remain (cleanup must preserve configured specials)
    h.hemiola->addKey ( KEY_BACKSPACE );
    EXPECT_EQ ( h.hemiola->captured().count ( KEY_A ), 0u );
    EXPECT_EQ ( h.hemiola->captured().count ( KEY_COMMA ), 1u );

    // removing the special leaves nothing
    h.hemiola->addKey ( KEY_BACKSPACE );
    EXPECT_TRUE ( h.hemiola->captured().empty() );
}

TEST_F ( HemiolaTest, runReplacesRawChordWithWord )
{
    HemiolaHarness h { "past: \",\"\nchords:\n  begin: bg\n  began: \"bg + past\"\n" };

    h.hemiola->addKey ( KEY_B );
    h.hemiola->addKey ( KEY_G );
    h.hemiola->addKey ( KEY_COMMA );
    h.hemiola->run();
    std::this_thread::sleep_for ( kExpiryWait );
    h.hemiola->stop();

    std::vector<uint8_t> keys;
    for ( const auto& report : h.output->reports() ) {
        if ( const auto key = firstKey ( report ); key != 0 ) {
            keys.push_back ( key );
        }
        // release reports must clear modifiers
        EXPECT_EQ ( report.modifiers(), 0 );
    }
    const std::vector<uint8_t> expected {
        h.keyTable->scanToHex ( KEY_BACKSPACE ), h.keyTable->scanToHex ( KEY_BACKSPACE ),
        h.keyTable->scanToHex ( KEY_BACKSPACE ), h.keyTable->scanToHex ( KEY_B ),
        h.keyTable->scanToHex ( KEY_E ),         h.keyTable->scanToHex ( KEY_G ),
        h.keyTable->scanToHex ( KEY_A ),         h.keyTable->scanToHex ( KEY_N ),
    };
    EXPECT_EQ ( keys, expected );
}

TEST_F ( HemiolaTest, handleEventEmitsSingleUnmatchedKeyOnce )
{
    HemiolaHarness h { "past: \",\"\nchords:\n  begin: bg\n" };

    hemiola::KeyReport press {};
    press.setKey ( h.keyTable->scanToHex ( KEY_I ) );
    h.hemiola->handleEvent ( press, KEY_I );

    hemiola::KeyReport release {};
    h.hemiola->handleEvent ( release, KEY_I );

    h.hemiola->run();
    std::this_thread::sleep_for ( kExpiryWait );
    h.hemiola->stop();

    const std::vector<uint8_t> expected { h.keyTable->scanToHex ( KEY_I ) };
    EXPECT_EQ ( pressedKeys ( *h.output ), expected );
}

TEST_F ( HemiolaTest, handleEventEmitsUnmatchedKeysOnce )
{
    HemiolaHarness h { "past: \",\"\nchords:\n  begin: bg\n  began: \"bg + past\"\n" };

    for ( const auto key : { KEY_A, KEY_B } ) {
        hemiola::KeyReport press {};
        press.setKey ( h.keyTable->scanToHex ( key ) );
        h.hemiola->handleEvent ( press, key );
    }

    h.hemiola->run();
    std::this_thread::sleep_for ( kExpiryWait );
    h.hemiola->stop();

    const std::vector<uint8_t> expected { h.keyTable->scanToHex ( KEY_A ),
                                          h.keyTable->scanToHex ( KEY_B ) };
    EXPECT_EQ ( pressedKeys ( *h.output ), expected );
}

// Name predates the blanket-rule change; this test now pins the unmatched skip of timer output.
TEST_F ( HemiolaTest, runEmitsSpecialCharacterForUnmatchedChord )
{
    HemiolaHarness h { "past: \",\"\nchords:\n  begin: bg\n" };

    h.hemiola->addKey ( KEY_ESC );
    h.hemiola->addKey ( KEY_COMMA );
    h.hemiola->run();
    std::this_thread::sleep_for ( kExpiryWait );
    h.hemiola->stop();

    EXPECT_TRUE ( h.output->reports().empty() );
}

TEST_F ( HemiolaTest, unmatchedControlSpecialIsReplayedWithoutBackspace )
{
    HemiolaHarness h { "past: \"<ESC/>\"\nchords:\n  begin: bg\n" };

    hemiola::KeyReport press {};
    press.setKey ( h.keyTable->scanToHex ( KEY_ESC ) );
    h.hemiola->handleEvent ( press, KEY_ESC );
    EXPECT_TRUE ( h.output->reports().empty() );

    h.hemiola->run();
    std::this_thread::sleep_for ( kExpiryWait );
    h.hemiola->stop();

    const std::vector<uint8_t> expected { h.keyTable->scanToHex ( KEY_ESC ) };
    EXPECT_EQ ( pressedKeys ( *h.output ), expected );
}

TEST_F ( HemiolaTest, unmatchedBatchReplaysOnlySuppressedControlSpecial )
{
    HemiolaHarness h { "past: \"<ESC/>\"\nchords:\n  begin: bg\n" };

    hemiola::KeyReport keyA {};
    keyA.setKey ( h.keyTable->scanToHex ( KEY_A ) );
    h.hemiola->handleEvent ( keyA, KEY_A );

    hemiola::KeyReport esc {};
    esc.setKey ( h.keyTable->scanToHex ( KEY_ESC ) );
    h.hemiola->handleEvent ( esc, KEY_ESC );

    ASSERT_EQ ( h.output->reports().size(), 1u );
    EXPECT_EQ ( firstKey ( h.output->reports() [0] ), h.keyTable->scanToHex ( KEY_A ) );

    h.hemiola->run();
    std::this_thread::sleep_for ( kExpiryWait );
    h.hemiola->stop();

    const std::vector<uint8_t> expected { h.keyTable->scanToHex ( KEY_A ),
                                          h.keyTable->scanToHex ( KEY_ESC ) };
    EXPECT_EQ ( pressedKeys ( *h.output ), expected );
}

TEST_F ( HemiolaTest, matchedControlSpecialStillEmitsWord )
{
    HemiolaHarness h { "past: \"<ESC/>\"\nchords:\n  a: \"b+past\"\n" };

    h.hemiola->addKey ( KEY_B );
    h.hemiola->addKey ( KEY_ESC );
    h.hemiola->run();
    std::this_thread::sleep_for ( kExpiryWait );
    h.hemiola->stop();

    const std::vector<uint8_t> expected { h.keyTable->scanToHex ( KEY_BACKSPACE ),
                                          h.keyTable->scanToHex ( KEY_A ) };
    EXPECT_EQ ( pressedKeys ( *h.output ), expected );
}

// Name predates the blanket-rule change; this test now pins the unmatched skip of timer output.
TEST_F ( HemiolaTest, unmatchedReplayStillCoversPrintableSpecialAndTab )
{
    HemiolaHarness h { "past: \",\"\nchords:\n  begin: bg\n" };

    h.hemiola->addKey ( KEY_COMMA );
    h.hemiola->addKey ( KEY_TAB );
    h.hemiola->run();
    std::this_thread::sleep_for ( kExpiryWait );
    h.hemiola->stop();

    EXPECT_TRUE ( h.output->reports().empty() );
}

// Name predates the blanket-rule change; this test now pins forwarded-only reports with no replay.
TEST_F ( HemiolaTest, repeatedCapturedKeyEmitsRepeatedBackspacesAndReplay )
{
    HemiolaHarness h { "past: \",\"\nchords:\n  begin: bg\n" };

    hemiola::KeyReport press {};
    press.setKey ( h.keyTable->scanToHex ( KEY_B ) );
    h.hemiola->handleEvent ( press, KEY_B );
    h.hemiola->handleEvent ( press, KEY_B );
    h.hemiola->run();
    std::this_thread::sleep_for ( kExpiryWait );
    h.hemiola->stop();

    const std::vector<uint8_t> expected { h.keyTable->scanToHex ( KEY_B ),
                                          h.keyTable->scanToHex ( KEY_B ) };
    EXPECT_EQ ( pressedKeys ( *h.output ), expected );
}

// Name predates the blanket-rule change; this test now pins the forwarded-only modified report.
TEST_F ( HemiolaTest, unmatchedReplayPreservesModifiers )
{
    HemiolaHarness h { "past: \",\"\nchords:\n  begin: bg\n" };

    const uint8_t shift = h.keyTable->modToHex ( KEY_LEFTSHIFT );
    hemiola::KeyReport press {};
    press.setModifier ( shift );
    press.setKey ( h.keyTable->scanToHex ( KEY_B ) );
    h.hemiola->handleEvent ( press, KEY_B );

    h.hemiola->run();
    std::this_thread::sleep_for ( kExpiryWait );
    h.hemiola->stop();

    ASSERT_EQ ( h.output->reports().size(), 1u );
    EXPECT_EQ ( firstKey ( h.output->reports() [0] ), h.keyTable->scanToHex ( KEY_B ) );
    EXPECT_EQ ( h.output->reports() [0].modifiers(), shift );
}

TEST_F ( HemiolaTest, timerOutputFailureRoutesToOnError )
{
    TempConfig config { "past: \",\"\nchords:\n  begin: bg\n  began: \"bg + past\"\n" };
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    auto keyChords = std::make_shared<hemiola::KeyChords> ( keyTable );
    keyChords->buildMap();
    auto output = std::make_shared<ThrowingOutputHID>();

    auto calls = std::make_shared<std::atomic<int>> ( 0 );
    std::weak_ptr<std::atomic<int>> weak = calls;
    // Keep the callback's state alive until this scoped Hemiola is destroyed.
    {
        hemiola::Hemiola hemiola ( keyTable,
                                   keyChords,
                                   output,
                                   kTestTimeThreshold,
                                   [calls] ( std::exception_ptr ) { ++*calls; } );

        hemiola.addKey ( KEY_B );
        hemiola.addKey ( KEY_G );
        hemiola.run();
        std::this_thread::sleep_for ( kExpiryWait );
        hemiola.stop();

        EXPECT_EQ ( calls->load(), 1 );
    }

    calls.reset();
    EXPECT_TRUE ( weak.expired() );  // callback state released with Hemiola
}

TEST_F ( HemiolaTest, stopFromTimerErrorCallbackIsSafe )
{
    TempConfig config { "past: \",\"\nchords:\n  begin: bg\n  began: \"bg + past\"\n" };
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    auto keyChords = std::make_shared<hemiola::KeyChords> ( keyTable );
    keyChords->buildMap();
    auto output = std::make_shared<ThrowingOutputHID>();

    std::atomic<bool> callbackRan { false };
    std::atomic<bool> stopReturned { false };
    hemiola::Hemiola* active = nullptr;
    hemiola::Hemiola hemiola ( keyTable,
                               keyChords,
                               output,
                               kTestTimeThreshold,
                               [&] ( std::exception_ptr ) {
                                   callbackRan = true;
                                   active->stop();
                                   stopReturned = true;
                               } );
    active = &hemiola;

    hemiola.addKey ( KEY_B );
    hemiola.addKey ( KEY_G );
    hemiola.run();
    std::this_thread::sleep_for ( kExpiryWait );
    hemiola.stop();

    EXPECT_TRUE ( callbackRan.load() );
    EXPECT_TRUE ( stopReturned.load() );
}

TEST_F ( HemiolaTest, timerErrorCallbackExceptionIsSwallowed )
{
    TempConfig config { "past: \",\"\nchords:\n  begin: bg\n  began: \"bg + past\"\n" };
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    auto keyChords = std::make_shared<hemiola::KeyChords> ( keyTable );
    keyChords->buildMap();
    auto output = std::make_shared<ThrowingOutputHID>();

    auto calls = std::make_shared<std::atomic<int>> ( 0 );
    {
        hemiola::Hemiola hemiola ( keyTable,
                                   keyChords,
                                   output,
                                   kTestTimeThreshold,
                                   [calls] ( std::exception_ptr ) {
                                       ++*calls;
                                       throw std::runtime_error ( "callback" );
                                   } );

        hemiola.addKey ( KEY_B );
        hemiola.addKey ( KEY_G );
        hemiola.run();
        std::this_thread::sleep_for ( kExpiryWait );
        EXPECT_NO_THROW ( hemiola.stop() );
        EXPECT_EQ ( calls->load(), 1 );
    }
}

TEST_F ( HemiolaTest, stopStopsTimer )
{
    this->run();
    this->addKey ( KEY_H );
    this->stop();

    const auto writes = this->writes();
    std::this_thread::sleep_for ( std::chrono::milliseconds ( 400 ) );
    EXPECT_EQ ( this->writes(), writes );
}

TEST_F ( HemiolaTest, runStopsOnDestruction )
{
    this->run();
    const auto start = std::chrono::steady_clock::now();
    this->destroy();
    const auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_LT ( elapsed, std::chrono::seconds ( 1 ) );
}

TEST_F ( HemiolaTest, constructsWithDefaultTimeThreshold )
{
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    auto keyChords = std::make_shared<hemiola::KeyChords> ( keyTable );
    auto output = std::make_shared<TestOutputHID>();
    const hemiola::Hemiola hemiola ( keyTable, keyChords, output );

    EXPECT_EQ ( hemiola.timeThreshold(), std::chrono::milliseconds ( 100 ) );
}

TEST_F ( HemiolaTest, reportsExplicitTimeThreshold )
{
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    auto keyChords = std::make_shared<hemiola::KeyChords> ( keyTable );
    auto output = std::make_shared<TestOutputHID>();
    const hemiola::Hemiola hemiola ( keyTable, keyChords, output, kTestTimeThreshold );

    EXPECT_EQ ( hemiola.timeThreshold(), kTestTimeThreshold );
}

TEST_F ( HemiolaTest, pressReleasePairIsCapturedOnce )
{
    HemiolaHarness h ( "past: \",\"\nchords:\n  begin: bg\n  began: \"bg + past\"\n" );

    hemiola::KeyReport press {};
    press.setKey ( h.keyTable->scanToHex ( KEY_B ) );
    h.hemiola->handleEvent ( press, KEY_B );

    hemiola::KeyReport release {};
    h.hemiola->handleEvent ( release, KEY_B );

    ASSERT_EQ ( h.hemiola->captured().size(), 1u );
    EXPECT_EQ ( h.hemiola->captured().at ( KEY_B ).count, 1u );

    h.hemiola->run();
    std::this_thread::sleep_for ( kExpiryWait );
    h.hemiola->stop();

    const auto keys = pressedKeys ( *h.output );
    const std::vector<uint8_t> expected { h.keyTable->scanToHex ( KEY_B ) };
    EXPECT_EQ ( keys, expected );
}

TEST_F ( HemiolaTest, suppressedModifierSpecialIsStrippedFromForwardedReports )
{
    HemiolaHarness h { "past: RALT\nchords:\n  bg+past: began\n" };

    hemiola::KeyReport mod {};
    mod.setModifier ( h.keyTable->modToHex ( KEY_RIGHTALT ) );
    h.hemiola->handleEvent ( mod, KEY_RIGHTALT );

    hemiola::KeyReport key {};
    key.setModifier ( h.keyTable->modToHex ( KEY_RIGHTALT ) );
    key.setKey ( h.keyTable->scanToHex ( KEY_A ) );
    h.hemiola->handleEvent ( key, KEY_A );

    ASSERT_EQ ( h.output->reports().size(), 1u );
    EXPECT_EQ ( firstKey ( h.output->reports() [0] ), h.keyTable->scanToHex ( KEY_A ) );
    EXPECT_EQ ( h.output->reports() [0].modifiers(), 0 );
    EXPECT_FALSE ( h.output->reports() [0].isKeySet ( 0xE6 ) );
}

TEST_F ( HemiolaTest, expiredBatchDefersWhileNewerPendingKeyTrails )
{
    HemiolaHarness h { "past: \",\"\nchords:\n  begin: bg\n  began: \"bg + past\"\n" };

    h.hemiola->addKey ( KEY_B );
    std::this_thread::sleep_for ( std::chrono::milliseconds ( 350 ) );
    h.hemiola->addKey ( KEY_G );  // newer pending key, not expired yet

    h.hemiola->run();
    std::this_thread::sleep_for ( std::chrono::milliseconds ( 100 ) );
    h.hemiola->stop();

    // No rewrite yet: B is expired but G is a newer pending key.
    EXPECT_TRUE ( h.output->reports().empty() );
}

TEST_F ( HemiolaTest, stopEndsTimerThread )
{
    auto hemiola = this->createHemiola();
    hemiola->run();

    auto stopFuture = std::async ( std::launch::async, [&hemiola] { hemiola->stop(); } );
    ASSERT_EQ ( stopFuture.wait_for ( kThreadTimeout ), std::future_status::ready );
    stopFuture.get();

    EXPECT_NO_THROW ( hemiola->stop() );
}

TEST_F ( HemiolaTest, destroyWithoutStopEndsTimerThread )
{
    auto destroyFuture = std::async ( std::launch::async, [this] {
        auto hemiola = this->createHemiola();
        hemiola->run();
    } );
    ASSERT_EQ ( destroyFuture.wait_for ( kThreadTimeout ), std::future_status::ready );
    destroyFuture.get();
}

TEST_F ( HemiolaTest, swapSettingsUpdatesThresholdAndChordMap )
{
    TempConfig config { "dup: \"=\"\nchords:\n  begin: bg\n  began: bg+dup\n" };
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    auto chords = std::make_shared<hemiola::KeyChords> ( keyTable );
    chords->buildMap();
    auto output = std::make_shared<TestOutputHID>();
    hemiola::Hemiola hemiola ( keyTable, chords, output, kTestTimeThreshold );

    TempConfig newer { "dup: \"=\"\nchords:\n  begin: bgn\n" };
    auto newChords = std::make_shared<hemiola::KeyChords> ( keyTable );
    ASSERT_TRUE ( newChords->buildMap ( hemiola::settings::load() ) );
    const auto newThreshold = std::chrono::milliseconds ( 250 );
    hemiola.swapSettings ( newThreshold, newChords );

    EXPECT_EQ ( hemiola.timeThreshold(), newThreshold );
    hemiola.addKey ( KEY_B );
    hemiola.addKey ( KEY_G );
    hemiola.addKey ( KEY_N );
    hemiola.run();
    std::this_thread::sleep_for ( kExpiryWait );
    hemiola.stop();
    const auto keys = pressedKeys ( *output );
    const std::vector<uint8_t> expected {
        keyTable->scanToHex ( KEY_BACKSPACE ), keyTable->scanToHex ( KEY_BACKSPACE ),
        keyTable->scanToHex ( KEY_BACKSPACE ), keyTable->scanToHex ( KEY_B ),
        keyTable->scanToHex ( KEY_E ),         keyTable->scanToHex ( KEY_G ),
        keyTable->scanToHex ( KEY_I ),         keyTable->scanToHex ( KEY_N )
    };
    EXPECT_EQ ( keys, expected );
}

TEST_F ( HemiolaTest, reloadHelperRejectsMissingOrInvalidThreshold )
{
    auto keyTable = std::make_shared<hemiola::KeyTable>();
    auto chords = std::make_shared<hemiola::KeyChords> ( keyTable );
    ASSERT_TRUE ( chords->buildMap ( YAML::Load ( "chords:\n  begin: bg\n" ) ) );
    auto output = std::make_shared<TestOutputHID>();
    hemiola::Hemiola hemiola ( keyTable, chords, output, std::chrono::milliseconds ( 175 ) );

    EXPECT_FALSE ( hemiola::applyReloadedSettings ( YAML::Load ( "chords:\n  begin: bgn\n" ),
                                                    keyTable,
                                                    hemiola ) );
    EXPECT_EQ ( hemiola.timeThreshold(), std::chrono::milliseconds ( 175 ) );

    EXPECT_FALSE ( hemiola::applyReloadedSettings (
        YAML::Load ( "chord_threshold_ms: fast\nchords:\n  begin: bgn\n" ),
        keyTable,
        hemiola ) );
    EXPECT_EQ ( hemiola.timeThreshold(), std::chrono::milliseconds ( 175 ) );

    EXPECT_FALSE ( hemiola::applyReloadedSettings (
        YAML::Load ( "chord_threshold_ms: 0\nchords:\n  begin: bgn\n" ),
        keyTable,
        hemiola ) );
    EXPECT_EQ ( hemiola.timeThreshold(), std::chrono::milliseconds ( 175 ) );

    EXPECT_FALSE ( hemiola::applyReloadedSettings (
        YAML::Load ( "chord_threshold_ms: 300\nchords:\n  begin: b#\n" ),
        keyTable,
        hemiola ) );
    EXPECT_EQ ( hemiola.timeThreshold(), std::chrono::milliseconds ( 175 ) );

    EXPECT_TRUE ( hemiola::applyReloadedSettings (
        YAML::Load ( "chord_threshold_ms: 250\nchords:\n  begin: bgn\n" ),
        keyTable,
        hemiola ) );
    EXPECT_EQ ( hemiola.timeThreshold(), std::chrono::milliseconds ( 250 ) );
}

TEST_F ( HemiolaTest, watcherReloadsDuringCaptureAndKeepsLastGoodOnFailure )
{
    hemiola::test::TempDir dir;
    const auto installed = dir.file ( "installed.yml" );
    const auto pi = dir.file ( "pi.yml" );
    const auto repo = dir.file ( "repo.yml" );

    auto write = [&] ( const std::string& contents ) { dir.write ( installed, contents ); };
    write ( "log_level: info\nchord_threshold_ms: 100\nchords:\n  begin: bg\n" );

    hemiola::test::ScopedResolutionPaths scopedPaths {
        { pi.string(), installed.string(), repo.string() }
    };
    hemiola::settings::resetCache();
    ASSERT_TRUE ( hemiola::settings::reload() );

    auto keyTable = std::make_shared<hemiola::KeyTable>();
    auto chords = std::make_shared<hemiola::KeyChords> ( keyTable );
    ASSERT_TRUE ( chords->buildMap ( hemiola::settings::load() ) );
    auto output = std::make_shared<TestOutputHID>();

    auto sink = std::make_shared<RecordingSink>();
    {
        hemiola::Logger logger ( sink, "trace" );
        hemiola::Hemiola hemiola (
            keyTable,
            chords,
            output,
            hemiola::chordThresholdFromSettings ( hemiola::settings::load ) );

        std::atomic<int> applies { 0 };
        hemiola::SettingsWatcher watcher (
            [&] ( const YAML::Node& node ) {
                const auto applied = hemiola::applyReloadedSettings ( node, keyTable, hemiola );
                if ( applied ) {
                    applies.fetch_add ( 1 );
                }
                return applied;
            },
            std::chrono::milliseconds ( 10 ) );

        hemiola.run();
        watcher.start();
        ASSERT_EQ ( applies.load(), 1 );
        EXPECT_EQ ( hemiola.timeThreshold(), std::chrono::milliseconds ( 100 ) );

        std::atomic<bool> done { false };
        std::thread input ( [&] {
            while ( !done.load() ) {
                hemiola.addKey ( KEY_B );
                hemiola.addKey ( KEY_G );
                hemiola.addKey ( KEY_N );
                hemiola.addKey ( KEY_SPACE );
                std::this_thread::sleep_for ( std::chrono::milliseconds ( 1 ) );
            }
        } );
        struct InputJoiner
        {
            std::atomic<bool>& done;
            std::thread& thread;
            ~InputJoiner()
            {
                done.store ( true );
                if ( thread.joinable() ) {
                    thread.join();
                }
            }
        } joiner { done, input };

        const auto waitFor = [&] ( const std::function<bool()>& predicate ) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds ( 10 );
            while ( std::chrono::steady_clock::now() < deadline ) {
                if ( predicate() ) {
                    return true;
                }
                std::this_thread::sleep_for ( std::chrono::milliseconds ( 10 ) );
            }
            return predicate();
        };

        write ( "log_level: info\nchord_threshold_ms: 150\nchords:\n  begin: bgn\n" );
        ASSERT_TRUE ( waitFor ( [&] { return applies.load() >= 2; } ) );
        EXPECT_EQ ( hemiola.timeThreshold(), std::chrono::milliseconds ( 150 ) );

        write ( "chord_threshold_ms: [unclosed\n" );
        ASSERT_TRUE ( waitFor ( [&] { return sink->contains ( "keeping previous settings" ); } ) );
        EXPECT_EQ ( applies.load(), 2 );
        EXPECT_EQ ( hemiola.timeThreshold(), std::chrono::milliseconds ( 150 ) );

        write ( "log_level: info\nchord_threshold_ms: 250\nchords:\n  begin: bgn2\n" );
        ASSERT_TRUE ( waitFor ( [&] { return applies.load() >= 3; } ) );
        EXPECT_EQ ( hemiola.timeThreshold(), std::chrono::milliseconds ( 250 ) );

        done.store ( true );
        input.join();
        watcher.stop();
        hemiola.stop();
    }
    spdlog::set_default_logger (
        std::make_shared<spdlog::logger> ( "", std::make_shared<spdlog::sinks::null_sink_mt>() ) );
}

TEST_F ( HemiolaTest, getWordWithoutSeparatorTest )
{
    EXPECT_EQ ( this->getWord ( "a" ), "a" );
    EXPECT_EQ ( this->getWord ( "" ), "" );
}

// TODO: add mock test to be sure other functionality is working like calls to
// OutputHID