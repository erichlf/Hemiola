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
#include "DashboardHttp.h"
#include "KeyMapLoader.h"
#include "KeyTable.h"
#include "Logger.h"

#include <cstdlib>
#include <exception>
#include <memory>

namespace
{
    constexpr const char* kDashboardHost = "0.0.0.0";
    constexpr int kDashboardPort = 8080;
}  // namespace

int main()
try {
    hemiola::Logger logger;

    const auto keyMap = hemiola::discoverKeyMap();
    auto keys = keyMap ? std::make_shared<hemiola::KeyTable> ( *keyMap )
                       : std::make_shared<hemiola::KeyTable>();

    hemiola::dashboard::DashboardHttpServer server ( keys );

    if ( !server.bindToPort ( kDashboardHost, kDashboardPort ) ) {
        LOG ( ERROR,
              "Failed to bind hemiola-dashboard to {}:{}",
              kDashboardHost,
              kDashboardPort );
        return EXIT_FAILURE;
    }
    LOG ( INFO, "Starting hemiola-dashboard on {}:{}", kDashboardHost, kDashboardPort );
    LOG ( INFO, "hemiola-dashboard listening at http://<pi-ip>:{}", kDashboardPort );
    if ( !server.listenAfterBind() ) {
        LOG ( ERROR,
              "hemiola-dashboard listen failed on {}:{}",
              kDashboardHost,
              kDashboardPort );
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
