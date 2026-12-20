# Hemiola
## About Hemiola

Hemiola aims to turn any n-key rollover keyboard into a chordable keyboard.
Instead of typing one letter at a time one would press multiple letters at
the same time and the letters would show as if one had typed the letters
in order. The only physical requirements are a usb keyboard and a
Rapberry Pi Zero. There are no dependency requirements on the OS side of
things.

## Building Hemiola
### Build Dependencies
- C++17 compiler, GCC >= v8, Clang >= v7, MSVC >= 2017
- CMake >= v3.12
- ICU4C
- libsystemd-dev

We also provide a `Dockerfile` and `devcontainer` for convenience.

### Building on GNU/Linux and Unixes

We first need to download the dependencies. Some may already be
preinstalled.

For Ubuntu and Debian:

```bash
sudo apt install gcc git cmake libicu-dev libsystemd-dev
```

To get the source code clone the repository

```bash
git clone --recurse-submodules https://github.com/erichlf/Hemiola.git
```

To build Hemiola

```bash
cd Hemiola
mkdir build
cmake -B ./build .
cmake --build ./build
cmake --install ./build
```

### Cross-compiling for Raspberry Pi

Cross builds start from an Ubuntu 22.04 x86_64 host. Tests are turned off with
`-DBUILD_TESTING=OFF` because `tests/CMakeLists.txt` needs GTest and no cross
GTest is present in either sysroot.

For 64-bit Raspberry Pi OS (Bookworm or newer):

```bash
sudo apt update
sudo apt install -y gcc-aarch64-linux-gnu g++-aarch64-linux-gnu cmake git

cmake -B build-aarch64 \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/aarch64-linux-gnu.cmake" \
  -DBUILD_TESTING=OFF .
cmake --build build-aarch64
```

`build-aarch64/hemiola` and `build-aarch64/libhemiolalib.so` are dynamically
linked aarch64 binaries. The Ubuntu 22.04 toolchain uses glibc 2.35, so they
run on 64-bit Raspberry Pi OS Bookworm (glibc 2.36) and newer, and not on
Bullseye.

For the original Pi Zero the target is ARMv6 hard-float. Ubuntu's
`arm-linux-gnueabihf` GCC targets ARMv7, so it cannot build a Pi Zero binary.
The `raspberrypi/rpi-distro` sysroot named in the original design is no longer
published, so the pinned ARMv6 toolchain and sysroot from
[tttapa/docker-arm-cross-toolchain 1.3.0](https://github.com/tttapa/docker-arm-cross-toolchain/releases/tag/1.3.0)
is used instead:

```bash
sudo apt update
sudo apt install -y cmake git curl xz-utils

mkdir -p "$HOME/opt"
tmpdir="$(mktemp -d)"
curl -fsSL -o "$tmpdir/toolchain.tar.xz" \
  https://github.com/tttapa/docker-arm-cross-toolchain/releases/download/1.3.0/x-tools-armv6-rpi-linux-gnueabihf-gcc12.tar.xz
echo "3b4045afe0e2590bc2cc845c258f2473e44f264ace3cb0f680ae1fa56d96d398  $tmpdir/toolchain.tar.xz" | sha256sum -c - &&
  tar -xJf "$tmpdir/toolchain.tar.xz" -C "$HOME/opt"
rm -rf "$tmpdir"

cmake -B build-armhf \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/armhf-raspberrypi.cmake" \
  -DBUILD_TESTING=OFF .
cmake --build build-armhf
```

The toolchain is expected under
`$HOME/opt/x-tools/armv6-rpi-linux-gnueabihf`; pass
`-DARMHF_TOOLCHAIN_DIR=...` to use another location. `build-armhf/hemiola` and
`build-armhf/libhemiolalib.so` are dynamically linked ARMv6 hard-float binaries
and need 32-bit Raspberry Pi OS Bookworm or newer.

## Setting Up HID
### Dependencies
- Raspberry Pi Zero Running Raspberry Pi OS
- Micro USB Cable

### Setting up Raspberry Pi

```bash
ssh pi@<ip-address-of-rpi>

sudo apt install git

git clone https://github.com/erichlf/hemiola
cd hemiola/hid

chmod +x install.sh
chmod +x enableModules.sh

sudo ./install.sh

sudo shutdown
```

Now plug your raspberry pi into your computer. To test that things are working:
1. on the machine connected to the rpi open a text editor and let it sit open
2. on a separate machine from the one that is connected to your rpi
```bash
ssh pi@<ip-address-of-rpi>

cd hemiola/hid
sudo python3 testHID.py
```
3. on the machine connected to the rpi you should see
> Hemiola
> works
in the editor that you left open.

## Running Hemiola
To run hemiola one simply can execute the following command on your rpi:
```bash
sudo ./hemiola/build/hemiola
```

## Logs
Hemiola logs to the systemd journal. To view the logs:

```bash
journalctl -t hemiola
```

For priority and source location fields:

```bash
journalctl -t hemiola -o verbose
```
