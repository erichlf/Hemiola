# Hemiola

## About Hemiola

Hemiola aims to turn any n-key rollover keyboard into a chordable keyboard.
Instead of typing one letter at a time one would press multiple letters at
the same time and the letters would show as if one had typed the letters
in order. The only physical requirements are a USB keyboard and a
Raspberry Pi Zero.

## Quick Start

### APT repository

Download and install the repository keyring:

```bash
sudo install -d -m 0755 /usr/share/keyrings
curl -fsSL https://erichlf.github.io/hemiola/hemiola.gpg |
  sudo tee /usr/share/keyrings/hemiola.gpg >/dev/null
gpg --show-keys --with-fingerprint /usr/share/keyrings/hemiola.gpg
```

The fingerprint printed by `gpg --show-keys --with-fingerprint` must match
`D29C C27F 4E07 C168 927A  7DBF 5420 31DA 6E25 BEC8`. If it does not match,
stop and remove `/usr/share/keyrings/hemiola.gpg`.

Then add the repository, install Hemiola, and reboot:

```bash
echo 'deb [signed-by=/usr/share/keyrings/hemiola.gpg] https://erichlf.github.io/hemiola/ stable main' |
  sudo tee /etc/apt/sources.list.d/hemiola.list
sudo apt update
sudo apt install hemiola
sudo reboot
```

### Direct deb download

Download the deb for your Raspberry Pi target from the
[latest release](https://github.com/erichlf/hemiola/releases/latest):

- `hemiola_<version>-1_arm64.deb` for 64-bit Raspberry Pi OS
- `hemiola_<version>-1_armhf.deb` for 32-bit Raspberry Pi OS and Pi Zero

Download the chosen deb and `SHA256SUMS` into the same directory, replace
`<version>` and `<arch>` with the downloaded file's values, verify the
checksum, install with apt, and reboot:

```bash
curl -fLO https://github.com/erichlf/hemiola/releases/latest/download/SHA256SUMS &&
grep -F 'hemiola_<version>-1_<arch>.deb' SHA256SUMS | sha256sum -c - &&
sudo apt install ./hemiola_<version>-1_<arch>.deb &&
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

### Settings dashboard

Hemiola includes a settings dashboard served by `hemiola-dashboard.service` at
`http://<pi-ip>:8080` for viewing and changing settings and chords. Anyone who
can reach the Pi address can read and change settings, so use it only on a
trusted home network. See [Settings Dashboard](docs/hid.md#settings-dashboard)
for setup, service commands, and settings details.

## Documentation

- [Building Hemiola](docs/building.md): build dependencies, formatting, native,
  Debian package, sanitizer, Valgrind, and Docker builds.
- [Cross-compiling for Raspberry Pi](docs/cross-compiling.md): cross builds for
  64-bit Raspberry Pi OS and the Pi Zero.
- [Setting Up HID and Running Hemiola](docs/hid.md): HID setup, deb install,
  running as a service or in the foreground, logs, and the settings dashboard.
- [APT Repository](docs/apt-repository.md): repository layout, signing key,
  publishing, recovery, and rotation.

## License

Hemiola is licensed under the [MIT License](LICENSE).
