# Setting Up HID and Running Hemiola

[Back to readme](../README.md) | [Building Hemiola](building.md) | [Cross-compiling for Raspberry Pi](cross-compiling.md)

## Dependencies

- Raspberry Pi Zero running Raspberry Pi OS
- An optional 5V power supply or powered USB port for `PWR IN` when the
  computer USB port cannot supply enough power
- A data capable micro USB cable from the `USB` port to the computer
- A Bluetooth keyboard, see [Cabling and a Keyboard](#cabling-and-a-keyboard)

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

## Cabling and a Keyboard

The Pi Zero has two adjacent micro USB ports. `PWR IN` takes power, and `USB` is
the OTG data port that links the Pi to the computer for HID output. Connect `USB`
to a computer USB port with a data capable micro USB cable. A charge only cable
carries no data. `PWR IN` is optional when the computer USB port supplies enough
power. Connect `PWR IN` to a 5V power supply or powered USB port only when the
computer USB port cannot supply enough power.

The single OTG port limits keyboard choice. While `USB` is the HID gadget link to
the computer, that same port cannot also host a wired USB keyboard, so Bluetooth
is the only keyboard option.

### Bluetooth Keyboard

A Bluetooth keyboard leaves the `USB` port free for the HID link. These steps are
for models with built-in Bluetooth, the Pi Zero W and Pi Zero 2 W. The original
Pi Zero has no built-in Bluetooth.

Pair a keyboard for the first time with `bluetoothctl`:

```bash
bluetoothctl
# then at the bluetoothctl prompt:
scan on
pair <MAC>
trust <MAC>
connect <MAC>
```

To confirm a Bluetooth keyboard is connected later, find its MAC with
`bluetoothctl devices`, then check `bluetoothctl info <MAC>` for `Connected: yes`.
If it is disconnected, reconnect it with `bluetoothctl connect <MAC>`.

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
> worksabcdefg

in the editor that you left open. The trailing `abcdefg` comes from the 7-key
NKRO report step.

## Installing the Debian Package

On a Raspberry Pi, installing appends `dtoverlay=dwc2` to `/boot/config.txt`
when that file exists and appends `dwc2` and `libcomposite` to `/etc/modules`
when those lines are absent, saving a `.bak` copy before each first edit.
Reboot after installing so the `dwc2` and `libcomposite` boot settings take
effect and the enabled services start at boot.

Installing also creates `/home/pi/hemiola` with group `hemiola`, mode `0770`,
and owner `pi` when that account exists, without creating a settings file in
it. The package enables and starts `hemiola-dashboard.service` with the other
services. `apt remove hemiola` stops and disables the services but keeps both
`/etc/hemiola/settings.yml` and `/home/pi/hemiola/settings.yml`; `apt purge
hemiola` deletes the `/etc` conffile but still keeps `/home/pi/hemiola`. Both
leave the `hemiola` user and group, the `/boot/config.txt` line, and the
`/etc/modules` lines in place.

After rebooting the Pi, check the package:

```bash
systemctl status hemiola.service hemiola-gadget.service hemiola-dashboard.service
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

# gives the Pi settings directory its runtime group
sudo chgrp hemiola /home/pi/hemiola

# applies the /dev/hidg0 ownership rule (or just reboot)
sudo udevadm control --reload-rules
sudo udevadm trigger

# picks up the installed units
sudo systemctl daemon-reload

sudo systemctl enable --now hemiola-gadget.service hemiola.service hemiola-dashboard.service
```

- `hemiola-gadget.service` runs the installed `hemiola_usb` as root first to
  create the USB HID gadget (`/dev/hidg0`).
- `hemiola.service` starts after the gadget service and runs the binary as
  user `hemiola` in group `hemiola` with supplementary group `input`, so it can
  read the keyboard event device and write `/dev/hidg0` without root.
- `hemiola-dashboard.service` runs `hemiola-dashboard` as user `hemiola` in
  group `hemiola` and serves the settings dashboard on port 8080.
- `sudo systemctl stop hemiola` stops the service gracefully. Stopping or
  restarting `hemiola-dashboard.service` does not stop typing.
- A failed run is restarted after 5 seconds by `Restart=on-failure`.
- Source installs create `/home/pi/hemiola` with mode `0770` and group
  `hemiola` when that group exists, and owner `pi` when that account exists.
  The directory starts empty and existing files in it are left alone.

## Running in the Foreground

To run hemiola in the foreground instead, execute:

```bash
sudo ./hemiola/build/hemiola
```

## Settings Dashboard

Open `http://<pi-ip>:8080` from another machine on your home network to view
and change hemiola settings and chords. The page shows `log_level`,
`chord_threshold_ms`, `dup`, `plural`, `past`, and every chord row. You can edit
the fields, add or delete chord rows, filter rows with the search box, and save
all changes together.

Anyone who can reach the Pi address can read and change settings. There is no
login, password, account, or TLS. Use the dashboard only on a trusted home
network.

A save writes only `/home/pi/hemiola/settings.yml`. It never modifies the
installed `/etc/hemiola/settings.yml` or the repository `config/settings.yml`.
The first save creates `/home/pi/hemiola/settings.yml` with the full settings
schema, and later page loads read that file. Saves are atomic, and a save from
a stale browser tab is refused with a prompt to reload the page.

Settings resolve in this order:

1. `/home/pi/hemiola/settings.yml` when it exists
2. the installed settings file from the configured sysconfdir
   (`/usr/local/etc/hemiola/settings.yml` for the default `/usr/local` prefix,
   `/etc/hemiola/settings.yml` for `/usr`) when it exists
3. `config/settings.yml`

The dashboard never writes the installed fallback file. Once
`/home/pi/hemiola/settings.yml` exists, hemiola and the dashboard ignore the
installed file until the Pi file is deleted.

Changes apply without restarting hemiola within about a second, except
`log_level`. A `log_level` change takes effect only after a hemiola restart, and
the save response warns with the exact command:

```bash
sudo systemctl restart hemiola.service
```

The dashboard has no restart control. Check or restart the dashboard service
with:

```bash
sudo systemctl status hemiola-dashboard.service
sudo systemctl restart hemiola-dashboard.service
```

Restarting or stopping the dashboard does not stop typing. While
`/home/pi/hemiola/settings.yml` exists, hand edits belong in that file, not the
installed file. You may need `sudo` to edit it by hand because the dashboard
service writes it. Hand edits reload live through the same polling path; an
invalid edit keeps the last good settings in service and logs a warning until
the file is fixed or saved again. Deleting the Pi file reverts hemiola and the
dashboard to the installed fallback.

## Logs

Hemiola logs to the systemd journal.

Set the top-level `log_level` key in the effective settings file (see the
resolution order above) to `trace`, `debug`, `info`, `warn`, `error`,
`critical`, or `off`, in any letter case. The default is `info` when the key is
missing, the file cannot be read, or the value is invalid; an unknown value
also logs a warning. The logger reads `log_level` at startup. Restart the
service to apply a change, whether you edited the file by hand or saved it in
the dashboard:

```bash
sudo systemctl restart hemiola.service
```

To view the logs:

```bash
journalctl -t hemiola
```

Logger keeps 8192 records queued and drops the oldest log record when journald falls behind. At
each flush, which runs every 3 seconds and on explicit flushes, any log records dropped since the
previous report appear as one WARN summary line in the journal. The summary gives the count of log
records dropped since the previous summary, for example a `Logger queue overflow` line in the
`journalctl -t hemiola` output. Evicted flush requests are not counted as dropped records.

For priority and source location fields:

```bash
journalctl -t hemiola -o verbose
```

## Troubleshooting

### Gadget Link

Check the gadget link state:

```bash
cat /sys/class/udc/*/state
```

The path is `/sys/class/udc/3f980000.usb/state` on the Pi Zero 2 W and
`/sys/class/udc/20980000.usb/state` on the original Pi Zero. `configured` means
the Pi is attached to a USB host. `not attached` means no USB host or VBUS is
present on the `USB` data port. Causes include the data cable plugged into
`PWR IN` instead of `USB`, a charge only cable, an unplugged cable, or a host port
that provides no data.

`/dev/hidg0` existing and `hemiola-gadget.service` active mean the gadget software
is configured. Neither proves the USB link is physically attached.

### No Input Keyboard

If no input keyboard is present, `/proc/bus/input/devices` shows no keyboard and
`/dev/input` has no keyboard event device, and `hemiola.service` restarts
repeatedly. The logs show one of two outcomes from `src/Keyboard.cpp`:

- `Failed to grep for keyboard device.`
- `Please post contents of your /proc/bus/input/devices file as a new bug report.`
  followed by `Couldn't determine keyboard.`

For a Bluetooth keyboard, find its MAC with `bluetoothctl devices`, check
`bluetoothctl info <MAC>` for `Connected: yes`, and reconnect it with
`bluetoothctl connect <MAC>` when disconnected. See the Bluetooth steps in
[Cabling and a Keyboard](#cabling-and-a-keyboard).
