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
#include "Dashboard.h"
#include "KeyMapLoader.h"
#include "KeyTable.h"
#include "Logger.h"

#include <httplib.h>

#include <cstdlib>
#include <exception>
#include <memory>

int main()
try {
    hemiola::Logger logger;

    const auto keyMap = hemiola::discoverKeyMap();
    auto keys = keyMap ? std::make_shared<hemiola::KeyTable> ( *keyMap )
                       : std::make_shared<hemiola::KeyTable>();

    hemiola::dashboard::Dashboard dashboard ( keys );
    httplib::Server server;

    server.Get ( "/", [&dashboard] ( const httplib::Request&, httplib::Response& res ) {
        const auto response = dashboard.handleGet();
        res.status = response.status;
        res.set_content ( response.body, response.contentType );
    } );
    server.Post ( "/api/settings",
                  [&dashboard] ( const httplib::Request& req, httplib::Response& res ) {
                      const auto response = dashboard.handlePost ( req.body );
                      res.status = response.status;
                      res.set_content ( response.body, response.contentType );
                  } );

    if ( !server.bind_to_port ( "0.0.0.0", 8080 ) ) {
        LOG ( ERROR, "Failed to bind hemiola-dashboard to 0.0.0.0:8080" );
        return EXIT_FAILURE;
    }
    LOG ( INFO, "Starting hemiola-dashboard on 0.0.0.0:8080" );
    LOG ( INFO, "hemiola-dashboard listening at http://<pi-ip>:8080" );
    if ( !server.listen_after_bind() ) {
        LOG ( ERROR, "hemiola-dashboard listen failed on 0.0.0.0:8080" );
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
} catch ( const std::exception& exc ) {
    LOG ( ERROR, "hemiola-dashboard failed: {}", exc.what() );
    return EXIT_FAILURE;
} catch ( ... ) {
    LOG ( ERROR, "hemiola-dashboard failed with unknown error" );
    return EXIT_FAILURE;
}
