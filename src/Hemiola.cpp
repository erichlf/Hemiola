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
#include "Hemiola.h"

#include "KeyReport.h"
#include "Logger.h"

#include <fmt/ranges.h>

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

using namespace hemiola;

hemiola::Hemiola::Hemiola ( std::shared_ptr<KeyTable> keyTable,
                            std::shared_ptr<KeyChords> keyChords,
                            std::shared_ptr<OutputHID> output )
    : m_Captured {}
    , m_KeyTable { std::move ( keyTable ) }
    , m_KeyChords { std::move ( keyChords ) }
    , m_Output { output }
    , m_ModSequence {}
    , m_TimeThreshold { 300 }
{}

hemiola::Hemiola::~Hemiola()
{
    stop();
}

void hemiola::Hemiola::stop()
{
    m_Stop = true;
    if ( m_TimerThread.joinable() ) {
        m_TimerThread.join();
    }
}

void hemiola::Hemiola::addKey ( const unsigned int key )
{
    LOG ( DEBUG, "KEY: {}", key );
    // key release
    if ( key == m_KeyTable->keyRelease() ) {
        return;
    }

    auto notShiftOrAltGr = [] ( const auto key ) -> bool {
        return key != KEY_RIGHTALT && key != KEY_RIGHTSHIFT && key != KEY_LEFTSHIFT;
    };

    // check if key is a modifier, if it is then check if it is a release or a press. If it is a
    // press add it to the list of modifiers in use, otherwise remove it from the modifier list.
    if ( m_KeyTable->isModifier ( key ) && notShiftOrAltGr ( key )
         && m_KeyChords->specialName ( key ).empty() ) {
        bool existed = false;
        for ( auto it = m_ModSequence.begin(); it != m_ModSequence.end(); ++it ) {
            if ( key == *it ) {
                existed = true;
                m_ModSequence.erase ( it );
                break;
            }
        }

        if ( !existed ) {
            m_ModSequence.push_back ( key );
        }

        return;
    }

    // A modifier is pressed so don't capture.
    if ( !m_ModSequence.empty() ) {
        return;
    }

    if ( key == KEY_SPACE || key == KEY_ENTER ) {
        if ( m_KeyChords->specialName ( key ).empty() ) {
            m_Captured.clear();
            return;
        }
        // If it's a special, fall through to capture
    } else if ( key == KEY_BACKSPACE ) {
        if ( m_KeyChords->specialName ( key ).empty() ) {
            deleteKey();
            return;
        }
        // If it's a special, fall through to capture
    }

    std::lock_guard<std::mutex> lock ( m_Mutex );
    m_Captured [key] = std::chrono::steady_clock::now();
}

void hemiola::Hemiola::run()
{
    // Create a thread that runs the timer loop
    m_TimerThread = std::thread ( [&] {
        auto emitKey = [&] ( const unsigned int keyCode ) {
            const auto keyHex = m_KeyTable->scanToHex ( keyCode );
            if ( keyHex == 0 ) {
                return;
            }
            KeyReport report;
            report.setKey ( keyHex );
            m_Output->write ( report );
            report.unsetKey ( keyHex );
        };

        while ( !m_Stop ) {
            std::vector<std::pair<TimePoint, unsigned int>> expired;
            {
                // Lock the mutex to access the shared data structures
                std::lock_guard<std::mutex> lock ( m_Mutex );
                if ( m_Stop ) {
                    break;
                }
                for ( const auto& [keyCode, timestamp] : m_Captured ) {
                    // Check if the time threshold has passed since the key code was added
                    if ( std::chrono::steady_clock::now() - timestamp >= m_TimeThreshold ) {
                        expired.emplace_back ( timestamp, keyCode );
                    }
                }
                std::sort ( expired.begin(), expired.end() );
                for ( const auto& [timestamp, keyCode] : expired ) {
                    m_Captured.erase ( keyCode );
                }
            }

            if ( !expired.empty() ) {
                std::string base;
                std::string specials;
                unsigned int rawLength = 0;
                std::vector<unsigned int> rawKeys;
                for ( const auto& [timestamp, keyCode] : expired ) {
                    const auto name = m_KeyChords->specialName ( keyCode );
                    const auto keyText = m_KeyTable->charKeys ( keyCode );
                    if ( name.empty() ) {
                        base += keyText;
                    } else {
                        specials += "+" + name;
                    }

                    if ( !keyText.empty() && keyText.front() != '<' ) {
                        rawLength += keyText.size();
                        rawKeys.push_back ( keyCode );
                    } else if ( keyText == "<SPACE/>" || keyText == "<ENTER/>"
                                || keyText == "<TAB/>" ) {
                        ++rawLength;
                        rawKeys.push_back ( keyCode );
                    }
                }
                const std::string chord = base + specials;
                const std::string word = m_KeyChords->getWord ( chord );

                // remove the raw chord that main already sent to the output
                for ( unsigned int i = 0; i < rawLength; ++i ) {
                    emitKey ( KEY_BACKSPACE );
                }

                if ( word == chord ) {
                    // unmatched: replay the pressed characters instead of the +name chord
                    for ( const auto keyCode : rawKeys ) {
                        emitKey ( keyCode );
                    }
                } else {
                    // loop over word and send it to output
                    for ( const auto& charKey : word ) {
                        emitKey ( m_KeyTable->getKeyCode ( std::string ( 1, charKey ) ) );
                    }
                }
            }

            // Sleep for a short time before checking the timestamps again
            std::this_thread::sleep_for ( std::chrono::milliseconds ( 10 ) );
        }
    } );
}

void hemiola::Hemiola::deleteKey()
{
    // we should delete the most recent key that is not a modifier
    unsigned int deleteKey = KEY_RESERVED;
    TimePoint maxTime {};
    for ( const auto& [key, value] : m_Captured ) {
        // skip ordinary modifiers, but keep configured specials in the chord
        if ( m_KeyTable->isModifier ( key ) && m_KeyChords->specialName ( key ).empty() ) {
            continue;
        }
        if ( maxTime < value ) {
            deleteKey = key;
            maxTime = value;
        }
    }

    if ( deleteKey == KEY_RESERVED ) {
        return;
    }

    m_Captured.erase ( deleteKey );

    // Clear if only modifiers and specials remain (no regular keys)
    bool onlyModifiersAndSpecials = true;
    for ( const auto& [key, value] : m_Captured ) {
        if ( !m_KeyTable->isModifier ( key ) && m_KeyChords->specialName ( key ).empty() ) {
            onlyModifiersAndSpecials = false;
            break;
        }
    }

    if ( onlyModifiersAndSpecials ) {
        m_Captured.clear();
    }
}
