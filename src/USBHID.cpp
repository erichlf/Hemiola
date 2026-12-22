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
#include "USBHID.h"

#include "Exceptions.h"
#include "KeyboardEvents.h"
#include "Logger.h"

#include <fcntl.h>
#include <fmt/ranges.h>
#include <linux/input.h>
#include <unistd.h>

#include <algorithm>
#include <cassert>
#include <cerrno>

using namespace hemiola;

std::array<uint8_t, 33> hemiola::USBHID::serialize ( const KeyReport& report )
{
    std::array<uint8_t, 33> data {};
    data [0] = report.modifiers();
    const auto& bitmap = report.bytes();
    std::copy ( bitmap.begin(), bitmap.end(), data.begin() + 1 );
    return data;
}

hemiola::USBHID::USBHID ( const std::string& device )
    : OutputHID ( device )
{}

hemiola::USBHID::~USBHID()
{
    if ( !m_Opened ) {
        return;
    }

    // make sure all key presses are released
    try {
        write ( KeyReport {} );
    } catch ( ... ) {
        LOG ( ERROR, "Unable to release keys on output device" );
    }
}

void hemiola::USBHID::write ( const KeyReport& report ) const
{
    assert ( m_Opened );

    const auto data = serialize ( report );
    LOG ( DEBUG, "Sending Report: {}", fmt::join ( data, ", " ) );

    const auto written = ::write ( m_HIDId, data.data(), data.size() );
    if ( written < 0 ) {
        throw IoException ( "Unable to write to output device", errno );
    }
    if ( static_cast<std::size_t> ( written ) != data.size() ) {
        throw IoException ( "Unable to write to output device", EIO );
    }
}
