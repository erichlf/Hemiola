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

#include "OverflowCount.h"

#include <spdlog/details/log_msg_buffer.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/systemd_sink.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

using namespace hemiola;

namespace
{
    class FallbackSink : public spdlog::sinks::base_sink<std::mutex>
    {
    public:
        FallbackSink ( std::shared_ptr<spdlog::sinks::sink> inner,
                       std::shared_ptr<std::atomic<std::size_t>> dropped )
            : m_Inner ( std::move ( inner ) )
            , m_Dropped ( std::move ( dropped ) )
        {}

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override { writeToInner ( msg ); }

        void flush_() override
        {
            try {
                const auto dropped = m_Dropped->load ( std::memory_order_relaxed );
                const auto delta = hemiola::detail::overrunDelta ( dropped, m_LastDropped );
                if ( delta != 0 ) {
                    const std::string text = "Logger queue overflow: overrun_oldest dropped "
                                             + std::to_string ( delta )
                                             + " record(s) since last report";
                    spdlog::details::log_msg report (
                        spdlog::source_loc {},
                        spdlog::string_view_t ( "hemiola", sizeof ( "hemiola" ) - 1 ),
                        spdlog::level::warn,
                        spdlog::string_view_t ( text.data(), text.size() ) );
                    if ( writeToInner ( report, &text ) ) {
                        m_LastDropped = dropped;
                    }
                }
            } catch ( ... ) {
                // Logging must never crash Hemiola.
            }
            try {
                m_Inner->flush();
            } catch ( ... ) {
                // Logging must never crash Hemiola.
            }
        }

    private:
        bool writeToInner ( const spdlog::details::log_msg& msg,
                            const std::string* rawOnFormatFailure = nullptr )
        {
            spdlog::memory_buf_t formatted;
            try {
                formatter_->format ( msg, formatted );
            } catch ( ... ) {
                if ( rawOnFormatFailure != nullptr ) {
                    std::fwrite ( rawOnFormatFailure->data(),
                                  1,
                                  rawOnFormatFailure->size(),
                                  stderr );
                    std::fputc ( '\n', stderr );
                    return true;
                }
                return false;
            }
            auto journalMsg = msg;
            journalMsg.payload = spdlog::string_view_t ( formatted.data(), formatted.size() );
            try {
                m_Inner->log ( journalMsg );
            } catch ( ... ) {
                std::fwrite ( formatted.data(), 1, formatted.size(), stderr );
                std::fputc ( '\n', stderr );
            }
            return true;
        }

        std::shared_ptr<spdlog::sinks::sink> m_Inner;
        std::shared_ptr<std::atomic<std::size_t>> m_Dropped;
        std::size_t m_LastDropped = 0;
    };

    class OverflowQueueLogger : public spdlog::logger
    {
    public:
        OverflowQueueLogger ( std::shared_ptr<spdlog::sinks::sink> sink,
                              std::size_t queueSize,
                              std::shared_ptr<std::atomic<std::size_t>> dropped )
            : spdlog::logger ( "hemiola", sink )
            , m_Sink ( std::move ( sink ) )
            , m_Capacity ( queueSize )
            , m_Dropped ( std::move ( dropped ) )
            , m_Worker ( [this] { run(); } )
        {}

        ~OverflowQueueLogger() override
        {
            {
                std::lock_guard<std::mutex> lock ( m_Mutex );
                m_Stopping = true;
            }
            m_Cv.notify_all();
            if ( m_Worker.joinable() ) {
                m_Worker.join();
            }
        }

    protected:
        void sink_it_ ( const spdlog::details::log_msg& msg ) override
        {
            Item item;
            item.type = ItemType::Log;
            item.msg = spdlog::details::log_msg_buffer ( msg );
            enqueue ( std::move ( item ) );
        }

        void flush_() override
        {
            Item item;
            item.type = ItemType::Flush;
            enqueue ( std::move ( item ) );
        }

    private:
        enum class ItemType
        {
            Log,
            Flush
        };

        struct Item
        {
            ItemType type = ItemType::Log;
            spdlog::details::log_msg_buffer msg;
        };

        void enqueue ( Item item )
        {
            {
                std::lock_guard<std::mutex> lock ( m_Mutex );
                if ( m_Queue.size() >= m_Capacity ) {
                    // Evicted flush commands are not dropped log records.
                    if ( m_Queue.front().type == ItemType::Log ) {
                        m_Dropped->fetch_add ( 1, std::memory_order_relaxed );
                    }
                    m_Queue.pop_front();
                }
                m_Queue.push_back ( std::move ( item ) );
            }
            m_Cv.notify_one();
        }

        void run()
        {
            for ( ;; ) {
                Item item;
                {
                    std::unique_lock<std::mutex> lock ( m_Mutex );
                    m_Cv.wait ( lock, [this] { return m_Stopping || !m_Queue.empty(); } );
                    if ( m_Queue.empty() ) {
                        return;
                    }
                    item = std::move ( m_Queue.front() );
                    m_Queue.pop_front();
                }
                try {
                    if ( item.type == ItemType::Log ) {
                        m_Sink->log ( item.msg );
                    } else {
                        m_Sink->flush();
                    }
                } catch ( ... ) {
                    // Logging must never crash Hemiola.
                }
            }
        }

        std::shared_ptr<spdlog::sinks::sink> m_Sink;
        std::size_t m_Capacity;
        std::shared_ptr<std::atomic<std::size_t>> m_Dropped;
        std::mutex m_Mutex;
        std::condition_variable m_Cv;
        std::deque<Item> m_Queue;
        bool m_Stopping = false;
        std::thread m_Worker;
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
    auto dropped = std::make_shared<std::atomic<std::size_t>> ( 0 );
    auto wrapped = std::make_shared<FallbackSink> ( std::move ( sink ), dropped );
    wrapped->set_pattern ( "[%t] %v" );
    auto log = std::make_shared<OverflowQueueLogger> ( wrapped, queueSize, dropped );
    spdlog::flush_every ( std::chrono::seconds ( 3 ) );
    spdlog::register_logger ( log );
    spdlog::enable_backtrace ( 32 );
    spdlog::set_default_logger ( log );
}

Logger::~Logger()
{
    spdlog::shutdown();
}
