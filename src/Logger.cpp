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
#include "Logger.h"

#include "LogLevel.h"
#include "Settings.h"

#include <spdlog/async.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/systemd_sink.h>

#include <cctype>
#include <chrono>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

using namespace hemiola;

namespace
{
    std::string toLower ( std::string_view value )
    {
        std::string lowered;
        lowered.reserve ( value.size() );
        for ( const auto character : value ) {
            lowered.push_back (
                static_cast<char> ( std::tolower ( static_cast<unsigned char> ( character ) ) ) );
        }
        return lowered;
    }

    class FallbackSink : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        explicit FallbackSink ( std::shared_ptr<spdlog::sinks::sink> inner )
            : m_Inner ( std::move ( inner ) )
        {}

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override
        {
            spdlog::memory_buf_t formatted;
            try {
                formatter_->format ( msg, formatted );
            } catch ( ... ) {
                return;
            }
            auto journalMsg = msg;
            journalMsg.payload = spdlog::string_view_t ( formatted.data(), formatted.size() );
            try {
                m_Inner->log ( journalMsg );
            } catch ( ... ) {
                std::fwrite ( formatted.data(), 1, formatted.size(), stderr );
                std::fputc ( '\n', stderr );
            }
        }

        void flush_() override
        {
            try {
                m_Inner->flush();
            } catch ( ... ) {
                // Logging must never crash Hemiola.
            }
        }

    private:
        std::shared_ptr<spdlog::sinks::sink> m_Inner;
    };
}

std::optional<level_enum> hemiola::logLevelFromName ( std::string_view name )
{
    static const std::map<std::string, level_enum> levels {
        { "trace", level_enum::trace }, { "debug", level_enum::debug },
        { "info", level_enum::info },   { "warn", level_enum::warn },
        { "error", level_enum::err },   { "critical", level_enum::critical },
        { "off", level_enum::off },
    };
    const auto found = levels.find ( toLower ( name ) );
    if ( found == levels.end() ) {
        return std::nullopt;
    }
    return found->second;
}

void hemiola::applyLogLevelName ( std::string_view name, spdlog::logger& logger )
{
    const auto level = logLevelFromName ( name );
    if ( !level ) {
        logger.warn ( "Invalid log_level \"{}\"; using info", std::string ( name ) );
        return;
    }
    logger.set_level ( *level );
}

void hemiola::applyLogLevelFromSettings ( spdlog::logger& logger,
                                          const std::function<YAML::Node()>& load )
{
    try {
        const auto config = load();
        const auto node = config ["log_level"];
        if ( !node ) {
            return;
        }
        if ( !node.IsScalar() ) {
            logger.warn ( "Invalid log_level; using info" );
            return;
        }
        applyLogLevelName ( node.as<std::string>(), logger );
    } catch ( ... ) {
        // Unreadable or malformed settings keep the default info level.
    }
}

Logger::Logger()
    : Logger ( std::make_shared<spdlog::sinks::systemd_sink_mt>(), settings::load )
{}

Logger::Logger ( std::shared_ptr<spdlog::sinks::sink> sink,
                 const std::function<YAML::Node()>& load )
    : Logger ( std::move ( sink ) )
{
    applyLogLevelFromSettings ( *m_Log, load );
}

Logger::Logger ( std::shared_ptr<spdlog::sinks::sink> sink )
{
    if ( !sink ) {
        throw std::invalid_argument ( "Logger requires a sink" );
    }
    auto wrapped = std::make_shared<FallbackSink> ( std::move ( sink ) );
    wrapped->set_pattern ( "[%t] %v" );
    spdlog::init_thread_pool ( 8192, 1 );
    m_Log
        = std::make_shared<spdlog::async_logger> ( "hemiola",
                                                   wrapped,
                                                   spdlog::thread_pool(),
                                                   spdlog::async_overflow_policy::overrun_oldest );
    spdlog::flush_every ( std::chrono::seconds ( 3 ) );
    m_Log->set_level ( level_enum::info );
    spdlog::register_logger ( m_Log );
    spdlog::enable_backtrace ( 32 );
    spdlog::set_default_logger ( m_Log );
}

Logger::Logger ( std::shared_ptr<spdlog::sinks::sink> sink, std::string_view levelName )
    : Logger ( std::move ( sink ) )
{
    applyLevel ( levelName );
}

void Logger::applyLevel ( std::string_view levelName )
{
    applyLogLevelName ( levelName, *m_Log );
}

Logger::~Logger()
{
    spdlog::shutdown();
}
