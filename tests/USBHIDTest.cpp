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
#include "Exceptions.h"
#include "KeyReport.h"
#include "USBHID.h"

#include <gtest/gtest.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>

TEST ( USBHIDTest, destructorReleasesKeys )
{
    char pathTemplate [] = "/tmp/hemiolaUSBHIDTestXXXXXX";
    int fd = mkstemp ( pathTemplate );
    ASSERT_NE ( fd, -1 );
    close ( fd );
    std::string path { pathTemplate };

    {
        hemiola::USBHID device ( path );
        device.open();
        hemiola::KeyReport report {};
        report.setModifier ( 0x01 );
        report.setKey ( 0x04 );
        device.write ( report );
    }

    std::ifstream file ( path, std::ios::binary );
    ASSERT_TRUE ( file.good() );
    std::array<char, 66> data {};
    file.read ( data.data(), static_cast<std::streamsize> ( data.size() ) );
    EXPECT_EQ ( file.gcount(), 66 );
    EXPECT_EQ ( static_cast<unsigned char> ( data [0] ), 0x01 );
    EXPECT_EQ ( static_cast<unsigned char> ( data [1] ), 0x10 );
    EXPECT_EQ ( static_cast<unsigned char> ( data [1 + ( 0xE0 >> 3 )] ), 0x01 );
    for ( std::size_t i = 2; i < 33; ++i ) {
        if ( i == 1 + ( 0xE0 >> 3 ) ) {
            continue;
        }
        EXPECT_EQ ( static_cast<unsigned char> ( data [i] ), 0 );
    }
    for ( std::size_t i = 33; i < data.size(); ++i ) {
        EXPECT_EQ ( static_cast<unsigned char> ( data [i] ), 0 );
    }
    file.close();
    std::remove ( path.c_str() );
}

TEST ( USBHIDTest, writeTreatsShortWriteAsFailure )
{
    struct rlimit oldLimit {};
    ASSERT_EQ ( getrlimit ( RLIMIT_FSIZE, &oldLimit ), 0 );
    constexpr rlim_t shortWriteLimit = 10;
    const rlim_t limitValue = oldLimit.rlim_max == RLIM_INFINITY
                                  ? shortWriteLimit
                                  : std::min ( oldLimit.rlim_max, shortWriteLimit );
    if ( limitValue == 0 ) {
        GTEST_SKIP() << "RLIMIT_FSIZE hard limit does not allow a positive short write";
    }

    char pathTemplate [] = "/tmp/hemiolaUSBHIDShortWriteXXXXXX";
    int fd = mkstemp ( pathTemplate );
    ASSERT_NE ( fd, -1 );
    close ( fd );
    std::string path { pathTemplate };

    struct sigaction ignore {};
    struct sigaction oldAction {};
    ignore.sa_handler = SIG_IGN;
    sigemptyset ( &ignore.sa_mask );
    ignore.sa_flags = 0;
    ASSERT_EQ ( sigaction ( SIGXFSZ, &ignore, &oldAction ), 0 );
    struct rlimit limit = oldLimit;
    limit.rlim_cur = limitValue;
    ASSERT_EQ ( setrlimit ( RLIMIT_FSIZE, &limit ), 0 );

    {
        hemiola::USBHID device ( path );
        device.open();
        hemiola::KeyReport report {};
        report.setKey ( 0x04 );
        errno = EAGAIN;
        bool threw = false;
        try {
            device.write ( report );
        } catch ( const hemiola::IoException& ex ) {
            threw = true;
            EXPECT_EQ ( ex.code(), EIO );
        }
        EXPECT_TRUE ( threw );
    }

    setrlimit ( RLIMIT_FSIZE, &oldLimit );
    sigaction ( SIGXFSZ, &oldAction, nullptr );
    std::remove ( path.c_str() );
}

TEST ( USBHIDTest, destructorOnFullDeviceDoesNotThrow )
{
    auto device = std::make_unique<hemiola::USBHID> ( "/dev/full" );
    device->open();
    EXPECT_NO_THROW ( device.reset() );
}

TEST ( USBHIDTest, destructorNeverOpenedDoesNotThrow )
{
    auto device = std::make_unique<hemiola::USBHID> ( "/tmp/hemiolaNeverOpenedDevice" );
    EXPECT_NO_THROW ( device.reset() );
}
