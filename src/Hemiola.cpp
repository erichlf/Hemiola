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

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

using namespace hemiola;

static bool isShiftOrAltGr ( unsigned int key )
{
    return key == KEY_RIGHTALT || key == KEY_RIGHTSHIFT || key == KEY_LEFTSHIFT;
}

static bool eraseModSequence ( std::vector<unsigned int>& modSequence, unsigned int key )
{
    const auto it = std::find ( modSequence.begin(), modSequence.end(), key );
    if ( it == modSequence.end() ) {
        return false;
    }
    modSequence.erase ( it );
    return true;
}

hemiola::Hemiola::Hemiola ( std::shared_ptr<KeyTable> keyTable,
                            std::shared_ptr<KeyChords> keyChords,
                            std::shared_ptr<OutputHID> output,
                            std::chrono::milliseconds timeThreshold,
                            std::function<void ( std::exception_ptr )> onError )
    : m_Captured {}
    , m_KeyTable { std::move ( keyTable ) }
    , m_KeyChords { std::move ( keyChords ) }
    , m_Output { output }
    , m_ModSequence {}
    , m_TimeThreshold { timeThreshold }
    , m_OnError { std::move ( onError ) }
{}

hemiola::Hemiola::~Hemiola()
{
    stop();
}

void hemiola::Hemiola::swapSettings ( std::chrono::milliseconds timeThreshold,
                                      std::shared_ptr<KeyChords> keyChords )
{
    std::lock_guard<std::mutex> lock ( m_Mutex );
    m_TimeThreshold = timeThreshold;
    m_KeyChords = std::move ( keyChords );
}

void hemiola::Hemiola::stop()
{
    m_Stop.store ( true );
    if ( m_TimerThread.joinable() && m_TimerThread.get_id() != std::this_thread::get_id() ) {
        m_TimerThread.join();
    }
}

bool hemiola::Hemiola::isRelease ( const KeyReport& report, unsigned int key ) const
{
    if ( m_KeyTable->isModifier ( key ) ) {
        const auto mod = m_KeyTable->modToHex ( key );
        return mod != 0 && ( report.modifiers() & mod ) == 0;
    }
    const auto hex = m_KeyTable->scanToHex ( key );
    if ( hex == 0 ) {
        return false;
    }
    return !report.isKeySet ( hex );
}

bool hemiola::Hemiola::shouldSuppress ( unsigned int key ) const
{
    if ( !m_KeyChords->isSpecial ( key ) ) {
        return false;
    }
    if ( m_KeyTable->isModifier ( key ) ) {
        return true;
    }
    const auto keyText = m_KeyTable->charKeys ( key );
    return !keyText.empty() && keyText.front() == '<';
}

uint8_t hemiola::Hemiola::suppressedModifierMask() const
{
    uint8_t mask = 0;
    for ( const auto& [key, capture] : m_Captured ) {
        ( void )capture;
        if ( m_KeyTable->isModifier ( key ) && m_KeyChords->isSpecial ( key ) ) {
            mask |= m_KeyTable->modToHex ( key );
        }
    }
    return mask;
}

void hemiola::Hemiola::handleError ( std::exception_ptr exc ) const
{
    if ( m_OnError ) {
        try {
            m_OnError ( exc );
        } catch ( ... ) {
        }
    }
}

void hemiola::Hemiola::addRelease ( unsigned int key )
{
    if ( m_KeyTable->isModifier ( key ) && !isShiftOrAltGr ( key )
         && !m_KeyChords->isSpecial ( key ) ) {
        eraseModSequence ( m_ModSequence, key );
    }
}

void hemiola::Hemiola::deleteMostRecent()
{
    unsigned int deleteKeyCode = KEY_RESERVED;
    TimePoint maxTime {};
    for ( const auto& [k, value] : m_Captured ) {
        if ( m_KeyTable->isModifier ( k ) && !m_KeyChords->isSpecial ( k ) ) {
            continue;
        }
        if ( maxTime < value.time ) {
            deleteKeyCode = k;
            maxTime = value.time;
        }
    }
    if ( deleteKeyCode == KEY_RESERVED ) {
        return;
    }

    auto it = m_Captured.find ( deleteKeyCode );
    if ( it == m_Captured.end() ) {
        return;
    }
    if ( it->second.count > 1 ) {
        --it->second.count;
        it->second.time = std::chrono::steady_clock::now();
    } else {
        m_Captured.erase ( it );
    }

    bool hasRegularKey = false;
    for ( const auto& [k, value] : m_Captured ) {
        ( void )value;
        if ( !m_KeyTable->isModifier ( k ) && !m_KeyChords->isSpecial ( k ) ) {
            hasRegularKey = true;
            break;
        }
    }
    if ( !hasRegularKey ) {
        for ( auto it = m_Captured.begin(); it != m_Captured.end(); ) {
            if ( m_KeyTable->isModifier ( it->first ) && !m_KeyChords->isSpecial ( it->first ) ) {
                it = m_Captured.erase ( it );
            } else {
                ++it;
            }
        }
    }
}

void hemiola::Hemiola::captureKey ( unsigned int key, uint8_t modifiers )
{
    if ( m_KeyTable->isModifier ( key ) && !isShiftOrAltGr ( key )
         && !m_KeyChords->isSpecial ( key ) ) {
        if ( !eraseModSequence ( m_ModSequence, key ) ) {
            m_ModSequence.push_back ( key );
        }
        return;
    }

    // A non-special modifier is active, so do not capture ordinary keys.
    if ( !m_ModSequence.empty() && !m_KeyChords->isSpecial ( key ) ) {
        return;
    }

    if ( key == KEY_SPACE || key == KEY_ENTER ) {
        if ( !m_KeyChords->isSpecial ( key ) ) {
            m_Captured.clear();
            return;
        }
    } else if ( key == KEY_BACKSPACE ) {
        if ( !m_KeyChords->isSpecial ( key ) ) {
            deleteMostRecent();
            return;
        }
    }

    const auto now = std::chrono::steady_clock::now();
    auto it = m_Captured.find ( key );
    if ( it == m_Captured.end() ) {
        m_Captured.emplace ( key, Capture { now, modifiers, 1 } );
    } else {
        it->second.time = now;
        it->second.modifiers = modifiers;
        ++it->second.count;
    }
}

void hemiola::Hemiola::handleEvent ( const KeyReport& report, unsigned int key )
{
    // EV_SYN, EV_MSC and repeats carry the already-written cumulative report.
    if ( key == m_KeyTable->keyRelease() ) {
        return;
    }

    const bool release = isRelease ( report, key );

    // Lock order: m_OutputMutex then m_Mutex when both are needed.
    std::unique_lock<std::mutex> outLock ( m_OutputMutex );
    std::unique_lock<std::mutex> lock ( m_Mutex );

    uint8_t mask = suppressedModifierMask();
    bool suppress = false;
    if ( !release ) {
        suppress = shouldSuppress ( key );
        if ( suppress && m_KeyTable->isModifier ( key ) ) {
            mask |= m_KeyTable->modToHex ( key );
        }
    } else {
        suppress = m_KeyTable->isModifier ( key ) && m_KeyChords->isSpecial ( key )
                   && m_Captured.count ( key ) != 0;
    }

    KeyReport out = report;
    out.unsetModifier ( mask );

    std::exception_ptr writeError;
    if ( !suppress ) {
        try {
            m_Output->write ( out );
        } catch ( ... ) {
            writeError = std::current_exception();
        }
    }
    if ( writeError ) {
        // release locks before callback
        lock.unlock();
        outLock.unlock();
        handleError ( writeError );
        return;
    }

    if ( release ) {
        addRelease ( key );
        return;
    }

    captureKey ( key, out.modifiers() );
}

void hemiola::Hemiola::addKey ( const unsigned int key, uint8_t modifiers )
{
    if ( key == m_KeyTable->keyRelease() ) {
        return;
    }

    std::lock_guard<std::mutex> lock ( m_Mutex );
    captureKey ( key, modifiers );
}

void hemiola::Hemiola::emitKey ( unsigned int keyCode, uint8_t modifiers ) const
{
    const auto keyHex = m_KeyTable->scanToHex ( keyCode );
    if ( keyHex == 0 ) {
        return;
    }
    KeyReport report {};
    report.setModifier ( modifiers );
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
    m_TimerThread = std::thread ( [&] {
        try {
            while ( !m_Stop.load() ) {
                struct ExpiredKey
                {
                    TimePoint time;
                    unsigned int keyCode;
                    uint8_t modifiers;
                    unsigned int count;
                };
                std::vector<ExpiredKey> expired;
                std::exception_ptr error;

                {
                    // Lock order: m_OutputMutex then m_Mutex when both are needed.
                    std::lock_guard<std::mutex> outLock ( m_OutputMutex );
                    std::lock_guard<std::mutex> lock ( m_Mutex );
                    if ( m_Stop.load() ) {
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

                    bool hasNewer = false;
                    if ( foundExpired ) {
                        for ( const auto& [keyCode, cap] : m_Captured ) {
                            ( void )keyCode;
                            if ( cap.time > newestExpired ) {
                                hasNewer = true;
                                break;
                            }
                        }
                    }

                    if ( !expired.empty() && !hasNewer ) {
                        std::sort (
                            expired.begin(),
                            expired.end(),
                            [] ( const auto& a, const auto& b ) { return a.time < b.time; } );

                        std::string base;
                        std::string specials;
                        unsigned int backspaceCount = 0;
                        std::vector<std::pair<unsigned int, uint8_t>> suppressedKeys;
                        for ( const auto& e : expired ) {
                            const auto name = m_KeyChords->specialName ( e.keyCode );
                            const auto keyText = m_KeyTable->charKeys ( e.keyCode );
                            if ( name.empty() ) {
                                base += keyText;
                            } else {
                                // Pressed encoding uses the first configured name for shared keys.
                                specials += "+" + name;
                            }

                            // Erase only printable keys and non-special space/enter/tab that the
                            // host saw, emitting backspaces only on word != chord. Replay only
                            // suppressed control specials, which the host never saw; other <...>
                            // tokens and modifiers are neither counted nor replayed.
                            const bool printable = !keyText.empty() && keyText.front() != '<';
                            const bool rawControl = keyText == "<SPACE/>" || keyText == "<ENTER/>"
                                                    || keyText == "<TAB/>";
                            const bool suppressedControlSpecial
                                = !name.empty() && !keyText.empty() && keyText.front() == '<';
                            if ( printable || ( rawControl && name.empty() ) ) {
                                const unsigned int unit
                                    = printable ? static_cast<unsigned int> ( keyText.size() ) : 1u;
                                backspaceCount += unit * e.count;
                            }
                            if ( suppressedControlSpecial ) {
                                for ( unsigned int i = 0; i < e.count; ++i ) {
                                    suppressedKeys.emplace_back ( e.keyCode, e.modifiers );
                                }
                            }
                        }

                        for ( const auto& e : expired ) {
                            m_Captured.erase ( e.keyCode );
                        }

                        const std::string chord = base + specials;
                        const std::string word = m_KeyChords->getWord ( chord );
                        try {
                            if ( word == chord ) {
                                for ( const auto& [keyCode, mods] : suppressedKeys ) {
                                    emitKey ( keyCode, mods );
                                }
                            } else {
                                for ( unsigned int i = 0; i < backspaceCount; ++i ) {
                                    emitBackspace();
                                }
                                for ( const auto& charKey : word ) {
                                    emitKey ( m_KeyTable->getKeyCode ( std::string ( 1, charKey ) ),
                                              0 );
                                }
                            }
                        } catch ( ... ) {
                            error = std::current_exception();
                        }
                    }
                }

                if ( error ) {
                    LOG ( ERROR, "Exception caught in timer thread" );
                    m_Stop.store ( true );
                    handleError ( error );
                    break;
                }

                std::this_thread::sleep_for ( std::chrono::milliseconds ( 10 ) );
            }
        } catch ( ... ) {
            LOG ( ERROR, "Exception caught in timer thread" );
            m_Stop.store ( true );
            handleError ( std::current_exception() );
        }
    } );
}

void hemiola::Hemiola::deleteKey()
{
    std::lock_guard<std::mutex> lock ( m_Mutex );
    deleteMostRecent();
}
