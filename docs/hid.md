# Setting Up HID and Running Hemiola

[Back to readme](../README.md) | [Building Hemiola](building.md) | [Cross-compiling for Raspberry Pi](cross-compiling.md)

## Dependencies

- Raspberry Pi Zero running Raspberry Pi OS
- Micro USB cable

## Setting up the Raspberry Pi

```bash
ssh pi@<ip-address-of-rpi>

sudo apt install git

git clone https://github.com/erichlf/hemiola
cd hemiola

chmod +x hid/enableModules.sh

sudo ./hid/enableModules.sh

sudo shutdown
```

Now plug your Raspberry Pi into your computer. To test that things are working:

1. On the machine connected to the Raspberry Pi open a text editor and let it sit open.
2. On a separate machine from the one that is connected to your Raspberry Pi:

```bash
ssh pi@<ip-address-of-rpi>

cd hemiola/hid
sudo python3 testHID.py
```

3. On the machine connected to the Raspberry Pi you should see

> Hemiola
> works

in the editor that you left open.

## Installing the Debian Package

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

## Running as a Service

After installing the Debian package (see [Debian package](building.md#debian-package)
in Building Hemiola), reboot once so the boot settings take effect and the
enabled services start. The manual steps below are only for source installs
with `cmake --install`:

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

## Running in the Foreground

To run hemiola in the foreground instead, execute:

```bash
sudo ./hemiola/build/hemiola
```

### Stopping hemiola

Pressing Ctrl+C in the SSH terminal, running `kill -TERM <pid>`, or closing the SSH session (SIGHUP) stops Hemiola gracefully, releases any held keys and exits with status 0.

Ctrl+C and Ctrl+Z on the physical keyboard attached to the Pi are sent to the host machine and do not stop Hemiola.

SIGQUIT, SIGKILL and fatal crashes give no release guarantee.

## Logs

Hemiola logs to the systemd journal.

Set the top-level `log_level` key in `hemiola/settings.yml` under the configured
sysconfdir (`/usr/local/etc/hemiola/settings.yml` for the default `/usr/local`
prefix, `/etc/hemiola/settings.yml` for `/usr`) to `trace`, `debug`, `info`,
`warn`, `error`, `critical`, or `off`, in any letter case. The default is
`info` when the key is missing or the file cannot be read. An unknown value
uses `info` and logs a warning. Restart the service to apply a change:

```bash
sudo systemctl restart hemiola.service
```

To view the logs:

```bash
journalctl -t hemiola
```

For priority and source location fields:

```bash
journalctl -t hemiola -o verbose
```
