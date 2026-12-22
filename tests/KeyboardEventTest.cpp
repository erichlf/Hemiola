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
#include "FakeInputHID.h"
#include "KeyReport.h"
#include "KeyboardEvents.h"
#include "Logger.h"
#include "USBHID.h"
#include "Utils.h"

#include <gtest/gtest.h>
#include <linux/input-event-codes.h>
#include <linux/input.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/null_sink.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <future>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <mutex>
#include <new>
#include <queue>
#include <string>
#include <vector>

using namespace hemiola;

namespace
{
    class RecordingSink : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        const std::vector<std::string>& messages() const { return m_Messages; }

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override
        {
            m_Messages.emplace_back ( msg.payload.data(), msg.payload.size() );
        }

        void flush_() override {}

    private:
        std::vector<std::string> m_Messages;
    };

    std::string messageBody ( const std::string& formatted )
    {
        const auto marker = formatted.find ( "] " );
        return marker == std::string::npos ? formatted : formatted.substr ( marker + 2 );
    }
}  // namespace

KeyReport makeReport ( uint8_t modifiers, std::initializer_list<uint8_t> keys = {} )
{
    KeyReport report {};
    report.setModifier ( modifiers );
    for ( const auto key : keys ) {
        report.setKey ( key );
    }
    return report;
}

// Bound for a helper thread to finish, so a regression fails the test instead of hanging.
static constexpr auto kThreadTimeout = std::chrono::seconds ( 2 );

/*!
 * @brief test class for simulating key presses
 */
class KeyboardEventTest : public ::testing::Test
{
protected:
    void SetUp() override {}

public:
    /*!
     * @brief press the given key
     * @param key the key to be pressed
     * @param report the expected result
     * @param valid flag indicating if keypress is a valid keypress
     * @post the simulated key press and the expected result are saved to test data
     */
    void press ( const unsigned short code, const KeyReport& report, bool valid = true )
    {
        keyEvent ( code, report, true, valid );
    }

    /*!
     * @brief release the given key
     * @param key the key to be released
     * @param report the expected result
     * @param valid flag indicating if keypress is a valid keypress
     * @post the simulated key release and the expected result are saved to test data
     */
    void release ( const unsigned short code, const KeyReport& report, bool valid = true )
    {
        keyEvent ( code, report, false );
    }

    /*!
     * @brief run the simulated key presses
     * @post simulated key press data is received
     */
    void run()
    {
        auto device = std::make_shared<FakeInputHID>();
        device->setData ( m_Data );
        device->setDisconnect ( true );

        auto keyTable = std::make_shared<KeyTable>();

        KeyboardEvents keys ( keyTable, device );
        // all data should be passed to output initially
        auto onEvent = [this] ( KeyReport report, unsigned int key ) {
            m_ReceivedReports.push ( report );
            m_ReceivedKeys.push ( key );
        };

        // the exception that will be thrown by keys
        auto onError = [this] ( std::exception_ptr exc ) { m_Except = exc; };

        // normally this would be run in its own thread
        keys.capture ( onEvent, onError );
    }

    /*!
     * @brief check that the correct exception was received at the end of our simulation
     */
    inline void checkException()
    {
        if ( m_Except != nullptr ) {
            try {
                std::rethrow_exception ( m_Except );
            } catch ( const IoException& ex ) {
                EXPECT_EQ ( ex.what(), std::string ( "No more data to read." ) );
                EXPECT_EQ ( ex.code(), 42 );
            } catch ( ... ) {
                FAIL() << "Expected an IoException but got something else.";
            }
        } else {
            FAIL() << "Expected an Exception but didn't get one.";
        }
    }

    /*!
     * @brief check if the simulated key presses and the expected results agree
     */
    inline void checkData()
    {
        ASSERT_EQ ( m_ReceivedReports.size(), m_ExpectedReports.size() );

        const auto reportCount = m_ExpectedReports.size();
        for ( std::size_t i = 0; i < reportCount; ++i ) {
            EXPECT_EQ ( m_ReceivedReports.front(), m_ExpectedReports.front() );
            m_ReceivedReports.pop();
            m_ExpectedReports.pop();
        }

        ASSERT_EQ ( m_ReceivedKeys.size(), m_ExpectedKeys.size() );

        const auto keyCount = m_ExpectedKeys.size();
        for ( std::size_t i = 0; i < keyCount; ++i ) {
            EXPECT_EQ ( m_ReceivedKeys.front(), m_ExpectedKeys.front() );
            m_ReceivedKeys.pop();
            m_ExpectedKeys.pop();
        }
    }

private:
    /*!
     * @brief press/realse the given key
     * @param key the key to be pressed
     * @param report the expected result
     * @param press flag indicating if this is a key press (true) or a release (false)
     * @param valid flag indicating if keypress is a valid keypress
     * @post the simulated key press and the expected result are saved to test data
     */
    void keyEvent ( const unsigned short code,
                    const KeyReport& report,
                    bool press,
                    bool valid = true )
    {
        auto type_event = press ? EV_MAKE : EV_BREAK;
        addData ( input_event { .type = EV_KEY, .code = code, .value = type_event },
                  report,
                  valid );
    }

    /*!
     * @brief add data a key press to the test data
     * @param event the key press to simulate
     * @param report the expected result
     * @param valid flag indicating if keypress is a valid keypress
     * @post the simulated key press/release and the expected result are saved to test data
     */
    void addData ( input_event event, KeyReport report, bool valid = true )
    {
        m_Data.push ( event );
        m_ExpectedReports.push ( report );
        m_ExpectedKeys.push ( valid ? event.code : 0u );
    }

    /*!
     * @brief the expected key report from simulated key presses
     */
    std::queue<KeyReport> m_ExpectedReports;
    /*!
     * @brief the received key report from simulated key presses
     */
    std::queue<KeyReport> m_ReceivedReports;
    /*!
     * @brief the expected keys from simulated key presses
     */
    std::queue<unsigned int> m_ExpectedKeys;
    /*!
     * @brief the expected keys from simulated key presses
     */
    std::queue<unsigned int> m_ReceivedKeys;
    /*!
     * @brief any exception received during the simulation
     */
    std::exception_ptr m_Except;
    /*!
     * @brief key presses to be simulated
     */
    std::queue<input_event> m_Data;
};

TEST ( KeyReportTest, BitmapSetClearAndQuery )
{
    KeyReport report {};
    report.setKey ( 0x04 );
    report.setKey ( 0x22 );
    report.setKey ( 0xE7 );
    report.setKey ( 0x04 );  // duplicate set must be idempotent

    std::array<uint8_t, 32> expected {};
    expected [0x04 >> 3] = static_cast<uint8_t> ( 1u << ( 0x04 & 7 ) );
    expected [0x22 >> 3] = static_cast<uint8_t> ( 1u << ( 0x22 & 7 ) );
    expected [0xE7 >> 3] = static_cast<uint8_t> ( 1u << ( 0xE7 & 7 ) );
    EXPECT_EQ ( report.bytes(), expected );
    EXPECT_TRUE ( report.isKeySet ( 0x04 ) );
    EXPECT_TRUE ( report.isKeySet ( 0x22 ) );
    EXPECT_TRUE ( report.isKeySet ( 0xE7 ) );
    EXPECT_FALSE ( report.isKeySet ( 0x05 ) );

    report.unsetKey ( 0x22 );
    report.unsetKey ( 0x22 );  // clearing an unset bit must be idempotent
    expected [0x22 >> 3] = 0;
    EXPECT_EQ ( report.bytes(), expected );
    EXPECT_FALSE ( report.isKeySet ( 0x22 ) );
    EXPECT_TRUE ( report.isKeySet ( 0x04 ) );
    EXPECT_TRUE ( report.isKeySet ( 0xE7 ) );
}

TEST ( KeyReportTest, SameByteUsagesStayIndependent )
{
    KeyReport report {};
    report.setKey ( 0x04 );
    report.setKey ( 0x06 );
    EXPECT_TRUE ( report.isKeySet ( 0x04 ) );
    EXPECT_TRUE ( report.isKeySet ( 0x06 ) );
    EXPECT_EQ ( report.bytes() [0], 0x50 );

    report.unsetKey ( 0x04 );
    EXPECT_FALSE ( report.isKeySet ( 0x04 ) );
    EXPECT_TRUE ( report.isKeySet ( 0x06 ) );
    EXPECT_EQ ( report.bytes() [0], 0x40 );
}

TEST ( KeyReportTest, ModifiersMirrorIntoBitmap )
{
    KeyReport report {};
    report.setModifier ( 0x05 );
    EXPECT_EQ ( report.modifiers(), 0x05 );
    EXPECT_TRUE ( report.isKeySet ( 0xE0 ) );
    EXPECT_FALSE ( report.isKeySet ( 0xE1 ) );
    EXPECT_TRUE ( report.isKeySet ( 0xE2 ) );
    EXPECT_EQ ( report.bytes() [0xE0 >> 3], 0x05 );

    report.unsetModifier ( 0x01 );
    EXPECT_EQ ( report.modifiers(), 0x04 );
    EXPECT_FALSE ( report.isKeySet ( 0xE0 ) );
    EXPECT_TRUE ( report.isKeySet ( 0xE2 ) );

    report.setKey ( 0xE7 );
    EXPECT_EQ ( report.modifiers(), 0x84 );
    EXPECT_TRUE ( report.isKeySet ( 0xE7 ) );
    report.unsetKey ( 0xE7 );
    EXPECT_EQ ( report.modifiers(), 0x04 );
    EXPECT_FALSE ( report.isKeySet ( 0xE7 ) );
}

TEST ( KeyReportTest, Equality )
{
    KeyReport a {};
    KeyReport b {};
    EXPECT_EQ ( a, b );

    a.setKey ( 0x04 );
    EXPECT_FALSE ( a == b );

    b.setKey ( 0x04 );
    EXPECT_EQ ( a, b );

    a.setModifier ( 0x02 );
    EXPECT_FALSE ( a == b );

    b.setModifier ( 0x02 );
    EXPECT_EQ ( a, b );

    a.unsetKey ( 0x04 );
    b.setKey ( 0x05 );
    EXPECT_FALSE ( a == b );
}

TEST ( KeyReportTest, DefaultConstructedSerializesToZeros )
{
    alignas ( KeyReport ) unsigned char storage [sizeof ( KeyReport )];
    std::fill ( std::begin ( storage ), std::end ( storage ), 0xFF );
    auto* report = new ( storage ) KeyReport;

    const std::array<uint8_t, 33> expected {};
    const auto data = USBHID::serialize ( *report );
    report->~KeyReport();

    EXPECT_EQ ( data, expected );
}

TEST ( KeyReportTest, SerializeReport )
{
    KeyReport report {};
    report.setModifier ( 0x05 );
    report.setKey ( 0x04 );
    report.setKey ( 0x22 );
    report.setKey ( 0xE7 );

    const auto data = USBHID::serialize ( report );
    ASSERT_EQ ( data.size(), 33u );

    std::array<uint8_t, 33> expected {};
    expected [0] = 0x85;
    expected [1 + ( 0x04 >> 3 )] |= static_cast<uint8_t> ( 1u << ( 0x04 & 7 ) );
    expected [1 + ( 0x22 >> 3 )] |= static_cast<uint8_t> ( 1u << ( 0x22 & 7 ) );
    expected [1 + ( 0xE0 >> 3 )] |= static_cast<uint8_t> ( 1u << ( 0xE0 & 7 ) );
    expected [1 + ( 0xE2 >> 3 )] |= static_cast<uint8_t> ( 1u << ( 0xE2 & 7 ) );
    expected [1 + ( 0xE7 >> 3 )] |= static_cast<uint8_t> ( 1u << ( 0xE7 & 7 ) );
    EXPECT_EQ ( data, expected );
}

TEST_F ( KeyboardEventTest, StopStopsCaptureWithoutError )
{
    auto device = std::make_shared<FakeInputHID>();
    auto keyTable = std::make_shared<KeyTable>();
    KeyboardEvents keys ( keyTable, device );

    std::exception_ptr error;
    int events = 0;
    auto onEvent = [&events] ( KeyReport, unsigned int ) { ++events; };
    auto onError = [&error] ( std::exception_ptr exc ) { error = exc; };

    auto capture = std::async ( std::launch::async, [&] { keys.capture ( onEvent, onError ); } );

    keys.stop();

    ASSERT_EQ ( capture.wait_for ( kThreadTimeout ), std::future_status::ready );
    capture.get();
    EXPECT_EQ ( error, nullptr );
    EXPECT_EQ ( events, 0 );
}

TEST_F ( KeyboardEventTest, StopInOnEventEndsCaptureWithoutError )
{
    auto device = std::make_shared<FakeInputHID>();
    std::queue<input_event> data;
    data.push ( input_event { .type = EV_KEY, .code = KEY_5, .value = EV_MAKE } );
    data.push ( input_event { .type = EV_KEY, .code = KEY_M, .value = EV_MAKE } );
    device->setData ( data );

    auto keyTable = std::make_shared<KeyTable>();
    KeyboardEvents keys ( keyTable, device );

    unsigned int events = 0;
    bool errored = false;
    auto onEvent = [&events, &keys] ( KeyReport, unsigned int ) {
        ++events;
        keys.stop();
    };
    auto onError = [&errored] ( std::exception_ptr ) { errored = true; };

    keys.capture ( onEvent, onError );

    EXPECT_EQ ( events, 1u );
    EXPECT_FALSE ( errored );
}

TEST_F ( KeyboardEventTest, StopDuringReadDropsReturnedEvent )
{
    class BlockingInputHID : public hemiola::InputHID
    {
    public:
        void open() override {}
        void close() override {}

        bool read ( input_event& event ) override
        {
            std::unique_lock<std::mutex> lock ( m_Mutex );
            m_ReadStarted = true;
            m_Cv.notify_all();
            m_Cv.wait ( lock, [this] { return m_Release; } );
            event = input_event { .type = EV_KEY, .code = KEY_A, .value = EV_MAKE };
            return true;
        }

        void waitForRead()
        {
            std::unique_lock<std::mutex> lock ( m_Mutex );
            m_Cv.wait ( lock, [this] { return m_ReadStarted; } );
        }

        void release()
        {
            std::lock_guard<std::mutex> lock ( m_Mutex );
            m_Release = true;
            m_Cv.notify_all();
        }

    private:
        std::mutex m_Mutex;
        std::condition_variable m_Cv;
        bool m_ReadStarted { false };
        bool m_Release { false };
    };

    auto device = std::make_shared<BlockingInputHID>();
    auto keyTable = std::make_shared<KeyTable>();
    KeyboardEvents keys ( keyTable, device );

    std::exception_ptr error;
    int events = 0;
    auto capture = std::async ( std::launch::async, [&] {
        keys.capture ( [&events] ( KeyReport, unsigned int ) { ++events; },
                       [&error] ( std::exception_ptr exc ) { error = exc; } );
    } );

    device->waitForRead();
    keys.stop();
    device->release();

    ASSERT_EQ ( capture.wait_for ( kThreadTimeout ), std::future_status::ready );
    capture.get();
    EXPECT_EQ ( events, 0 );
    EXPECT_EQ ( error, nullptr );
}

TEST_F ( KeyboardEventTest, DisconnectCallsOnError )
{
    this->press ( KEY_A, makeReport ( 0x00, { 0x04 } ) );
    this->release ( KEY_A, makeReport ( 0x00 ) );

    this->run();
    this->checkException();
    this->checkData();
}

TEST_F ( KeyboardEventTest, InvalidKeyCodeTest )
{
    // invalid scanCode
    this->press ( 1029, KeyReport {}, false );
    this->release ( 1029, KeyReport {}, false );

    // add the above keys to the KeyboardEvent object
    this->run();
    // an exception will be thrown at the end of an event list because it looks like a keyboard
    // disconnect
    this->checkException();
    // verify that all data was received
    this->checkData();
}

TEST_F ( KeyboardEventTest, KeyPressTest )
{
    // no modifiers
    this->press ( KEY_5, makeReport ( 0x00, { 0x22 } ) );
    this->release ( KEY_5, makeReport ( 0x00 ) );

    this->press ( KEY_M, makeReport ( 0x00, { 0x10 } ) );
    this->release ( KEY_M, makeReport ( 0x00 ) );

    this->press ( KEY_BACKSLASH, makeReport ( 0x00, { 0x31 } ) );
    this->release ( KEY_BACKSLASH, makeReport ( 0x00 ) );

    this->press ( KEY_F12, makeReport ( 0x00, { 0x45 } ) );
    this->release ( KEY_F12, makeReport ( 0x00 ) );

    // add the above keys to the KeyboardEvent object
    this->run();
    // an exception will be thrown at the end of an event list because it looks like a keyboard
    // disconnect
    this->checkException();
    // verify that all data was received
    this->checkData();
}

TEST_F ( KeyboardEventTest, ModifierTest )
{
    // ctrl + alt + c
    this->press ( KEY_LEFTALT, makeReport ( 0x04 ) );
    this->press ( KEY_RIGHTCTRL, makeReport ( 0x04 | 0x10 ) );
    this->press ( KEY_C, makeReport ( 0x04 | 0x10, { 0x06 } ) );
    this->release ( KEY_C, makeReport ( 0x04 | 0x10 ) );
    this->release ( KEY_LEFTALT, makeReport ( 0x10 ) );
    this->release ( KEY_RIGHTCTRL, makeReport ( 0x00 ) );

    // alt + a + b + c + d + e + f
    this->press ( KEY_LEFTALT, makeReport ( 0x04 ) );
    this->press ( KEY_A, makeReport ( 0x04, { 0x04 } ) );
    this->press ( KEY_B, makeReport ( 0x04, { 0x04, 0x05 } ) );
    this->press ( KEY_C, makeReport ( 0x04, { 0x04, 0x05, 0x06 } ) );
    this->press ( KEY_D, makeReport ( 0x04, { 0x04, 0x05, 0x06, 0x07 } ) );
    this->press ( KEY_E, makeReport ( 0x04, { 0x04, 0x05, 0x06, 0x07, 0x08 } ) );
    this->press ( KEY_F, makeReport ( 0x04, { 0x04, 0x05, 0x06, 0x07, 0x08, 0x09 } ) );
    // now release our keys
    this->release ( KEY_A, makeReport ( 0x04, { 0x05, 0x06, 0x07, 0x08, 0x09 } ) );
    this->release ( KEY_B, makeReport ( 0x04, { 0x06, 0x07, 0x08, 0x09 } ) );
    this->release ( KEY_C, makeReport ( 0x04, { 0x07, 0x08, 0x09 } ) );
    this->release ( KEY_D, makeReport ( 0x04, { 0x08, 0x09 } ) );
    this->release ( KEY_E, makeReport ( 0x04, { 0x09 } ) );
    this->release ( KEY_F, makeReport ( 0x04 ) );
    this->release ( KEY_LEFTALT, makeReport ( 0x00 ) );

    // shift + z
    this->press ( KEY_LEFTSHIFT, makeReport ( 0x02 ) );
    this->press ( KEY_Z, makeReport ( 0x02, { 0x1d } ) );
    this->release ( KEY_Z, makeReport ( 0x02 ) );

    // shift + a
    this->press ( KEY_A, makeReport ( 0x02, { 0x04 } ) );
    this->release ( KEY_A, makeReport ( 0x02 ) );
    this->release ( KEY_LEFTSHIFT, makeReport ( 0x00 ) );

    // shift was pressed but then released
    this->press ( KEY_LEFTSHIFT, makeReport ( 0x02 ) );
    this->release ( KEY_LEFTSHIFT, makeReport ( 0x00 ) );

    // add the above keys to the KeyboardEvent object
    this->run();
    // an exception will be thrown at the end of an event list because it looks like a keyboard
    // disconnect
    this->checkException();
    // verify that all data was received
    this->checkData();
}

TEST_F ( KeyboardEventTest, TraceLoggingDoesNotExposeTypedKeys )
{
    std::vector<std::string> messages;
    {
        auto sink = std::make_shared<RecordingSink>();
        hemiola::Logger logger ( sink, "trace" );

        this->press ( KEY_Q, makeReport ( 0x00, { 0x14 } ) );
        this->release ( KEY_Q, makeReport ( 0x00 ) );
        this->press ( KEY_LEFTALT, makeReport ( 0x04 ) );
        this->release ( KEY_LEFTALT, makeReport ( 0x00 ) );
        this->press ( KEY_ENTER, makeReport ( 0x00, { 0x28 } ) );
        this->release ( KEY_ENTER, makeReport ( 0x00 ) );

        this->run();
        this->checkException();
        this->checkData();

        spdlog::default_logger()->flush();
        spdlog::shutdown();
        messages = sink->messages();
    }
    spdlog::set_default_logger (
        std::make_shared<spdlog::logger> ( "", std::make_shared<spdlog::sinks::null_sink_mt>() ) );

    const std::vector<std::string> forbidden {
        "MAKE key", "MAKE Modifier", "event.type", "\"q\"", "<ENTER/>", "LALT",
        "-> 16",    "-> 28",        "-> 56",      "-> 20", "-> 40",   "-> 4",
        "16",       "28",           "56",         "20",    "40",
    };
    for ( const auto& formatted : messages ) {
        const auto body = messageBody ( formatted );
        for ( const auto& text : forbidden ) {
            EXPECT_EQ ( body.find ( text ), std::string::npos )
                << "log leaked \"" << text << "\": " << formatted;
        }
    }
}

TEST_F ( KeyboardEventTest, NKROTest )
{
    // alt + a + b + c + d + e + f + g all stay set in the report
    this->press ( KEY_LEFTALT, makeReport ( 0x04 ) );
    this->press ( KEY_A, makeReport ( 0x04, { 0x04 } ) );
    this->press ( KEY_B, makeReport ( 0x04, { 0x04, 0x05 } ) );
    this->press ( KEY_C, makeReport ( 0x04, { 0x04, 0x05, 0x06 } ) );
    this->press ( KEY_D, makeReport ( 0x04, { 0x04, 0x05, 0x06, 0x07 } ) );
    this->press ( KEY_E, makeReport ( 0x04, { 0x04, 0x05, 0x06, 0x07, 0x08 } ) );
    this->press ( KEY_F, makeReport ( 0x04, { 0x04, 0x05, 0x06, 0x07, 0x08, 0x09 } ) );
    this->press ( KEY_G, makeReport ( 0x04, { 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a } ) );
    // now release our keys
    this->release ( KEY_A, makeReport ( 0x04, { 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a } ) );
    this->release ( KEY_B, makeReport ( 0x04, { 0x06, 0x07, 0x08, 0x09, 0x0a } ) );
    this->release ( KEY_C, makeReport ( 0x04, { 0x07, 0x08, 0x09, 0x0a } ) );
    this->release ( KEY_D, makeReport ( 0x04, { 0x08, 0x09, 0x0a } ) );
    this->release ( KEY_E, makeReport ( 0x04, { 0x09, 0x0a } ) );
    this->release ( KEY_F, makeReport ( 0x04, { 0x0a } ) );
    this->release ( KEY_G, makeReport ( 0x04 ) );
    this->release ( KEY_LEFTALT, makeReport ( 0x00 ) );

    // add the above keys to the KeyboardEvent object
    this->run();
    // an exception will be thrown at the end of an event list because it looks like a keyboard
    // disconnect
    this->checkException();
    // verify that all data was received
    this->checkData();
}
