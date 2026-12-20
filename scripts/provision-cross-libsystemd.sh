#!/usr/bin/env bash
: '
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
'

# Provision target libsystemd (headers and runtime library) for the cross builds.
#
# Deb sources, matching each toolchain's sysroot:
# - aarch64: the cross compiler is Ubuntu's aarch64-linux-gnu GCC, so use the
#   Ubuntu ports jammy arm64 packages.
# - armhf: the ARMv6 sysroot comes from the tttapa toolchain, which targets
#   glibc 2.31, so use the Debian bullseye armhf packages.
#
# Usage: provision-cross-libsystemd.sh <aarch64|armhf>
set -euo pipefail

case "${1:-}" in
aarch64)
    base=https://ports.ubuntu.com/ubuntu-ports/pool/main/s/systemd
    version=249.11-0ubuntu3
    arch=arm64
    dev_sha256=c7de327243ddae76387dba3dc93ea0d5319c969ce51d48d00f952f1ca34f40c1
    lib_sha256=6149423a06971f126cb24fdd9196f70f75fbe0808f894f8009e1a51d2e08b340
    # Matches HEMIOLA_AARCH64_SYSROOT in cmake/toolchains/aarch64-linux-gnu.cmake.
    dest="${HEMIOLA_AARCH64_SYSROOT:-/usr/aarch64-linux-gnu}"
    ;;
armhf)
    base=https://deb.debian.org/debian/pool/main/s/systemd
    version=247.3-7+deb11u5
    arch=armhf
    dev_sha256=136f438ef5080edddaffd40602e59992c27a1b0d3e43db56d0a968fbc2e39a6b
    lib_sha256=894c380fbc1d2e96d78b6a6c154a224d72b78671db9b376b3fc2ae620ae713ad
    # Matches HEMIOLA_ARMHF_SYSROOT in cmake/toolchains/armhf-raspberrypi.cmake.
    dest="${HEMIOLA_ARMHF_SYSROOT:-$HOME/opt/x-tools/armv6-rpi-linux-gnueabihf/armv6-rpi-linux-gnueabihf/sysroot}"
    ;;
*)
    echo "usage: $0 <aarch64|armhf>" >&2
    exit 1
    ;;
esac

tmpdir="$(mktemp -d)"
trap 'rm -rf "$tmpdir"' EXIT

curl -fsSL -o "$tmpdir/libsystemd-dev.deb" "$base/libsystemd-dev_${version}_${arch}.deb"
curl -fsSL -o "$tmpdir/libsystemd0.deb" "$base/libsystemd0_${version}_${arch}.deb"
echo "$dev_sha256  $tmpdir/libsystemd-dev.deb" | sha256sum -c -
echo "$lib_sha256  $tmpdir/libsystemd0.deb" | sha256sum -c -

mkdir -p "$dest"
for deb in libsystemd-dev libsystemd0; do
    # /usr/aarch64-linux-gnu needs root; the ARMv6 sysroot and test prefixes do not.
    if [ -w "$dest" ]; then
        dpkg-deb -x "$tmpdir/$deb.deb" "$dest"
    else
        sudo dpkg-deb -x "$tmpdir/$deb.deb" "$dest"
    fi
done
