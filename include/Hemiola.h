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
#include "OutputHID.h"
#include "Settings.h"

#include <atomic>
#include <chrono>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hemiola
{
    /*!
     * @brief class which process characters and determines the intended word
     */
    class Hemiola
    {
    public:
        using TimePoint = std::chrono::steady_clock::time_point;

        /*!
         * @brief Construct a Hemiola with key table, chords, output device, threshold and error
         *        callback.
         * @param keyTable key table describing character representations
         * @param keyChords map between chords and words
         * @param output device to output keys to
         * @param timeThreshold chord expiry threshold in milliseconds
         * @param onError callback for output/timer errors
         * @note Invoked from the capture thread and the timer thread, so it must be safe to call
         *       concurrently. The callback and everything it captures must outlive this Hemiola;
         *       exceptions from it are swallowed.
         */
        Hemiola ( std::shared_ptr<KeyTable> keyTable,
                  std::shared_ptr<KeyChords> keyChords,
                  std::shared_ptr<OutputHID> output,
                  std::chrono::milliseconds timeThreshold = kDefaultChordThreshold,
                  std::function<void ( std::exception_ptr )> onError = {} );
        Hemiola ( const Hemiola& ) = delete;
        Hemiola ( Hemiola&& ) = delete;
        Hemiola& operator= ( const Hemiola& ) = delete;
        Hemiola& operator= ( Hemiola&& ) = delete;
        ~Hemiola();

        /*!
         * @brief add the key press to the captured string
         * @param key representation of key press
         * @post if key presses occur in succession in less than the given threshold the captured
         * keys are converted to a word and out put to the output device
         */
        void addKey ( const unsigned int key, uint8_t modifiers = 0 );

        /*!
         * @brief Handle an input event: forward to output unless suppressed, then capture.
         * @param report report to forward to output
         * @param key representation of key press
         */
        void handleEvent ( const KeyReport& report, unsigned int key );

        /*!
         * @brief State of one captured key code.
         */
        struct Capture
        {
            TimePoint time;      //!< time of the most recent press
            uint8_t modifiers;   //!< modifier bits forwarded with that press
            unsigned int count;  //!< number of presses still pending
        };

        /*!
         * @brief Return currently captured keys and their capture state.
         * @note Intended for tests; callers must not race the input/timer threads.
         */
        const std::unordered_map<unsigned int, Capture>& captured() const { return m_Captured; };

        /*!
         * @brief Return the chord expiry threshold.
         * @note Intended for tests.
         */
        std::chrono::milliseconds timeThreshold() const
        {
            std::lock_guard<std::mutex> lock ( m_Mutex );
            return m_TimeThreshold;
        }

        /*!
         * @brief Function which runs the timer and grabs keychords
         */
        void run();

        /*!
         * @brief stop the timer thread and wait for it to exit
         * @post no output is written after this returns
         * @note safe to call from the error callback; never joins the current thread
         */
        void stop();

        /*!
         * @brief Atomically replace the chord threshold and chord map
         */
        void swapSettings ( std::chrono::milliseconds timeThreshold,
                            std::shared_ptr<KeyChords> keyChords );

    private:
        /*!
         * @brief Remove the most recent key in m_Captured, including any surrounding modifiers
         * @post most recent key and ordinary modifiers are removed; configured specials stay
         */
        void deleteKey();

        /*!
         * @brief True when report/key describes a key release rather than a press
         */
        bool isRelease ( const KeyReport& report, unsigned int key ) const;

        /*!
         * @brief True when a configured special must not be forwarded to the host
         */
        bool shouldSuppress ( unsigned int key ) const;

        /*!
         * @brief Modifier bits currently held by captured specials
         */
        uint8_t suppressedModifierMask() const;

        /*!
         * @brief Apply a release to modifier tracking without capturing it as a press
         */
        void addRelease ( unsigned int key );

        /*!
         * @brief Backspace helper; caller must hold m_Mutex
         */
        void deleteMostRecent();

        /*!
         * @brief Capture a press; caller must hold m_Mutex
         */
        void captureKey ( unsigned int key, uint8_t modifiers );

        /*!
         * @brief Write a press and its zero-modifier release to the output
         */
        void emitKey ( unsigned int keyCode, uint8_t modifiers = 0 ) const;

        /*!
         * @brief Write a synthetic backspace
         */
        void emitBackspace() const;

        /*!
         * @brief Invoke the error callback with exceptions swallowed
         */
        void handleError ( std::exception_ptr exc ) const;

        /*!
         * @brief the currently captured text
         */
        std::unordered_map<unsigned int, Capture> m_Captured;

        /*!
         * @brief key table describing character representations
         */
        std::shared_ptr<KeyTable> m_KeyTable;

        /*!
         * @brief map between chords and words
         */
        std::shared_ptr<KeyChords> m_KeyChords;

        /*!
         * @brief device to out put keys to
         */
        std::shared_ptr<OutputHID> m_Output;

        /*!
         * @brief Sequence of modifiers received.
         */
        std::vector<unsigned int> m_ModSequence;

        // Time threshold for outputting the key codes
        std::chrono::milliseconds m_TimeThreshold;

        // Callback reported when the timer thread fails
        std::function<void ( std::exception_ptr )> m_OnError;

        // Flag indicating the timer thread should stop
        std::atomic<bool> m_Stop { false };

        // Thread that runs the timer loop
        std::thread m_TimerThread;

        // Mutex to protect access to the shared data structures
        mutable std::mutex m_Mutex;
        // Lock order is m_OutputMutex then m_Mutex wherever both are held.
        std::mutex m_OutputMutex;
    };

}
