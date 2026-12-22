# Hemiola

## About Hemiola

Hemiola aims to turn any n-key rollover keyboard into a chordable keyboard.
Instead of typing one letter at a time one would press multiple letters at
the same time and the letters would show as if one had typed the letters
in order. The only physical requirements are a usb keyboard and a
Raspberry Pi Zero.

## Building Hemiola

### Build Dependencies

- C++17 compiler, GCC >= v8, Clang >= v7, MSVC >= 2017
- CMake >= v3.12
- ICU4C
- libsystemd-dev
- dpkg-dev, gzip, and file (for building Debian packages)

We also provide a container definition at `docker/Dockerfile` for convenience.

### Formatting

Hemiola requires clang-format 22.1.5, matching the Docker image and the
LLVM 22 toolchain used in CI. Install it in a virtual environment (on Debian
and Ubuntu, `sudo apt install python3-venv` first, which provides `ensurepip`):

```bash
python3 -m venv .venv
source .venv/bin/activate
python3 -m pip install clang-format==22.1.5
```

With the virtual environment active, check changed C++ files locally with:

```bash
clang-format --dry-run --Werror path/to/changed.cpp
```

Use `clang-format -i path/to/changed.cpp` to apply fixes.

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
library, headers, and units together with matching `ExecStart` paths. Units
install to `/lib/systemd/system` when the effective prefix is `/usr`, and to
`${prefix}/lib/systemd/system` for other prefixes such as the default
`/usr/local` or a relocated `/opt/hemiola`. A non-standard prefix is not
scanned by systemd, `sysusers.d`, or udev, so those files must be linked or
copied into `/etc` or `/usr/lib` for the service setup below. The compiled-in
config path and installed settings stay at the sysconfdir chosen when
configuring (`${configured prefix}/etc/hemiola/settings.yml`, or
`/etc/hemiola` when the configured prefix is `/usr`). Reinstalling keeps any
existing `settings.yml`, so local edits are preserved.

This installs the `hemiola` binary, `hemiola_usb`, the shared library to
`${libdir}/hemiola` as `libhemiolalib.so.0.0.1` with `libhemiolalib.so.0` and
`libhemiolalib.so` symlinks, the public headers to `${prefix}/include`,
`settings.yml` to the configured sysconfdir path above, the systemd units to
`/lib/systemd/system` for a `/usr` prefix (or `${prefix}/lib/systemd/system`
otherwise), `hemiola.conf` to `${prefix}/lib/sysusers.d`, and
`99-hemiola.rules` to `${prefix}/lib/udev/rules.d`. The `hemiola` executable
finds the library through RPATH `$ORIGIN/../<libdir>/hemiola`.

### Debian package

The Debian package targets Debian Bullseye or newer. Build it on Debian
Bullseye (or in a Debian Bullseye container) so the recorded library
dependencies and symbol versions are satisfied by Bullseye; local native builds
on a newer distribution generate dependencies from that distribution's
libraries.

Packaging needs `build-essential`, `cmake`, `git`, `libsystemd-dev`, `dpkg-dev`
(which provides `dpkg-shlibdeps`), `gzip`, and `file`. To build and install
the native package:

```bash
sudo apt install build-essential cmake git libsystemd-dev dpkg-dev gzip file
cmake -B build-deb \
  -DCMAKE_INSTALL_PREFIX=/usr \
  -DCMAKE_BUILD_TYPE=Release \
  -DHEMIOLA_INSTALL_STRIP=ON
cmake --build build-deb
(cd build-deb && cpack -G DEB)
sudo apt install ./build-deb/hemiola_*.deb
```

The package is named `hemiola` and installs the programs to `/usr/bin`, the
versioned shared library under `/usr/lib/<triplet>/hemiola`, public headers to
`/usr/include`, the systemd units to `/lib/systemd/system`,
`sysusers.d/hemiola.conf` to `/usr/lib/sysusers.d`, the udev rule to
`/usr/lib/udev/rules.d`, manual pages and documentation, and
`/etc/hemiola/settings.yml` as a conffile. Installing enables and attempts to
start `hemiola-gadget.service` and `hemiola.service`.
On upgrade, the package stops both services before replacing files and starts
them again during configure so the new binaries run.
On remove, the package stops and disables both services while the unit files
still exist.
On a host without a running systemd the package still configures and skips the
systemd calls.

On a Raspberry Pi, installing appends `dtoverlay=dwc2` to `/boot/config.txt`
when that file exists and appends `dwc2` and `libcomposite` to `/etc/modules`
when those lines are absent, saving a `.bak` copy before each first edit.
Reboot after installing so the `dwc2` and `libcomposite` boot settings take
effect and the enabled services start at boot.

`apt remove hemiola` keeps `/etc/hemiola/settings.yml`, including local edits;
`apt purge hemiola` deletes the conffile. Purging leaves the `hemiola` user and
group, the `/boot/config.txt` line, and the `/etc/modules` lines in place.

After rebooting the Pi, check the package:

```bash
systemctl status hemiola.service hemiola-gadget.service
ls -l /dev/hidg0    # root:hemiola, mode 0660
journalctl -t hemiola
```

Then open a text editor on the connected host and type one chord, for example
press `h`, `e`, and `m` together to type `hemiola`.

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

Cross builds start from a Debian Bullseye x86_64 host (or a Debian Bullseye
container). Tests are turned off with `-DBUILD_TESTING=OFF` because
`tests/CMakeLists.txt` needs GTest and no cross GTest is present in either
sysroot.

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

`build-aarch64/hemiola` and `build-aarch64/libhemiolalib.so.0.0.1` (with
`libhemiolalib.so.0` and `libhemiolalib.so` symlinks) are dynamically linked
aarch64 binaries built against Debian Bullseye's GCC 10 and glibc 2.31, so they
run on 64-bit Raspberry Pi OS Bullseye and newer.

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
`build-armhf/hemiola` and `build-armhf/libhemiolalib.so.0.0.1` (with
`libhemiolalib.so.0` and `libhemiolalib.so` symlinks) are dynamically linked
ARMv6 hard-float binaries built with Debian Bullseye GCC 10, and run on 32-bit
Raspberry Pi OS Bullseye and newer.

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
> in the editor that you left open.

## Running Hemiola as a Service

After installing the Debian package (see Debian package above), reboot once so
the boot settings take effect and the enabled services start. The manual steps
below are only for source installs with `cmake --install`:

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
