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

#include "Exceptions.h"
#include "KeyMapLoader.h"
#include "KeyTable.h"
#include "Keyboard.h"
#include "KeyboardEvents.h"
#include "Logger.h"
#include "Settings.h"
#include "USBHID.h"
#include "Utils.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <exception>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

std::condition_variable cv;
std::mutex mutex;

// setup logging here so that the logger works in try catch block
auto logger = hemiola::Logger();

static void shutdownHandler ( int /*sig*/ )
{
    hemiola::stopRequested = 1;
}

static void signalHandler ( int sig )
{
    // Uninstall this handler, to avoid the possibility of an infinite regress
    signal ( SIGSEGV, SIG_DFL );
    signal ( SIGBUS, SIG_DFL );
    signal ( SIGILL, SIG_DFL );
    signal ( SIGABRT, SIG_DFL );
    signal ( SIGFPE, SIG_DFL );

    LOG ( ERROR, "Caught signal: {}", sig );
    spdlog::dump_backtrace();
    abort();
}

int main()
try {
    signal ( SIGSEGV, signalHandler );
    signal ( SIGBUS, signalHandler );
    signal ( SIGILL, signalHandler );
    signal ( SIGABRT, signalHandler );
    signal ( SIGFPE, signalHandler );

    struct sigaction stopAction = {};
    stopAction.sa_handler = shutdownHandler;
    sigemptyset ( &stopAction.sa_mask );
    sigaction ( SIGTERM, &stopAction, nullptr );
    sigaction ( SIGINT, &stopAction, nullptr );

    using namespace hemiola;
    std::unique_lock lock ( mutex );

    auto input = std::make_shared<Keyboard>();
    const auto keyMap = discoverKeyMap();
    auto keys = keyMap ? std::make_shared<KeyTable> ( *keyMap ) : std::make_shared<KeyTable>();
    auto chords = std::make_shared<KeyChords> ( keys );

    // build the chord map before creating the output device so a bad config
    // fails without USBHID's destructor writing a release report
    chords->buildMap();

    // open devices so they can be used
    input->open();
    auto output = std::make_shared<USBHID>();
    output->open();

    // Keep callback-captured state alive until hemiola is destroyed.
    std::exception_ptr e;
    std::atomic<bool> captureDone { false };
    std::mutex errMutex;
    Hemiola hemiola (
        keys, chords, output, chordThresholdFromSettings ( settings::load ) );

    KeyboardEvents eventHandler ( keys, input );

    auto onError = [&e, &errMutex, &captureDone] ( std::exception_ptr exc ) {
        {
            std::lock_guard<std::mutex> l ( errMutex );
            if ( !e ) {
                e = exc;
            }
        }
        hemiola::stopRequested = 1;  // unblock the capture thread's read loop
        captureDone = true;
        cv.notify_all();
    };
    hemiola.setOnError ( onError );
    hemiola.run();

    auto onEvent = [&hemiola] ( KeyReport report, unsigned int keyRep ) {
        LOG ( DEBUG, keyRep );
        hemiola.handleEvent ( report, keyRep );
    };

    auto captureThread = std::thread ( [&eventHandler, &onEvent, &onError, &captureDone] {
        eventHandler.capture ( std::ref ( onEvent ), std::ref ( onError ) );
        captureDone = true;
        cv.notify_all();
    } );

    // run until a stop signal is caught or the capture thread exits
    while ( !hemiola::stopRequested && !captureDone.load() ) {
        cv.wait_for ( lock, std::chrono::milliseconds ( 100 ) );
    }

    // stop the timer before joining capture so it cannot emit after shutdown
    hemiola.stop();
    captureThread.join();

    if ( e != nullptr ) {
        std::rethrow_exception ( e );
    }

    return EXIT_SUCCESS;
} catch ( const hemiola::CodedException& exc ) {
    LOG ( ERROR, "Exception caught: {}, {}", exc.what(), exc.code() );
    spdlog::dump_backtrace();
    return EXIT_FAILURE;
} catch ( const std::exception& exc ) {
    LOG ( ERROR, "Exception caught: {}", exc.what() );
    spdlog::dump_backtrace();
    return EXIT_FAILURE;
}
