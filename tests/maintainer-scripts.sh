#!/usr/bin/env bash
# Exercise the Debian maintainer scripts as root in a disposable container.
# Covers boot config edits, Pi settings directory setup and preservation,
# backups, idempotence, systemd skipping/ordering, dashboard service handling,
# failed-start warning and exit status, and service teardown on remove/purge.
# prerm stops services on remove and upgrade and disables them on remove;
# postrm reloads systemd units and keeps the Pi settings directory on remove
# and purge.
set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
	echo "error: run as root in a disposable Debian Bullseye container" >&2
	exit 1
fi

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
pkg_dir="$repo_root/packaging/debian"
postinst="$pkg_dir/postinst"
prerm="$pkg_dir/prerm"
postrm="$pkg_dir/postrm"
for script in "$postinst" "$prerm" "$postrm"; do
	[ -x "$script" ] || {
		echo "error: maintainer script not executable: $script" >&2
		exit 1
	}
done

if [ -d /run/systemd/system ]; then
	echo "error: /run/systemd/system exists; run in a container without a running systemd" >&2
	exit 1
fi

tmp="$(mktemp -d)"
backup="$tmp/backup"
fakebin="$tmp/bin"
mkdir -p "$backup" "$fakebin"
log="$tmp/calls.log"
: >"$log"

backup_file() {
	local path="$1" name="$2"
	if [ -e "$path" ]; then
		cp -p "$path" "$backup/$name"
		: >"$backup/$name.exists"
	fi
}

restore_file() {
	local path="$1" name="$2"
	if [ -e "$backup/$name.exists" ]; then
		cp -p "$backup/$name" "$path"
	else
		rm -f "$path"
	fi
}

backup_file /boot/config.txt config.txt
backup_file /boot/config.txt.bak config.txt.bak
backup_file /etc/modules modules
backup_file /etc/modules.bak modules.bak
created_hemiola_user=no
created_hemiola_group=no
created_pi_user=no
pi_settings_dir_preexisted=no

if [ -e /home/pi/hemiola ]; then
	pi_settings_dir_preexisted=yes
fi
if ! getent group hemiola >/dev/null 2>&1; then
	groupadd -r hemiola
	created_hemiola_group=yes
fi
if ! id -u pi >/dev/null 2>&1; then
	useradd -r -M -d /home/pi -s /usr/sbin/nologin pi
	created_pi_user=yes
fi

cleanup() {
	rm -rf /run/systemd/system
	if [ "$pi_settings_dir_preexisted" = no ]; then
		rm -rf /home/pi/hemiola
		rmdir /home/pi 2>/dev/null || true
	fi
	if [ "$created_pi_user" = yes ]; then
		userdel pi >/dev/null 2>&1 || true
	fi
	if [ "$created_hemiola_user" = yes ]; then
		userdel hemiola >/dev/null 2>&1 || true
	fi
	if [ "$created_hemiola_group" = yes ]; then
		groupdel hemiola >/dev/null 2>&1 || true
	fi
	restore_file /boot/config.txt config.txt
	restore_file /boot/config.txt.bak config.txt.bak
	restore_file /etc/modules modules
	restore_file /etc/modules.bak modules.bak
	rm -rf "$tmp"
}
trap cleanup EXIT

cat >"$fakebin/systemctl" <<'EOF'
#!/bin/sh
printf 'systemctl %s\n' "$*" >> "$FAKE_LOG"
if [ "$1" = start ] && [ "${FAIL_START:-0}" = 1 ]; then
    echo "fake systemctl: start failed" >&2
    exit 1
fi
if [ "$1" = stop ] && [ "${FAIL_STOP:-0}" = 1 ]; then
    echo "fake systemctl: stop failed" >&2
    exit 1
fi
if [ "$1" = disable ] && [ "${FAIL_DISABLE:-0}" = 1 ]; then
    echo "fake systemctl: disable failed" >&2
    exit 1
fi
exit 0
EOF
cat >"$fakebin/udevadm" <<'EOF'
#!/bin/sh
printf 'udevadm %s\n' "$*" >> "$FAKE_LOG"
exit 0
EOF
cat >"$fakebin/systemd-sysusers" <<'EOF'
#!/bin/sh
printf 'systemd-sysusers %s\n' "$*" >> "$FAKE_LOG"
exit 0
EOF
chmod +x "$fakebin/systemctl" "$fakebin/udevadm" "$fakebin/systemd-sysusers"

export FAKE_LOG="$log"
export PATH="$fakebin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"

fail() {
	echo "FAIL: $*" >&2
	exit 1
}

pass_count=0
pass() {
	pass_count=$((pass_count + 1))
}

assert_eq() {
	local actual="$1" expected="$2" message="$3"
	if [ "$actual" != "$expected" ]; then
		fail "$message: expected '$expected', got '$actual'"
	fi
	pass
}

assert_contains() {
	local file="$1" needle="$2" message="$3"
	grep -qF -- "$needle" "$file" || fail "$message: missing '$needle' in $file"
	pass
}

assert_not_contains() {
	local file="$1" needle="$2" message="$3"
	if grep -qF -- "$needle" "$file"; then
		fail "$message: unexpected '$needle' in $file"
	fi
	pass
}

assert_line_count() {
	local file="$1" expected="$2" message="$3"
	local actual
	actual="$(grep -c . "$file" || true)"
	assert_eq "$actual" "$expected" "$message"
}

reset_fixtures() {
	mkdir -p /boot /etc
	printf 'existing boot setting\n' >/boot/config.txt
	rm -f /boot/config.txt.bak
	printf 'existing module\n' >/etc/modules
	rm -f /etc/modules.bak
}

reset_log() {
	: >"$log"
}

# Fixtures and fake commands are in place.
# 1. Non-systemd postinst edits boot config and /etc/modules, makes .bak once,
# and skips every systemd call.
reset_fixtures
reset_log
"$postinst" configure
assert_line_count /boot/config.txt 2 "boot config line count after install"
assert_contains /boot/config.txt 'existing boot setting' "boot config keeps existing setting"
assert_contains /boot/config.txt 'dtoverlay=dwc2' "boot config gets dtoverlay=dwc2"
assert_contains /boot/config.txt.bak 'existing boot setting' "boot config backup holds original"
assert_not_contains /boot/config.txt.bak 'dtoverlay=dwc2' "boot config backup excludes appended line"
assert_line_count /etc/modules 3 "modules line count after install"
assert_contains /etc/modules 'existing module' "modules keeps existing entry"
assert_contains /etc/modules 'dwc2' "modules gets dwc2"
assert_contains /etc/modules 'libcomposite' "modules gets libcomposite"
assert_contains /etc/modules.bak 'existing module' "modules backup holds original"
assert_not_contains /etc/modules.bak 'dwc2' "modules backup excludes appended dwc2"
assert_not_contains /etc/modules.bak 'libcomposite' "modules backup excludes appended libcomposite"
assert_line_count "$log" 0 "no systemd calls without running systemd"
[ -d /home/pi/hemiola ] || fail "postinst did not create /home/pi/hemiola"
assert_eq "$(stat -c %a /home/pi/hemiola)" 770 "Pi settings directory mode"
assert_eq "$(stat -c %G /home/pi/hemiola)" hemiola "Pi settings directory group"
assert_eq "$(stat -c %U /home/pi/hemiola)" pi "Pi settings directory owner"
[ ! -e /home/pi/hemiola/settings.yml ] || fail "postinst created settings.yml in Pi directory"

# Rerun is idempotent and leaves the first-run backup untouched.
"$postinst" configure
assert_line_count /boot/config.txt 2 "boot config idempotent"
assert_line_count /etc/modules 3 "modules idempotent"
assert_contains /boot/config.txt.bak 'existing boot setting' "boot config backup kept across rerun"
assert_not_contains /boot/config.txt.bak 'dtoverlay=dwc2' "backup kept across rerun"
assert_contains /etc/modules.bak 'existing module' "modules backup kept across rerun"
assert_not_contains /etc/modules.bak 'dwc2' "modules backup kept across rerun"

# 2. A partial fixture gets only the missing line and still backs up once.
reset_fixtures
printf 'dwc2\n' >>/etc/modules
reset_log
"$postinst" configure
assert_eq "$(grep -c '^dwc2$' /etc/modules)" 1 "existing dwc2 not duplicated"
assert_eq "$(grep -c '^libcomposite$' /etc/modules)" 1 "missing libcomposite appended"
assert_line_count /etc/modules.bak 2 "modules backup taken before partial edit"

# 2b. Retry from a partial /etc/modules state keeps an existing backup.
reset_fixtures
printf 'dwc2\n' >>/etc/modules
printf 'original backup\n' >/etc/modules.bak
reset_log
"$postinst" configure
assert_eq "$(grep -c '^dwc2$' /etc/modules)" 1 "retry does not duplicate existing dwc2"
assert_eq "$(grep -c '^libcomposite$' /etc/modules)" 1 "retry appends missing libcomposite"
assert_eq "$(cat /etc/modules.bak)" "original backup" "retry keeps existing modules backup"
assert_not_contains /etc/modules.bak 'libcomposite' "retry does not replace modules backup with edited file"

# 3. Files without a trailing newline get one before appended lines, keep
# their original last line and backup, and stay idempotent.
reset_fixtures
printf 'dtoverlay=vc4-kms-v3d' >/boot/config.txt
printf 'existing-module' >/etc/modules
rm -f /boot/config.txt.bak /etc/modules.bak
reset_log
"$postinst" configure
assert_line_count /boot/config.txt 2 "boot config without trailing newline keeps original line"
assert_eq "$(grep -c '^dtoverlay=vc4-kms-v3d$' /boot/config.txt)" 1 "boot config no-newline last line intact"
assert_eq "$(grep -c '^dtoverlay=dwc2$' /boot/config.txt)" 1 "boot config appended dtoverlay on its own line"
assert_line_count /etc/modules 3 "modules without trailing newline gain separate lines"
assert_eq "$(grep -c '^existing-module$' /etc/modules)" 1 "modules no-newline last line intact"
assert_eq "$(grep -c '^dwc2$' /etc/modules)" 1 "modules appended dwc2 on its own line"
assert_eq "$(grep -c '^libcomposite$' /etc/modules)" 1 "modules appended libcomposite on its own line"
assert_contains /boot/config.txt.bak 'dtoverlay=vc4-kms-v3d' "no-newline boot config backup holds original"
assert_not_contains /boot/config.txt.bak 'dtoverlay=dwc2' "no-newline boot config backup excludes appended line"
assert_contains /etc/modules.bak 'existing-module' "no-newline modules backup holds original"
assert_not_contains /etc/modules.bak 'dwc2' "no-newline modules backup excludes appended dwc2"
assert_not_contains /etc/modules.bak 'libcomposite' "no-newline modules backup excludes appended libcomposite"
"$postinst" configure
assert_line_count /boot/config.txt 2 "no-newline boot config idempotent"
assert_line_count /etc/modules 3 "no-newline modules idempotent"
assert_contains /boot/config.txt.bak 'dtoverlay=vc4-kms-v3d' "no-newline boot config backup kept across rerun"
assert_not_contains /boot/config.txt.bak 'dtoverlay=dwc2' "no-newline boot config backup kept across rerun"
assert_contains /etc/modules.bak 'existing-module' "no-newline modules backup kept across rerun"
assert_not_contains /etc/modules.bak 'dwc2' "no-newline modules backup kept across rerun"

# 4. Missing boot files are never created.
rm -f /boot/config.txt /boot/config.txt.bak /etc/modules /etc/modules.bak
reset_log
"$postinst" configure
[ ! -e /boot/config.txt ] || fail "postinst created missing /boot/config.txt"
[ ! -e /boot/config.txt.bak ] || fail "postinst created missing /boot/config.txt.bak"
[ ! -e /etc/modules ] || fail "postinst created missing /etc/modules"
[ ! -e /etc/modules.bak ] || fail "postinst created missing /etc/modules.bak"
pass
assert_line_count "$log" 0 "non-systemd run still skipped systemd"

# 5. Running systemd: sysusers before start, udev reload, enable and start all
# services, keeping any existing Pi settings file untouched.
reset_fixtures
reset_log
printf 'existing pi settings\n' >/home/pi/hemiola/settings.yml
mkdir -p /run/systemd/system
"$postinst" configure >"$tmp/out" 2>&1
assert_eq "$(cat /home/pi/hemiola/settings.yml)" "existing pi settings" "postinst preserves existing Pi settings"
assert_eq "$(stat -c %a /home/pi/hemiola)" 770 "Pi settings directory mode after systemd configure"
assert_eq "$(stat -c %G /home/pi/hemiola)" hemiola "Pi settings directory group after systemd configure"
assert_eq "$(stat -c %U /home/pi/hemiola)" pi "Pi settings directory owner after systemd configure"
rm -f /home/pi/hemiola/settings.yml
assert_contains "$log" 'systemd-sysusers' "postinst runs systemd-sysusers"
assert_contains "$log" 'udevadm control --reload-rules' "postinst reloads udev rules"
assert_contains "$log" 'udevadm trigger' "postinst triggers udev"
assert_contains "$log" 'systemctl daemon-reload' "postinst reloads systemd"
assert_contains "$log" 'systemctl enable hemiola-gadget.service hemiola.service hemiola-dashboard.service' "postinst enables services"
assert_contains "$log" 'systemctl start hemiola-gadget.service hemiola.service hemiola-dashboard.service' "postinst starts services"
sysusers_line="$(grep -nF 'systemd-sysusers' "$log" | head -1 | cut -d: -f1)"
start_line="$(grep -nF 'systemctl start' "$log" | head -1 | cut -d: -f1)"
daemon_line="$(grep -nF 'systemctl daemon-reload' "$log" | head -1 | cut -d: -f1)"
enable_line="$(grep -nF 'systemctl enable' "$log" | head -1 | cut -d: -f1)"
if [ "$sysusers_line" -ge "$start_line" ]; then
	fail "systemd-sysusers must run before service start"
fi
if [ "$daemon_line" -ge "$enable_line" ] || [ "$enable_line" -ge "$start_line" ]; then
	fail "systemctl daemon-reload, enable, start out of order"
fi
pass

# 6. Failed start warns with remediation commands and still exits zero.
reset_log
if ! FAIL_START=1 "$postinst" configure >"$tmp/out" 2>&1; then
	fail "postinst failed when service start failed"
fi
pass
assert_contains "$tmp/out" 'systemctl status' "start failure warns about systemctl status"
assert_contains "$tmp/out" 'journalctl -t hemiola' "start failure warns about journalctl"

# 7. prerm stops services on remove and upgrade, disables them on remove while
# the units still exist, tolerates stop and disable failures, and skips when
# systemd is not running. postinst starts them again after upgrade configure.
reset_log
if ! FAIL_STOP=1 FAIL_DISABLE=1 "$prerm" remove >"$tmp/out" 2>&1; then
	fail "prerm failed when stop or disable failed"
fi
pass
assert_contains "$log" 'systemctl stop hemiola.service' "prerm stops hemiola.service"
assert_contains "$log" 'systemctl stop hemiola-gadget.service' "prerm stops hemiola-gadget.service"
assert_contains "$log" 'systemctl stop hemiola-dashboard.service' "prerm stops hemiola-dashboard.service"
assert_contains "$log" 'systemctl disable hemiola.service hemiola-gadget.service hemiola-dashboard.service' "prerm remove disables services"
last_stop_line="$(grep -nF 'systemctl stop ' "$log" | tail -1 | cut -d: -f1)"
disable_line="$(grep -nF 'systemctl disable' "$log" | head -1 | cut -d: -f1)"
if [ "$last_stop_line" -ge "$disable_line" ]; then
	fail "prerm must stop services before disabling them"
fi
pass
reset_log
"$prerm" upgrade 0.0.0
assert_contains "$log" 'systemctl stop hemiola.service' "prerm upgrade stops hemiola.service"
assert_contains "$log" 'systemctl stop hemiola-gadget.service' "prerm upgrade stops hemiola-gadget.service"
assert_contains "$log" 'systemctl stop hemiola-dashboard.service' "prerm upgrade stops hemiola-dashboard.service"
assert_not_contains "$log" 'systemctl disable' "prerm upgrade does not disable services"
reset_log
"$postinst" configure
assert_contains "$log" 'systemctl start hemiola-gadget.service hemiola.service hemiola-dashboard.service' "postinst configure starts services after upgrade"
reset_log
rm -rf /run/systemd/system
"$prerm" remove
assert_line_count "$log" 0 "prerm skips systemd when not running"
reset_log
"$prerm" upgrade 0.0.0
assert_line_count "$log" 0 "prerm upgrade skips systemd when not running"

# 8. postrm reloads systemd on remove and purge without disabling services,
# keeps the Pi settings directory, skips when systemd is not running, and
# leaves user, boot config, modules.
if ! getent passwd hemiola >/dev/null 2>&1; then
	groupadd -r hemiola 2>/dev/null || true
	useradd -r -g hemiola -d /nonexistent -s /usr/sbin/nologin hemiola
	created_hemiola_user=yes
fi
getent passwd hemiola >/dev/null || fail "hemiola user fixture missing"
getent group hemiola >/dev/null || fail "hemiola group fixture missing"

reset_log
mkdir -p /run/systemd/system
rmdir /home/pi/hemiola
"$postrm" remove
assert_contains "$log" 'systemctl daemon-reload' "postrm remove reloads systemd"
assert_not_contains "$log" 'systemctl disable' "postrm remove does not disable services"
[ -d /home/pi/hemiola ] || fail "postrm remove did not recreate Pi settings directory"
assert_eq "$(stat -c %a /home/pi/hemiola)" 770 "Pi settings directory mode after postrm remove"
assert_eq "$(stat -c %G /home/pi/hemiola)" hemiola "Pi settings directory group after postrm remove"
assert_eq "$(stat -c %U /home/pi/hemiola)" pi "Pi settings directory owner after postrm remove"
reset_log
rmdir /home/pi/hemiola
"$postrm" purge
assert_contains "$log" 'systemctl daemon-reload' "postrm purge reloads systemd"
assert_not_contains "$log" 'systemctl disable' "postrm purge does not disable services"
[ -d /home/pi/hemiola ] || fail "postrm purge did not recreate Pi settings directory"
assert_eq "$(stat -c %a /home/pi/hemiola)" 770 "Pi settings directory mode after postrm purge"
assert_eq "$(stat -c %G /home/pi/hemiola)" hemiola "Pi settings directory group after postrm purge"
assert_eq "$(stat -c %U /home/pi/hemiola)" pi "Pi settings directory owner after postrm purge"
reset_log
rm -rf /run/systemd/system
"$postrm" remove
"$postrm" purge
assert_line_count "$log" 0 "postrm skips systemd when not running"

getent passwd hemiola >/dev/null || fail "postrm removed hemiola user"
getent group hemiola >/dev/null || fail "postrm removed hemiola group"
assert_contains /boot/config.txt 'dtoverlay=dwc2' "purge leaves boot config line"
assert_contains /etc/modules 'dwc2' "purge leaves dwc2 line"
assert_contains /etc/modules 'libcomposite' "purge leaves libcomposite line"
[ -d /home/pi/hemiola ] || fail "remove/purge removed Pi settings directory"

echo "ok: maintainer scripts ($pass_count checks)"
