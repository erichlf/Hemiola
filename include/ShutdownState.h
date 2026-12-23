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
#pragma once

#include <atomic>

static_assert ( std::atomic<int>::is_always_lock_free,
                "ShutdownState atomics must be lock-free for the signal handler" );

namespace hemiola
{
    /*!
     * @brief tracks a graceful shutdown request and whether keys have been released
     */
    class ShutdownState
    {
    public:
        enum class RequestResult
        {
            Recorded,
            ForceDefault
        };

        /*!
         * @brief record a shutdown signal
         * @param sig signal number received
         * @return ForceDefault if keys have already been released, otherwise Recorded
         * @note before markReleased(), a second request overwrites the stored signal with the
         *       latest number and still returns Recorded
         */
        RequestResult request ( int sig )
        {
            if ( m_Released.load() != 0 ) {
                return RequestResult::ForceDefault;
            }
            m_Signal.store ( sig );
            m_Requested.store ( 1 );
            return RequestResult::Recorded;
        }

        /*!
         * @brief whether a shutdown signal has been recorded
         * @return true after the first request
         */
        bool requested() const { return m_Requested.load() != 0; }

        /*!
         * @brief signal number from the latest request
         * @return signal number, or 0 before any request
         */
        int signal() const { return m_Signal.load(); }

        /*!
         * @brief mark held keys as released, which arms the forced default action
         * @note call after the release write; a later request then returns ForceDefault
         */
        void markReleased() { m_Released.store ( 1 ); }

        /*!
         * @brief whether markReleased() has been called
         * @note test-facing; production code uses the request result instead
         */
        bool released() const { return m_Released.load() != 0; }

    private:
        // The signal handler touches these, so they must stay lock-free; `int` rather than `bool`
        // because `std::atomic<bool>` is not always lock-free on the ARMv6 (Pi Zero) target.
        std::atomic<int> m_Signal { 0 };
        std::atomic<int> m_Requested { 0 };
        std::atomic<int> m_Released { 0 };
    };
}  // namespace hemiola
