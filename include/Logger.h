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

#define SPDLOG_FMT_EXTERNAL
#include <spdlog/spdlog.h>

#include <memory>

namespace spdlog
{
    namespace sinks
    {
        class sink;
    }
}

using spdlog::source_loc;
using spdlog::level::level_enum;
/*!
 * @brief macro defining logging. Use some preprocessor tricks to simply use INFO, DEBUG, etc.
 *        and only expand the variadic portion if there are arguments.
 */
#define LOG( LEVEL, format, ... )                                   \
    spdlog::log ( source_loc { __FILE__, __LINE__, __FUNCTION__ },  \
                  static_cast<level_enum> ( SPDLOG_LEVEL_##LEVEL ), \
                  format,                                           \
                  ##__VA_ARGS__ );

namespace hemiola
{
    /*
     * @brief simple log class that does the setup of spdlog
     */
    class Logger
    {
    public:
        /*!
         * @brief production constructor; logs to the systemd journal as the default logger hemiola
         */
        Logger();

        /*!
         * @brief Logger CTOR
         * @param sink sink that receives the pattern-formatted log line rather than the raw message;
         *             a throw or failure from its sink_it_ writes the line to stderr instead
         */
        explicit Logger ( std::shared_ptr<spdlog::sinks::sink> sink );
        Logger ( const Logger& ) = delete;
        Logger ( Logger&& ) = delete;
        Logger& operator= ( const Logger& ) = delete;
        Logger& operator= ( Logger&& ) = delete;
        ~Logger();

    private:
        /*!
         * @brief our logger
         */
        std::shared_ptr<spdlog::logger> m_Log;
    };

}
