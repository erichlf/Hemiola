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

void hemiola::Hemiola::setOnError ( std::function<void ( std::exception_ptr )> onError )
{
    m_OnError = std::move ( onError );
}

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

bool hemiola::Hemiola::shouldSuppress ( unsigned int key ) const
{
    if ( m_KeyChords->specialName ( key ).empty() ) {
        return false;
    }
    if ( m_KeyTable->isModifier ( key ) ) {
        return true;
    }
    const auto keyText = m_KeyTable->charKeys ( key );
    return !keyText.empty() && keyText.front() == '<';
}

void hemiola::Hemiola::handleError ( std::exception_ptr exc ) const
{
    if ( m_OnError ) {
        m_OnError ( exc );
    }
}

void hemiola::Hemiola::handleEvent ( const KeyReport& report, unsigned int key )
{
    const bool isRelease = key == m_KeyTable->keyRelease();
    bool suppress = false;
    if ( !isRelease ) {
        std::lock_guard<std::mutex> lock ( m_Mutex );
        suppress = shouldSuppress ( key );
    }

    if ( !suppress ) {
        std::lock_guard<std::mutex> outLock ( m_OutputMutex );
        try {
            m_Output->write ( report );
        } catch ( ... ) {
            handleError ( std::current_exception() );
            return;
        }
    }

    addKey ( key, report.modifiers );
}

void hemiola::Hemiola::addKey ( const unsigned int key, uint8_t modifiers )
{
    LOG ( DEBUG, "KEY: {}", key );
    // key release
    if ( key == m_KeyTable->keyRelease() ) {
        return;
    }

    std::lock_guard<std::mutex> lock ( m_Mutex );

    auto notShiftOrAltGr = [] ( const auto k ) -> bool {
        return k != KEY_RIGHTALT && k != KEY_RIGHTSHIFT && k != KEY_LEFTSHIFT;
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

    // A non-special modifier is pressed so don't capture.
    if ( !m_ModSequence.empty() && m_KeyChords->specialName ( key ).empty() ) {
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
            unsigned int deleteKeyCode = KEY_RESERVED;
            TimePoint maxTime {};
            for ( const auto& [k, value] : m_Captured ) {
                if ( m_KeyTable->isModifier ( k ) && m_KeyChords->specialName ( k ).empty() ) {
                    continue;
                }
                if ( maxTime < value.time ) {
                    deleteKeyCode = k;
                    maxTime = value.time;
                }
            }
            if ( deleteKeyCode != KEY_RESERVED ) {
                if ( m_Captured [deleteKeyCode].count > 1 ) {
                    --m_Captured [deleteKeyCode].count;
                    m_Captured [deleteKeyCode].time = std::chrono::steady_clock::now();
                } else {
                    m_Captured.erase ( deleteKeyCode );
                }
                // clear only ordinary modifiers; preserve configured specials
                bool hasRegularKey = false;
                for ( const auto& [k, value] : m_Captured ) {
                    ( void )value;
                    if ( !m_KeyTable->isModifier ( k ) && m_KeyChords->specialName ( k ).empty() ) {
                        hasRegularKey = true;
                        break;
                    }
                }
                if ( !hasRegularKey ) {
                    for ( auto it = m_Captured.begin(); it != m_Captured.end(); ) {
                        if ( m_KeyTable->isModifier ( it->first )
                             && m_KeyChords->specialName ( it->first ).empty() ) {
                            it = m_Captured.erase ( it );
                        } else {
                            ++it;
                        }
                    }
                }
            }
            return;
        }
        // If it's a special, fall through to capture
    }

    auto now = std::chrono::steady_clock::now();
    auto it = m_Captured.find ( key );
    if ( it == m_Captured.end() ) {
        m_Captured.emplace ( key, Capture { now, modifiers, 1 } );
    } else {
        it->second.time = now;
        it->second.modifiers = modifiers;
        ++it->second.count;
    }
}

void hemiola::Hemiola::emitKey ( unsigned int keyCode, uint8_t modifiers ) const
{
    const auto keyHex = m_KeyTable->scanToHex ( keyCode );
    if ( keyHex == 0 ) {
        return;
    }
    KeyReport report {};
    report.modifiers = modifiers;
    report.setKey ( keyHex );
    m_Output->write ( report );
    report = {};
    m_Output->write ( report );
}

void hemiola::Hemiola::emitBackspace() const
{
    emitKey ( KEY_BACKSPACE, 0 );
}

void hemiola::Hemiola::run()
{
    // Create a thread that runs the timer loop
    m_TimerThread = std::thread ( [&] {
        while ( !m_Stop ) {
            struct ExpiredKey
            {
                TimePoint time;
                unsigned int keyCode;
                uint8_t modifiers;
                unsigned int count;
            };
            std::vector<ExpiredKey> expired;
            bool hasNewer = false;
            {
                // Lock the mutex to access the shared data structures
                std::lock_guard<std::mutex> lock ( m_Mutex );
                if ( m_Stop ) {
                    break;
                }
                TimePoint newestExpired {};
                bool foundExpired = false;
                for ( const auto& [keyCode, cap] : m_Captured ) {
                    if ( std::chrono::steady_clock::now() - cap.time >= m_TimeThreshold ) {
                        expired.push_back ( { cap.time, keyCode, cap.modifiers, cap.count } );
                        if ( !foundExpired || newestExpired < cap.time ) {
                            newestExpired = cap.time;
                            foundExpired = true;
                        }
                    }
                }
                if ( foundExpired ) {
                    for ( const auto& [keyCode, cap] : m_Captured ) {
                        ( void )keyCode;
                        if ( cap.time > newestExpired ) {
                            hasNewer = true;
                            break;
                        }
                    }
                }
                if ( hasNewer ) {
                    expired.clear();
                } else {
                    std::sort ( expired.begin(),
                                expired.end(),
                                [] ( const auto& a, const auto& b ) { return a.time < b.time; } );
                    for ( const auto& e : expired ) {
                        m_Captured.erase ( e.keyCode );
                    }
                }
            }

            if ( !expired.empty() ) {
                std::string base;
                std::string specials;
                unsigned int rawLength = 0;
                std::vector<std::pair<unsigned int, uint8_t>> rawKeys;
                for ( const auto& e : expired ) {
                    const auto name = m_KeyChords->specialName ( e.keyCode );
                    const auto keyText = m_KeyTable->charKeys ( e.keyCode );
                    if ( name.empty() ) {
                        base += keyText;
                    } else if ( name != "special" ) {
                        specials += "+" + name;
                    }
                    // ambiguous shared special: configured special, but no stable token; omit from
                    // chord text

                    if ( !keyText.empty() && keyText.front() != '<' ) {
                        rawLength += static_cast<unsigned int> ( keyText.size() ) * e.count;
                        for ( unsigned int i = 0; i < e.count; ++i ) {
                            rawKeys.emplace_back ( e.keyCode, e.modifiers );
                        }
                    } else if ( name.empty()
                                && ( keyText == "<SPACE/>" || keyText == "<ENTER/>"
                                     || keyText == "<TAB/>" ) ) {
                        rawLength += e.count;
                        for ( unsigned int i = 0; i < e.count; ++i ) {
                            rawKeys.emplace_back ( e.keyCode, e.modifiers );
                        }
                    }
                }
                const std::string chord = base + specials;
                const std::string word = m_KeyChords->getWord ( chord );

                std::lock_guard<std::mutex> outLock ( m_OutputMutex );
                try {
                    // remove the raw chord that was already sent to the output
                    for ( unsigned int i = 0; i < rawLength; ++i ) {
                        emitBackspace();
                    }

                    if ( word == chord ) {
                        // unmatched: replay the pressed characters instead of the +name chord
                        for ( const auto& [keyCode, mods] : rawKeys ) {
                            emitKey ( keyCode, mods );
                        }
                    } else {
                        // loop over word and send it to output
                        for ( const auto& charKey : word ) {
                            emitKey ( m_KeyTable->getKeyCode ( std::string ( 1, charKey ) ), 0 );
                        }
                    }
                } catch ( ... ) {
                    handleError ( std::current_exception() );
                }
            }

            // Sleep for a short time before checking the timestamps again
            std::this_thread::sleep_for ( std::chrono::milliseconds ( 10 ) );
        }
    } );
}

void hemiola::Hemiola::deleteKey()
{
    std::lock_guard<std::mutex> lock ( m_Mutex );
    // we should delete the most recent key that is not an ordinary modifier
    unsigned int deleteKeyCode = KEY_RESERVED;
    TimePoint maxTime {};
    for ( const auto& [key, value] : m_Captured ) {
        // skip ordinary modifiers, but keep configured specials in the chord
        if ( m_KeyTable->isModifier ( key ) && m_KeyChords->specialName ( key ).empty() ) {
            continue;
        }
        if ( maxTime < value.time ) {
            deleteKeyCode = key;
            maxTime = value.time;
        }
    }

    if ( deleteKeyCode == KEY_RESERVED ) {
        return;
    }

    if ( m_Captured [deleteKeyCode].count > 1 ) {
        --m_Captured [deleteKeyCode].count;
        m_Captured [deleteKeyCode].time = std::chrono::steady_clock::now();
    } else {
        m_Captured.erase ( deleteKeyCode );
    }

    // clear only ordinary modifiers; preserve configured specials
    bool hasRegularKey = false;
    for ( const auto& [key, value] : m_Captured ) {
        ( void )value;
        if ( !m_KeyTable->isModifier ( key ) && m_KeyChords->specialName ( key ).empty() ) {
            hasRegularKey = true;
            break;
        }
    }
    if ( !hasRegularKey ) {
        for ( auto it = m_Captured.begin(); it != m_Captured.end(); ) {
            if ( m_KeyTable->isModifier ( it->first )
                 && m_KeyChords->specialName ( it->first ).empty() ) {
                it = m_Captured.erase ( it );
            } else {
                ++it;
            }
        }
    }
}
