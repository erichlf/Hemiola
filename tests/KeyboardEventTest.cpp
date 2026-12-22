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
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <exception>
#include <initializer_list>
#include <iostream>
#include <new>
#include <queue>
#include <string>

using namespace hemiola;

KeyReport makeReport ( uint8_t modifiers, std::initializer_list<uint8_t> keys = {} )
{
    KeyReport report {};
    report.modifiers = modifiers;
    for ( const auto key : keys ) {
        report.setKey ( key );
    }
    return report;
}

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
        EXPECT_EQ ( m_ReceivedReports.size(), m_ExpectedReports.size() );

        for ( int i = 0; i < m_ExpectedReports.size(); ++i ) {
            EXPECT_EQ ( m_ReceivedReports.front(), m_ExpectedReports.front() );
            m_ReceivedReports.pop();
            m_ExpectedReports.pop();
        }

        EXPECT_EQ ( m_ReceivedKeys.size(), m_ExpectedKeys.size() );

        for ( int i = 0; i < m_ExpectedKeys.size(); ++i ) {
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
    expected [0] = 0x05;
    expected [1 + ( 0x04 >> 3 )] = static_cast<uint8_t> ( 1u << ( 0x04 & 7 ) );
    expected [1 + ( 0x22 >> 3 )] = static_cast<uint8_t> ( 1u << ( 0x22 & 7 ) );
    expected [1 + ( 0xE7 >> 3 )] = static_cast<uint8_t> ( 1u << ( 0xE7 & 7 ) );
    EXPECT_EQ ( data, expected );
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
