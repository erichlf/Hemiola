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
# - aarch64: the Debian bullseye crossbuild-essential-arm64 toolchain, so use
#   the Debian bullseye arm64 packages.
# - armhf: the Raspbian bullseye ARMv6 sysroot, so download and verify the
#   pinned Raspbian bullseye armhf sysroot packages.
#
# Usage: provision-cross-libsystemd.sh <aarch64|armhf>
set -euo pipefail

target="${1:-}"
case "$target" in
aarch64)
    base=https://deb.debian.org/debian/pool/main/s/systemd
    version=247.3-7+deb11u5
    arch=arm64
    dev_sha256=4b42e52698995ccffa6b9aa2749f4709a421a6063043b237993e0b4e93b43935
    lib_sha256=95dacbd898c265895a87f4d838753d1d12bf78c0683c529c0c010bd037509929
    # Matches HEMIOLA_AARCH64_SYSROOT in cmake/toolchains/aarch64-linux-gnu.cmake.
    dest="${HEMIOLA_AARCH64_SYSROOT:-/usr/aarch64-linux-gnu}"
    ;;
armhf)
    base=http://archive.raspbian.org/raspbian/pool/main
    armhf_packages=(
        "g/glibc/libc6_2.31-13+rpi1+deb11u14_armhf.deb 5a930712fe69d8a8a3bd9d91a6e988cf19f4c21612741b9d57eb75ee813bb18d"
        "g/glibc/libc6-dev_2.31-13+rpi1+deb11u14_armhf.deb 2e5058ca0fe147fd0fe2acc1278b899b75aa8ecb8f87bce957347c54513ae3a7"
        "g/gcc-10/libgcc-10-dev_10.2.1-6+rpi1_armhf.deb c6adb9b390dfd4aaf8447d592dc151c5b96ad626ea80733795a9cd36863891ab"
        "g/gcc-10/libgcc-s1_10.2.1-6+rpi1_armhf.deb 835e43c46a74d42ec5ede202fbdc2ee2fb30e0fa32d520ee9d2de297010bcf21"
        "g/gcc-10/libstdc++-10-dev_10.2.1-6+rpi1_armhf.deb de58c38e0f7a09d45449eb71c394c7a0e500159b88a7ee8fa77ca57b766d11ab"
        "g/gcc-10/libstdc++6_10.2.1-6+rpi1_armhf.deb be4e4d33c753422e386e4882b1e51e1691ca59860c477345f52ec0f59275e628"
        "s/systemd/libsystemd-dev_247.3-7+rpi1+deb11u8_armhf.deb fff27f3ec0df7c7cf26e99ba5e6111bb4ddd292509b01bee331b1ac36aaa2675"
        "s/systemd/libsystemd0_247.3-7+rpi1+deb11u8_armhf.deb 8da43c2adaace329d39e31eed2b13150ca672bd04f4c5a9e4cf646203f8768ae"
    )
    # Matches HEMIOLA_ARMHF_SYSROOT in cmake/toolchains/armhf-raspberrypi.cmake.
    dest="${HEMIOLA_ARMHF_SYSROOT:-$HOME/opt/raspbian-bullseye-armhf}"
    ;;
*)
    echo "usage: $0 <aarch64|armhf>" >&2
    exit 1
    ;;
esac

tmpdir="$(mktemp -d)"
trap 'rm -rf "$tmpdir"' EXIT

if [ "$target" = "armhf" ]; then
    mkdir -p "$dest"
    for entry in "${armhf_packages[@]}"; do
        rel="${entry%% *}"
        sha="${entry#* }"
        file="$(basename "$rel")"
        curl -fsSL -o "$tmpdir/$file" "$base/$rel"
        echo "$sha  $tmpdir/$file" | sha256sum -c -
    done
    for entry in "${armhf_packages[@]}"; do
        rel="${entry%% *}"
        dpkg-deb -x "$tmpdir/$(basename "$rel")" "$dest"
    done
else
    curl -fsSL -o "$tmpdir/libsystemd-dev.deb" "$base/libsystemd-dev_${version}_${arch}.deb"
    curl -fsSL -o "$tmpdir/libsystemd0.deb" "$base/libsystemd0_${version}_${arch}.deb"
    echo "$dev_sha256  $tmpdir/libsystemd-dev.deb" | sha256sum -c -
    echo "$lib_sha256  $tmpdir/libsystemd0.deb" | sha256sum -c -

    mkdir -p "$dest"
    for deb in libsystemd-dev libsystemd0; do
        # The default /usr/aarch64-linux-gnu needs root; custom sysroot paths may not.
        if [ -w "$dest" ]; then
            dpkg-deb -x "$tmpdir/$deb.deb" "$dest"
        else
            sudo dpkg-deb -x "$tmpdir/$deb.deb" "$dest"
        fi
    done
fi

# dpkg-deb -x preserves absolute symlinks, which dangle when the sysroot is
# used from a host with a different libc. Rewrite them relative to the sysroot.
while IFS= read -r -d '' link; do
    target="$(readlink "$link")"
    case "$target" in
    /*)
        if [ -e "$dest$target" ]; then
            rel="$(realpath -m --relative-to="$(dirname "$link")" "$dest$target")"
            ln -sfn "$rel" "$link"
        fi
        ;;
    esac
done < <(find "$dest" -type l -print0)
