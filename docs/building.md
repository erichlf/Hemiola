# Building Hemiola

[Back to readme](../README.md) | [Cross-compiling for Raspberry Pi](cross-compiling.md) | [Setting Up HID and Running Hemiola](hid.md) | [APT Repository](apt-repository.md)

## Build Dependencies

- C++17 compiler, GCC >= v8, Clang >= v7, MSVC >= 2017
- CMake >= v3.12
- ICU4C
- libsystemd-dev
- dpkg-dev, gzip, and file (for building Debian packages)

We also provide a container definition at `docker/Dockerfile` for convenience.

## Formatting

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

## Building on GNU/Linux and Unixes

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
copied into `/etc` or `/usr/lib` for [the service setup](hid.md#running-as-a-service). The compiled-in
config path and installed settings stay at the sysconfdir chosen when
configuring (`${configured prefix}/etc/hemiola/settings.yml`, or
`/etc/hemiola` when the configured prefix is `/usr`). Reinstalling keeps any
existing `settings.yml`, so local edits are preserved.

This installs the `hemiola` and `hemiola-dashboard` binaries, `hemiola_usb`,
the shared library to `${libdir}/hemiola` as `libhemiolalib.so.<version>` with
`libhemiolalib.so.1` and `libhemiolalib.so` symlinks, the public headers to
`${prefix}/include`, `settings.yml` to the configured sysconfdir fallback path
above, the systemd units (`hemiola`, `hemiola-gadget`, and
`hemiola-dashboard`) to `/lib/systemd/system` for a `/usr` prefix (or
`${prefix}/lib/systemd/system` otherwise), `hemiola.conf` to
`${prefix}/lib/sysusers.d`, and `99-hemiola.rules` to
`${prefix}/lib/udev/rules.d`. It also creates `/home/pi/hemiola` with mode
`0770`, group `hemiola` when that group exists, and owner `pi` when that
account exists, without creating a settings file there and without modifying
existing files in it. Both executables find the library through RPATH
`$ORIGIN/../<libdir>/hemiola`.

## Debian Package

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

The package is named `hemiola` and installs `hemiola` and `hemiola-dashboard` to
`/usr/bin`, the versioned shared library under `/usr/lib/<triplet>/hemiola`,
public headers to `/usr/include`, the systemd units to
`/lib/systemd/system`, `sysusers.d/hemiola.conf` to `/usr/lib/sysusers.d`, the
udev rule to `/usr/lib/udev/rules.d`, manual pages and documentation, and
`/etc/hemiola/settings.yml` as a conffile. Installing creates
`/home/pi/hemiola` with group `hemiola`, mode `0770`, and owner `pi` when that
account exists, creates no file inside it, and leaves existing files in it
unchanged. Installing enables and attempts to start
`hemiola-gadget.service`, `hemiola.service`, and
`hemiola-dashboard.service`. Upgrade keeps an existing
`/home/pi/hemiola/settings.yml` byte for byte.
On upgrade, the package stops all three services before replacing files and
starts them again during configure so the new binaries run.
On remove, the package stops and disables all three services while the unit
files still exist, and keeps both `/etc/hemiola/settings.yml` and
`/home/pi/hemiola/settings.yml`.
On a host without a running systemd the package still configures and skips the
systemd calls.

Published packages are served from the [Hemiola APT repository](apt-repository.md).

## Testing

Testing requires GTest >= 1.8. Configure and build from the repository root,
then run the tests from the build directory:

```bash
cmake -B build .
cmake --build build
cd build
ctest --output-on-failure
```

## Sanitizer Builds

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

## Valgrind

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

## Building with Docker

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
`yaml-cpp`, and `cpp-httplib`, so it needs network access; reusing a build
directory on the host mount reuses those downloads.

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
