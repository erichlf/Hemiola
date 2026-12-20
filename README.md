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

We also provide a `Dockerfile` and `devcontainer` for convenience.

### Building on GNU/Linux and Unixes

We first need to download the dependencies. Some may already be
preinstalled.

For Ubuntu and Debian:

```bash
sudo apt install gcc git cmake libicu-dev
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
ctest -T memcheck --output-on-failure
```

`ctest -T memcheck` runs each test under
`valgrind --leak-check=full --errors-for-leak-kinds=all --error-exitcode=1`,
so any error or leak fails the run.

Valgrind has a high memory overhead, so it may need testing on a Raspberry
Pi 3 or 4.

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

Currently logging is output to `/var/log/hemiola/hemiola.log`
