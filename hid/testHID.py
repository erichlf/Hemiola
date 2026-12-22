#!/usr/bin/env python3
# pylint: disable=invalid-name
"""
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
"""

# This will output:
# Hemiola
# worksabcdefg
# To the device the raspberry pi is connected to. The trailing "abcdefg" is the
# 7-key NKRO report step.

REPORT_SIZE = 33


def report(modifier=0, usages=()):
    """Build a 33-byte NKRO report with modifier and key usage bits."""
    data = bytearray(REPORT_SIZE)
    data[0] = modifier
    for bit in range(8):
        if modifier & (1 << bit):
            usage = 0xE0 + bit
            data[1 + (usage >> 3)] |= 1 << (usage & 7)
    for usage in usages:
        data[1 + (usage >> 3)] |= 1 << (usage & 7)
    return bytes(data)


def write_report(data):
    """Write a report to the USB HID gadget device."""
    with open("/dev/hidg0", "rb+") as fd:
        fd.write(data)


# Press H with right shift so it capitalizes
write_report(report(0x20, [0x0B]))
# release keys otherwise the above won't be capitalized
write_report(report())
# Press e
write_report(report(usages=[0x08]))
# Press m key
write_report(report(usages=[0x10]))
# Press i key
write_report(report(usages=[0x0C]))
# Press o key
write_report(report(usages=[0x12]))
# Press l key
write_report(report(usages=[0x0F]))
# Press a key
write_report(report(usages=[0x04]))

# Press RETURN/ENTER key
write_report(report(usages=[0x28]))

# Release all keys
write_report(report())

# Press w key
write_report(report(usages=[0x1A]))
# Press o key
write_report(report(usages=[0x12]))
# Press r key
write_report(report(usages=[0x15]))
# Press k key
write_report(report(usages=[0x0E]))
# Press s key
write_report(report(usages=[0x16]))

# Release all keys
write_report(report())

# Hold 7 keys at once (a through g) in a single report to verify NKRO
write_report(report(usages=[0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A]))
# Release all keys
write_report(report())
