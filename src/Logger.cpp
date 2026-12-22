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

#include <spdlog/async.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/systemd_sink.h>

#include <chrono>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

using namespace hemiola;

namespace
{
    class FallbackSink : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        explicit FallbackSink ( std::shared_ptr<spdlog::sinks::sink> inner,
                                spdlog::details::thread_pool* pool )
            : m_Inner ( std::move ( inner ) )
            , m_Pool ( pool )
        {}

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override { writeToInner ( msg ); }

        void flush_() override
        {
            try {
                m_Inner->flush();
            } catch ( ... ) {
                // Logging must never crash Hemiola.
            }
            try {
                // m_Pool is non-owning: owning the pool on the worker thread would let a
                // concurrent shutdown destroy it on that thread instead of the caller's.
                if ( !m_Pool ) {
                    return;
                }
                const auto overrun = m_Pool->overrun_counter();
                if ( overrun <= m_LastOverrun ) {
                    return;
                }
                const auto dropped = overrun - m_LastOverrun;
                const std::string text = "Logger queue overflow: overrun_oldest dropped "
                                         + std::to_string ( dropped )
                                         + " record(s) since last report";
                spdlog::details::log_msg report (
                    spdlog::source_loc {},
                    spdlog::string_view_t ( "hemiola", sizeof ( "hemiola" ) - 1 ),
                    spdlog::level::warn,
                    spdlog::string_view_t ( text.data(), text.size() ) );
                writeToInner ( report );
                // writeToInner has no success signal; a failed format
                // intentionally consumes the count so the same drops are not
                // reported again on every flush.
                m_LastOverrun = overrun;
            } catch ( ... ) {
                // Logging must never crash Hemiola.
            }
        }

    private:
        void writeToInner ( const spdlog::details::log_msg& msg )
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

        std::shared_ptr<spdlog::sinks::sink> m_Inner;
        spdlog::details::thread_pool* m_Pool;
        std::size_t m_LastOverrun = 0;
    };
}

Logger::Logger()
    : Logger ( std::make_shared<spdlog::sinks::systemd_sink_mt>() )
{}

Logger::Logger ( std::shared_ptr<spdlog::sinks::sink> sink, std::size_t queueSize )
{
    if ( !sink ) {
        throw std::invalid_argument ( "Logger requires a sink" );
    }
    if ( queueSize == 0 ) {
        throw std::invalid_argument ( "Logger requires a non-zero queue size" );
    }
    spdlog::init_thread_pool ( queueSize, 1 );
    auto wrapped
        = std::make_shared<FallbackSink> ( std::move ( sink ), spdlog::thread_pool().get() );
    wrapped->set_pattern ( "[%t] %v" );
    m_Log
        = std::make_shared<spdlog::async_logger> ( "hemiola",
                                                   wrapped,
                                                   spdlog::thread_pool(),
                                                   spdlog::async_overflow_policy::overrun_oldest );
    spdlog::flush_every ( std::chrono::seconds ( 3 ) );
    spdlog::register_logger ( m_Log );
    spdlog::enable_backtrace ( 32 );
    spdlog::set_default_logger ( m_Log );
}

Logger::~Logger()
{
    spdlog::shutdown();
}
