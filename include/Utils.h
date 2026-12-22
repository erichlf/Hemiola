/*
  MIT License
  Copyright (c) 2021 Erich L Foster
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

/* a lot of this code was stolen from https://github.com/kernc/logkeys but then modified */

#include "Exceptions.h"
#include "KeyboardEvents.h"

#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <limits>
#include <string>

// these event.value-s aren't defined in <linux/input.h> ?
#define EV_BREAK 0   // when key released
#define EV_MAKE 1    // when key pressed
#define EV_REPEAT 2  // when key switches to repeating after short delay

#ifndef EXE_PS
    #define EXE_PS "/bin/ps"
#endif

#ifndef EXE_GREP
    #define EXE_GREP "/bin/grep"
#endif

#ifndef EXE_DUMPKEYS
    #define EXE_DUMPKEYS "/usr/bin/dumpkeys"
#endif

#define COMMAND_STR_DUMPKEYS \
    ( EXE_DUMPKEYS           \
      " -n | " EXE_GREP      \
      " '^\\([[:space:]]shift[[:space:]]\\)*\\([[:space:]]altgr[[:space:]]\\)*keycode'" )
#define COMMAND_STR_GET_PID                                                     \
    ( ( std::string ( EXE_PS " ax | " EXE_GREP " '" ) + program_invocation_name \
        + "' | " EXE_GREP " -v grep" )                                          \
          .c_str() )
#define COMMAND_STR_CAPSLOCK_STATE                                                               \
    ( "{ { xset q 2>/dev/null | grep -q -E 'Caps Lock: +on'; } || { setleds 2>/dev/null | grep " \
      "-q 'CapsLock on'; }; } && echo on" )

#define INPUT_EVENT_PATH "/dev/input/"  // standard path

namespace hemiola
{
    /*!
     * @brief set to 1 by the SIGTERM/SIGINT handler to request a graceful stop
     * @note must stay lock-free so the signal handler can store to it safely; the type is `int`
     * rather than `bool` because `std::atomic<bool>` is not always lock-free on the ARMv6 (Pi
     * Zero) target (`static_assert` at src/Keyboard.cpp:43-45 guards it)
     */
    extern std::atomic<int> stopRequested;

    /*!
     * @brief executes a given command
     * @param cmd the command to execute
     * @param timeout maximum runtime; zero disables the timeout
     * @return the result of the executed command
     * @throw ExecutionException if the command times out or exits unsuccessfully
     */
    static inline std::string execute ( const std::string& cmd,
                                        const std::chrono::milliseconds timeout
                                        = std::chrono::milliseconds ( 0 ) )
    {
        int pipeFds [2];
        if ( pipe ( pipeFds ) != 0 ) {
            throw ExecutionException ( "pipe error", errno );
        }

        const pid_t child = fork();
        if ( child < 0 ) {
            const int code = errno;
            ( void )close ( pipeFds [0] );
            ( void )close ( pipeFds [1] );
            throw ExecutionException ( "fork error", code );
        }

        if ( child == 0 ) {
            ( void )setpgid ( 0, 0 );
            ( void )close ( pipeFds [0] );
            if ( dup2 ( pipeFds [1], STDOUT_FILENO ) < 0 ) {
                _exit ( 127 );
            }
            ( void )close ( pipeFds [1] );
            // Use bash with pipefail so any stage failure fails the whole command.
            execl ( "/bin/bash",
                    "bash",
                    "-o",
                    "pipefail",
                    "-c",
                    cmd.c_str(),
                    static_cast<char*> ( nullptr ) );
            _exit ( 127 );
        }

        ( void )close ( pipeFds [1] );
        ( void )setpgid ( child, child );

        const int flags = fcntl ( pipeFds [0], F_GETFL, 0 );
        if ( flags >= 0 ) {
            ( void )fcntl ( pipeFds [0], F_SETFL, flags | O_NONBLOCK );
        }

        auto terminateChild = [child]() {
            if ( getpgid ( child ) == child ) {
                ( void )kill ( -child, SIGKILL );
            }
            ( void )kill ( child, SIGKILL );
            int status = 0;
            while ( waitpid ( child, &status, 0 ) < 0 && errno == EINTR ) {
            }
        };

        const bool hasTimeout = timeout.count() > 0;
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        // Milliseconds until the deadline, clamped to poll's int range; -1 when no timeout.
        const auto remainingMillis = [&]() -> int {
            if ( !hasTimeout ) {
                return -1;
            }
            const auto now = std::chrono::steady_clock::now();
            if ( now >= deadline ) {
                return 0;
            }
            const auto millis
                = std::chrono::duration_cast<std::chrono::milliseconds> ( deadline - now ).count();
            return millis > std::numeric_limits<int>::max() ? std::numeric_limits<int>::max()
                                                            : static_cast<int> ( millis );
        };
        std::string result;
        bool timedOut = false;
        char buffer [4096];

        while ( true ) {
            const int remaining = remainingMillis();
            if ( remaining == 0 ) {
                timedOut = true;
                break;
            }

            pollfd fd { pipeFds [0], POLLIN, 0 };
            const int ready = poll ( &fd, 1, remaining );
            if ( ready < 0 ) {
                if ( errno == EINTR ) {
                    continue;
                }
                const int code = errno;
                ( void )close ( pipeFds [0] );
                terminateChild();
                throw ExecutionException ( "poll error", code );
            }
            if ( ready == 0 ) {
                timedOut = true;
                break;
            }

            const ssize_t bytes = read ( pipeFds [0], buffer, sizeof ( buffer ) );
            if ( bytes > 0 ) {
                result.append ( buffer, static_cast<std::size_t> ( bytes ) );
            } else if ( bytes == 0 ) {
                break;
            } else if ( errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK ) {
                continue;
            } else {
                const int code = errno;
                ( void )close ( pipeFds [0] );
                terminateChild();
                throw ExecutionException ( "read error", code );
            }
        }

        ( void )close ( pipeFds [0] );

        if ( timedOut ) {
            terminateChild();
            throw ExecutionException ( "command timed out", ETIMEDOUT );
        }

        int status = 0;
        while ( true ) {
            const pid_t waited = waitpid ( child, &status, hasTimeout ? WNOHANG : 0 );
            if ( waited == child ) {
                break;
            }
            if ( waited < 0 ) {
                if ( errno == EINTR ) {
                    continue;
                }
                const int code = errno;
                terminateChild();
                throw ExecutionException ( "waitpid error", code );
            }
            const int remaining = remainingMillis();
            if ( remaining == 0 ) {
                terminateChild();
                throw ExecutionException ( "command timed out", ETIMEDOUT );
            }
            // poll with no descriptors sleeps until the deadline (at least 1 ms).
            pollfd idle { -1, 0, 0 };
            ( void )poll ( &idle, 0, remaining > 0 ? remaining : 1 );
        }

        if ( WIFEXITED ( status ) ) {
            const int exitStatus = WEXITSTATUS ( status );
            if ( exitStatus != 0 ) {
                throw ExecutionException (
                    "command exited with status " + std::to_string ( exitStatus ),
                    exitStatus );
            }
        } else if ( WIFSIGNALED ( status ) ) {
            const int signal = WTERMSIG ( status );
            throw ExecutionException ( "command terminated by signal " + std::to_string ( signal ),
                                       signal );
        } else {
            throw ExecutionException ( "command did not exit normally", 0 );
        }

        return result;
    }
}  // namespace hemiola
