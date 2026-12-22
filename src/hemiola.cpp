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
#include "KeyReport.h"
#include "KeyTable.h"
#include "Keyboard.h"
#include "KeyboardEvents.h"
#include "Logger.h"
#include "ShutdownState.h"
#include "USBHID.h"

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

    // the exception that will be thrown by keys
    std::exception_ptr e;
    auto onError = [&e] ( std::exception_ptr exc ) {
        e = exc;
        cv.notify_all();
    };

    auto input = std::make_shared<Keyboard>();
    auto output = std::make_shared<USBHID>();
    auto keys = std::make_shared<KeyTable>();
    auto chords = std::make_shared<KeyChords> ( keys );

    // open devices so they can be used
    input->open();
    output->open();

    Hemiola hemiola ( keys, chords, output, onError );
    hemiola.run();

    KeyboardEvents eventHandler ( keys, input );

    auto onEvent = [&hemiola, &onError, &output] ( KeyReport report, unsigned int keyRep ) {
        LOG ( DEBUG, keyRep );
        try {
            output->write ( report );
            hemiola.addKey ( keyRep );
        } catch ( ... ) {
            onError ( std::current_exception() );
        }
    };

    auto captureThread = std::thread ( [&eventHandler, &onEvent, &onError] {
        eventHandler.capture ( std::ref ( onEvent ), std::ref ( onError ) );
        cv.notify_all();
    } );

    // run until a signal or error is caught
    while ( !shutdownState.requested() && e == nullptr ) {
        cv.wait_for ( lock, std::chrono::milliseconds ( 100 ) );
    }

    if ( shutdownState.requested() ) {
        LOG ( ERROR, "Caught signal: {}", shutdownState.signal() );
    }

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
