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
// Keep the form-urlencoded parser cap aligned with the server-wide body limit.
#define CPPHTTPLIB_FORM_URL_ENCODED_PAYLOAD_MAX_LENGTH ( 1024 * 1024 )

#include "DashboardHttp.h"

#include "Logger.h"

#include <httplib.h>

#include <memory>
#include <string>
#include <utility>

static_assert ( CPPHTTPLIB_FORM_URL_ENCODED_PAYLOAD_MAX_LENGTH
                    == static_cast<int> ( hemiola::dashboard::kMaxHttpPayloadBytes ),
                "form body cap must match the server payload limit" );

namespace hemiola
{
    namespace dashboard
    {
        struct DashboardHttpServer::Impl
        {
            Impl ( std::shared_ptr<KeyTable> keyTable, PathProvider pathProvider )
                : dashboard ( std::move ( keyTable ), std::move ( pathProvider ) )
            {
                server.set_payload_max_length ( kMaxHttpPayloadBytes );
                server.Get ( "/",
                             [this] ( const httplib::Request&, httplib::Response& res ) {
                                 const auto response = dashboard.handleGet();
                                 res.set_header ( "X-Content-Type-Options", "nosniff" );
                                 res.status = response.status;
                                 res.set_content ( response.body, response.contentType );
                             } );
                server.Post (
                    "/api/settings",
                    [this] ( const httplib::Request& req, httplib::Response& res ) {
                        const auto response = dashboard.handlePost ( req.body );
                        res.set_header ( "X-Content-Type-Options", "nosniff" );
                        res.status = response.status;
                        res.set_content ( response.body, response.contentType );
                    } );
            }

            Dashboard dashboard;
            httplib::Server server;
        };

        DashboardHttpServer::DashboardHttpServer ( std::shared_ptr<KeyTable> keyTable,
                                                   PathProvider pathProvider )
            : m_Impl ( std::make_unique<Impl> ( std::move ( keyTable ), std::move ( pathProvider ) ) )
        {}

        DashboardHttpServer::~DashboardHttpServer()
        {
            if ( m_Impl ) {
                m_Impl->server.stop();
            }
        }

        bool DashboardHttpServer::bindToPort ( const std::string& host, int port )
        {
            return m_Impl->server.bind_to_port ( host, port );
        }

        int DashboardHttpServer::bindToAnyPort ( const std::string& host )
        {
            return m_Impl->server.bind_to_any_port ( host );
        }

        bool DashboardHttpServer::listenAfterBind()
        {
            return m_Impl->server.listen_after_bind();
        }

        void DashboardHttpServer::stop()
        {
            m_Impl->server.stop();
        }

        bool DashboardHttpServer::isRunning() const
        {
            return m_Impl->server.is_running();
        }

        void DashboardHttpServer::waitUntilReady() const
        {
            m_Impl->server.wait_until_ready();
        }
    }  // namespace dashboard
}  // namespace hemiola
