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

Unzip the Raspberry Pi artifact, install it with apt, and reboot:

```bash
unzip hemiola-<arch>-deb.zip
sudo apt install ./hemiola_*.deb
sudo reboot
```

To build the deb locally instead, see [Building Hemiola](docs/building.md).

## NKRO report protocol

Hemiola sends a 33-byte NKRO keyboard report: one modifier byte followed by a
256-bit key bitmap covering HID usages 0x00 to 0xFF. Any number of keys can be
held at once. The gadget uses the HID report protocol (`protocol=0`,
`subclass=0`) and `report_length=33`. Boot protocol compatibility is out of
scope, so the device is not a BIOS/UEFI boot keyboard.

To verify on a Pi Zero manually, run `sudo python3 testHID.py` as described in
[Setting Up HID and Running Hemiola](docs/hid.md). It types "Hemiola" and
"works", then sends a single 33-byte report holding seven keys (A through G)
at once and releases them, to confirm NKRO works.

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
