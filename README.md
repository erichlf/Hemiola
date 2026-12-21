# Hemiola
## About Hemiola

Hemiola aims to turn any n-key rollover keyboard into a chordable keyboard.
Instead of typing one letter at a time one would press multiple letters at
the same time and the letters would show as if one had typed the letters
in order. The only physical requirements are a usb keyboard and a
Rapberry Pi Zero.

## Building Hemiola
### Build Dependencies
- C++17 compiler, GCC >= v8, Clang >= v7, MSVC >= 2017
- CMake >= v3.12
- ICU4C
- libsystemd-dev

We also provide a container definition at `docker/Dockerfile` for convenience.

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

To build and install Hemiola

```bash
cd Hemiola
cmake -B build -DCMAKE_INSTALL_PREFIX=/usr/local .
cmake --build build
sudo cmake --install build
```

The systemd units are generated at install time and follow the effective
prefix, so `cmake --install build --prefix /usr` relocates the binary,
library, headers, and units together with matching `ExecStart` paths. A
non-standard prefix (e.g. `/opt/hemiola`) is not scanned by systemd,
`sysusers.d`, or udev, so those files must be linked or copied into `/etc` or
`/usr/lib` for the service setup below. The
compiled-in config path and installed settings stay at the sysconfdir chosen
when configuring (`${configured prefix}/etc/hemiola/settings.yml`, or
`/etc/hemiola` when the configured prefix is `/usr`). Reinstalling keeps any
existing `settings.yml`, so local edits are preserved.

This installs the `hemiola` binary, `hemiola_usb`, the shared library, the
public headers to `${prefix}/include`, `settings.yml` to the configured
sysconfdir path above, the systemd units to
`${prefix}/lib/systemd/system`, `hemiola.conf` to `${prefix}/lib/sysusers.d`,
and `99-hemiola.rules` to `${prefix}/lib/udev/rules.d`.

#### Sanitizer builds

Configure with `-DHEMIOLA_ENABLE_SANITIZERS=ON` to compile and link the
first-party targets with AddressSanitizer and UndefinedBehaviorSanitizer:

```bash
cmake -B ./build-asan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DHEMIOLA_ENABLE_SANITIZERS=ON
cmake --build ./build-asan
cd ./build-asan
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ctest --output-on-failure
```

`UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1` makes UBSan reports exit
nonzero and print a stack trace, so `ctest` fails on them.

#### Valgrind

Install valgrind before configuring so CTest can find it on `PATH`:

```bash
sudo apt install valgrind
cmake -B ./build-valgrind -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build ./build-valgrind
cd ./build-valgrind
ctest -T memcheck -LE install --output-on-failure
```

`ctest -T memcheck` runs each test under
`valgrind --leak-check=full --errors-for-leak-kinds=all --error-exitcode=1`,
so any error or leak fails the run.

Valgrind has a high memory overhead, so it may need testing on a Raspberry
Pi 3 or 4.

### Building with Docker

The image is defined at `docker/Dockerfile` and builds and tests Hemiola with
Clang, the sanitizers, Valgrind, and both Raspberry Pi cross builds. Build it
from the repository root:

```bash
docker build -f docker/Dockerfile -t hemiola .
```

On ARM64 hosts, the image's ARMv6 cross toolchain is an x86_64 toolchain, so
build the image and add `--platform linux/amd64` to the `docker run` commands
in the recipes below. The default commands target x86_64 hosts; on ARM64 hosts
the build becomes:

```bash
docker build --platform linux/amd64 -f docker/Dockerfile -t hemiola .
```

Run commands with the host uid and gid so files in the mounted repository
belong to you:

```bash
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/home/hemiola \
  -v "$PWD:/work" -w /work hemiola <command>
```

The base image is pinned `ubuntu:22.04`, so the toolchain stays reproducible
and cross-built binaries remain compatible with Raspberry Pi OS Bookworm.
Build directories such as `build-clang` are created in the mounted repository
and belong to the host uid that ran the container. The first build
(`cmake --build`) downloads the ExternalProject dependencies `fmt`, `spdlog`,
and `yaml-cpp`, so it needs network access; reusing a build directory on the
host mount reuses those downloads.

Plain Clang, `Release`, no sanitizers:

```bash
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/home/hemiola \
  -v "$PWD:/work" -w /work hemiola \
  sh -c 'cmake -B build-clang -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ &&
    cmake --build build-clang &&
    ctest --test-dir build-clang --output-on-failure'
```

Sanitizers with `g++`:

```bash
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/home/hemiola \
  -v "$PWD:/work" -w /work hemiola \
  sh -c 'cmake -B build-asan-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_COMPILER=g++ -DHEMIOLA_ENABLE_SANITIZERS=ON &&
    cmake --build build-asan-gcc &&
    UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ctest --test-dir build-asan-gcc --output-on-failure'
```

Sanitizers with `clang++`:

```bash
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/home/hemiola \
  -v "$PWD:/work" -w /work hemiola \
  sh -c 'cmake -B build-asan-clang -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_COMPILER=clang++ -DHEMIOLA_ENABLE_SANITIZERS=ON &&
    cmake --build build-asan-clang &&
    UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ctest --test-dir build-asan-clang --output-on-failure'
```

Valgrind (`SYS_PTRACE` is needed by Valgrind; the lowered `nofile` limit is
needed because Valgrind aborts under a very high container open-file limit
inherited from the host):

```bash
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/home/hemiola \
  --cap-add=SYS_PTRACE --ulimit nofile=4096:4096 -v "$PWD:/work" -w /work hemiola \
  sh -c 'cmake -B build-valgrind -DCMAKE_BUILD_TYPE=RelWithDebInfo &&
    cmake --build build-valgrind &&
    ctest --test-dir build-valgrind -T memcheck -LE install --output-on-failure'
```

The aarch64 and ARMv6 cross compilers, the ARMv6 toolchain, and target
libsystemd for both are already in the image, so the cross recipes need no apt
install, toolchain download, or `scripts/provision-cross-libsystemd.sh` step.

aarch64 cross build:

```bash
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/home/hemiola \
  -v "$PWD:/work" -w /work hemiola \
  sh -c 'cmake -B build-aarch64 -DCMAKE_TOOLCHAIN_FILE=/work/cmake/toolchains/aarch64-linux-gnu.cmake -DBUILD_TESTING=OFF &&
    cmake --build build-aarch64'
```

ARMv6 cross build for the Pi Zero:

```bash
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/home/hemiola \
  -v "$PWD:/work" -w /work hemiola \
  sh -c 'cmake -B build-armhf -DCMAKE_TOOLCHAIN_FILE=/work/cmake/toolchains/armhf-raspberrypi.cmake -DARMHF_TOOLCHAIN_DIR=/opt/x-tools/armv6-rpi-linux-gnueabihf -DBUILD_TESTING=OFF &&
    cmake --build build-armhf'
```

Interactive shell with `gdb` and the formatting tools (`SYS_PTRACE` is needed
by `gdb`):

```bash
docker run --rm -it --user "$(id -u):$(id -g)" -e HOME=/home/hemiola \
  --cap-add=SYS_PTRACE -v "$PWD:/work" -w /work hemiola bash
```

### Cross-compiling for Raspberry Pi

Cross builds start from an Ubuntu 22.04 x86_64 host. Tests are turned off with
`-DBUILD_TESTING=OFF` because `tests/CMakeLists.txt` needs GTest and no cross
GTest is present in either sysroot.

For 64-bit Raspberry Pi OS (Bookworm or newer):

```bash
sudo apt update
sudo apt install -y gcc-aarch64-linux-gnu g++-aarch64-linux-gnu cmake git curl

# Provision target libsystemd, so pkg-config does not pick up the host x86_64
# library. The script uses Ubuntu ports jammy arm64, matching this Ubuntu cross
# toolchain, and extracts into /usr/aarch64-linux-gnu.
./scripts/provision-cross-libsystemd.sh aarch64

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

# Provision target libsystemd, so pkg-config does not pick up the host x86_64
# library. The script uses Debian bullseye armhf, matching the tttapa sysroot's
# glibc 2.31, and extracts into the ARMv6 sysroot.
./scripts/provision-cross-libsystemd.sh armhf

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
cd hemiola

chmod +x hid/enableModules.sh

sudo ./hid/enableModules.sh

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

## Running Hemiola as a Service
After installing with `cmake --install` (see above), set up the service once:

```bash
# creates the hemiola system user and group (or just reboot)
sudo systemd-sysusers

# applies the /dev/hidg0 ownership rule (or just reboot)
sudo udevadm control --reload-rules
sudo udevadm trigger

# picks up the installed units
sudo systemctl daemon-reload

sudo systemctl enable --now hemiola-gadget.service hemiola.service
```

- `hemiola-gadget.service` runs the installed `hemiola_usb` as root first to
  create the USB HID gadget (`/dev/hidg0`).
- `hemiola.service` starts after the gadget service and runs the binary as
  user `hemiola` in group `hemiola` with supplementary group `input`, so it can
  read the keyboard event device and write `/dev/hidg0` without root.
- `sudo systemctl stop hemiola` stops the service gracefully.
- A failed run is restarted after 5 seconds by `Restart=on-failure`.

To run hemiola in the foreground instead, execute:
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
