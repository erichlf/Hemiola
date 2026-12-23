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
#include "KeyReport.h"
#include "KeyTable.h"
#include "Keyboard.h"
#include "KeyboardEvents.h"
#include "Logger.h"
#include "Settings.h"
#include "ShutdownState.h"
#include "USBHID.h"
#include "Utils.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

std::condition_variable cv;
std::mutex mutex;

// setup logging here so that the logger works in try catch block
auto logger = hemiola::Logger();

static hemiola::ShutdownState shutdownState;

static void gracefulSignalHandler ( int sig )
{
    if ( shutdownState.request ( sig ) == hemiola::ShutdownState::RequestResult::ForceDefault ) {
        signal ( sig, SIG_DFL );
        raise ( sig );
    }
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
    spdlog::default_logger()->flush();
    abort();
}

int main()
try {
    signal ( SIGSEGV, signalHandler );
    signal ( SIGBUS, signalHandler );
    signal ( SIGILL, signalHandler );
    signal ( SIGABRT, signalHandler );
    signal ( SIGFPE, signalHandler );
    signal ( SIGINT, gracefulSignalHandler );
    signal ( SIGTERM, gracefulSignalHandler );
    signal ( SIGHUP, gracefulSignalHandler );

    using namespace hemiola;
    std::unique_lock lock ( mutex );

    // The exception that will be thrown by keys or the timer thread.
    std::exception_ptr e;
    std::mutex errorMutex;
    std::atomic<bool> mainDone { false };
    auto onError = [&e, &errorMutex, &mainDone] ( std::exception_ptr exc ) {
        {
            std::lock_guard<std::mutex> errorLock ( errorMutex );
            if ( !e ) {
                e = exc;
            }
        }
        mainDone = true;
        cv.notify_all();
    };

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

    Hemiola hemiola ( keys,
                      chords,
                      output,
                      chordThresholdFromSettings ( settings::load ),
                      onError );
    hemiola.run();

    SettingsWatcher watcher ( [&hemiola, &keys] ( const YAML::Node& node ) {
        auto newChords = std::make_shared<KeyChords> ( keys );
        if ( !newChords->buildMap ( node ) ) {
            return false;
        }
        const auto threshold = chordThresholdFromSettings ( [&node] { return node; } );
        hemiola.swapSettings ( threshold, newChords );
        return true;
    } );
    watcher.start();

    KeyboardEvents eventHandler ( keys, input );

    auto onEvent = [&hemiola] ( KeyReport report, unsigned int keyRep ) {
        hemiola.handleEvent ( report, keyRep );
    };

    auto captureThread = std::thread ( [&eventHandler, &onEvent, &onError, &mainDone] {
        eventHandler.capture ( std::ref ( onEvent ), std::ref ( onError ) );
        mainDone = true;
        cv.notify_all();
    } );

    // run until a signal or error is caught
    while ( !shutdownState.requested() && !mainDone.load() ) {
        {
            std::lock_guard<std::mutex> errorLock ( errorMutex );
            if ( e != nullptr ) {
                break;
            }
        }
        cv.wait_for ( lock, std::chrono::milliseconds ( 100 ) );
    }

    if ( shutdownState.requested() ) {
        LOG ( ERROR, "Caught signal: {}", shutdownState.signal() );
    }

    watcher.stop();
    eventHandler.stop();
    hemiola.stop();
    if ( captureThread.joinable() ) {
        captureThread.join();
    }

    try {
        output->write ( KeyReport {} );
    } catch ( ... ) {
        LOG ( ERROR, "Unable to release keys on output device" );
    }
    shutdownState.markReleased();

    std::exception_ptr error;
    {
        std::lock_guard<std::mutex> errorLock ( errorMutex );
        error = e;
    }
    if ( error != nullptr ) {
        std::rethrow_exception ( error );
    }

    return EXIT_SUCCESS;
} catch ( const hemiola::CodedException& exc ) {
    LOG ( ERROR, "Exception caught: {}, {}", exc.what(), exc.code() );
    spdlog::dump_backtrace();
    spdlog::default_logger()->flush();
    return EXIT_FAILURE;
} catch ( const std::exception& exc ) {
    LOG ( ERROR, "Exception caught: {}", exc.what() );
    spdlog::dump_backtrace();
    spdlog::default_logger()->flush();
    return EXIT_FAILURE;
}
