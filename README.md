# Hemiola

## About Hemiola

Hemiola aims to turn any n-key rollover keyboard into a chordable keyboard.
Instead of typing one letter at a time one would press multiple letters at
the same time and the letters would show as if one had typed the letters
in order. The only physical requirements are a USB keyboard and a
Raspberry Pi Zero.

## Quick Start

Download the deb artifact for your Raspberry Pi target from the latest
successful `CMake` workflow run on `main`:

- `hemiola-arm64-deb` for 64-bit Raspberry Pi OS
- `hemiola-armhf-deb` for 32-bit Raspberry Pi OS and Pi Zero
- `hemiola-amd64-deb` for x86_64 (CI install check only)

Unzip the Raspberry Pi artifact, install it with apt, and reboot:

```bash
unzip hemiola-<arch>-deb.zip
sudo apt install ./hemiola_*.deb
sudo reboot
```

To build the deb locally instead, see [Building Hemiola](docs/building.md).

## Running Hemiola

See [Setting Up HID and Running Hemiola](docs/hid.md) for HID setup, deb
install, running as a service or in the foreground, and logs.

### Stopping hemiola

Pressing Ctrl+C in the SSH terminal, running `kill -TERM <pid>`, or closing the SSH session (SIGHUP) stops Hemiola gracefully, releases any held keys and exits with status 0.

Ctrl+C and Ctrl+Z on the physical keyboard attached to the Pi are sent to the host machine and do not stop Hemiola.

SIGQUIT, SIGKILL and fatal crashes give no release guarantee.

## Documentation

- [Building Hemiola](docs/building.md): build dependencies, formatting, native,
  Debian package, sanitizer, Valgrind, and Docker builds.
- [Cross-compiling for Raspberry Pi](docs/cross-compiling.md): cross builds for
  64-bit Raspberry Pi OS and the Pi Zero.
- [Setting Up HID and Running Hemiola](docs/hid.md): HID setup, deb install,
  running as a service or in the foreground, and logs.

## License

Hemiola is licensed under the [MIT License](LICENSE).
