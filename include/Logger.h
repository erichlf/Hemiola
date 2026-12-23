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

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

namespace spdlog
{
    namespace sinks
    {
        class sink;
    }
}

namespace YAML
{
    class Node;
}

using spdlog::source_loc;
using spdlog::level::level_enum;
/*!
 * @brief macro defining logging. Use some preprocessor tricks to simply use INFO, DEBUG, etc.
 */
#define LOG( LEVEL, ... )                                           \
    spdlog::log ( source_loc { __FILE__, __LINE__, __FUNCTION__ },  \
                  static_cast<level_enum> ( SPDLOG_LEVEL_##LEVEL ), \
                  __VA_ARGS__ );

namespace hemiola
{
    /*!
     * @brief parse a case-insensitive spdlog level name
     * @return the matching level, or an empty result when the name is unknown
     */
    std::optional<level_enum> logLevelFromName ( std::string_view name );

    /*
     * @brief simple log class that does the setup of spdlog
     *
     * Logging is asynchronous with an overrun_oldest overflow policy: each Logger owns a queue
     * that holds 8192 records by default and one worker thread drains it. When journald falls
     * behind and the queue fills, each new record drops the oldest queued record, and LOG calls
     * never block. Dropped log records are counted separately from evicted flush commands, and
     * other loggers do not affect the count.
     *
     * The sink checks the logger's dropped-record counter on every flush, which runs every 3
     * seconds and on explicit flush calls. If log records were dropped since the previous report,
     * the sink writes one WARN record directly to the inner sink before flushing the inner sink,
     * with the count dropped since the last report; a flush with no new drops writes nothing.
     * The report bypasses the async queue and the logger level filter, so neither a full queue nor
     * a level above WARN hides the loss. If formatting the report fails, the unformatted summary
     * goes to stderr; if the inner sink throws while receiving the report, the formatted line goes
     * to stderr.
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
         * @param sink sink that receives the pattern-formatted log line rather than the raw
         * message; a throw from its sink_it_ triggers the stderr fallback
         * @param queueSize capacity of the async log queue; defaults to 8192 records
         * @throws std::invalid_argument if sink is empty or queueSize is zero
         */
        explicit Logger ( std::shared_ptr<spdlog::sinks::sink> sink, std::size_t queueSize = 8192 );

        /*!
         * @brief test constructor that also applies a configured level name
         * @param sink sink that receives the pattern-formatted log line
         * @param levelName case-insensitive spdlog level name; invalid names log a warning
         */
        Logger ( std::shared_ptr<spdlog::sinks::sink> sink, std::string_view levelName );

        /*!
         * @brief constructor that applies log_level from settings returned by load
         * @param sink sink that receives the pattern-formatted log line
         * @param load loads the settings node; failures keep the default info level
         */
        Logger ( std::shared_ptr<spdlog::sinks::sink> sink,
                 const std::function<YAML::Node()>& load );

        Logger ( const Logger& ) = delete;
        Logger ( Logger&& ) = delete;
        Logger& operator= ( const Logger& ) = delete;
        Logger& operator= ( Logger&& ) = delete;
        ~Logger();

    private:
        /*!
         * @brief our logger; owned by the spdlog registry while registered
         */
        spdlog::logger* m_Log = nullptr;

        /*!
         * @brief apply a level name, warning when it is unknown
         */
        void applyLevel ( std::string_view levelName );
    };

}
