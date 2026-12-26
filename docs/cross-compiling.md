# Cross-compiling for Raspberry Pi

[Back to readme](../README.md) | [Building Hemiola](building.md) | [Setting Up HID and Running Hemiola](hid.md)

Cross builds start from a Debian Bullseye x86_64 host (or a Debian Bullseye
container). Tests are turned off with `-DBUILD_TESTING=OFF` because
`tests/CMakeLists.txt` needs GTest and no cross GTest is present in either
sysroot.

## 64-bit Raspberry Pi OS

For 64-bit Raspberry Pi OS (Bullseye or newer):

```bash
sudo apt update
sudo apt install -y build-essential crossbuild-essential-arm64 cmake git curl

# Provision target libsystemd, so pkg-config does not pick up the host x86_64
# library. The script uses Debian bullseye arm64 packages, matching the
# crossbuild-essential-arm64 toolchain, and extracts into /usr/aarch64-linux-gnu.
./scripts/provision-cross-libsystemd.sh aarch64

cmake -B build-aarch64 \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/aarch64-linux-gnu.cmake" \
  -DBUILD_TESTING=OFF .
cmake --build build-aarch64
```

`build-aarch64/hemiola` and `build-aarch64/libhemiolalib.so.<version>` (with
`libhemiolalib.so.1` and `libhemiolalib.so` symlinks) are dynamically linked
aarch64 binaries built against Debian Bullseye's GCC 10 and glibc 2.31, so they
run on 64-bit Raspberry Pi OS Bullseye and newer.

## Pi Zero (ARMv6 hard-float)

For the original Pi Zero the target is ARMv6 hard-float. Debian Bullseye's
armhf cross compiler targets ARMv7, so the build uses
`crossbuild-essential-armhf` (Debian Bullseye GCC 10) with the Raspbian
Bullseye ARMv6 sysroot downloaded by the provisioning script:

```bash
sudo apt update
sudo apt install -y build-essential crossbuild-essential-armhf cmake git curl

# Download and sha256-verify the pinned Raspbian Bullseye armhf packages
# (libc6, libgcc, libstdc++, libsystemd) into
# $HOME/opt/raspbian-bullseye-armhf without root.
./scripts/provision-cross-libsystemd.sh armhf

cmake -B build-armhf \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/armhf-raspberrypi.cmake" \
  -DBUILD_TESTING=OFF .
cmake --build build-armhf
```

The toolchain compiles with
`-marm -march=armv6 -mtune=arm1176jzf-s -mfpu=vfp -mfloat-abi=hard`. Both the
provisioning script and the CMake toolchain use `HEMIOLA_ARMHF_SYSROOT`,
defaulting to `$HOME/opt/raspbian-bullseye-armhf`. To use another location,
set `HEMIOLA_ARMHF_SYSROOT` in the environment before both commands. The CMake
toolchain also accepts `-DHEMIOLA_ARMHF_SYSROOT=...` as an override; when using
it, set the same path in the environment for provisioning.
`build-armhf/hemiola` and `build-armhf/libhemiolalib.so.<version>` (with
`libhemiolalib.so.1` and `libhemiolalib.so` symlinks) are dynamically linked
ARMv6 hard-float binaries built with Debian Bullseye GCC 10, and run on 32-bit
Raspberry Pi OS Bullseye and newer.
