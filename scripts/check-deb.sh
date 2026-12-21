#!/usr/bin/env bash
# Verify a hemiola Debian package: control metadata, conffile and maintainer
# scripts, installed file layout, ELF architecture, and Bullseye version needs.
#
# Usage: check-deb.sh <path-to-deb> <amd64|arm64|armhf>
set -euo pipefail

usage() {
    echo "usage: $0 <deb> <amd64|arm64|armhf>" >&2
    exit 2
}

[ "$#" -eq 2 ] || usage
deb="$1"
expected_arch="$2"

case "$expected_arch" in
amd64 | arm64 | armhf) ;;
*) usage ;;
esac

if [ ! -f "$deb" ]; then
    echo "error: deb not found: $deb" >&2
    exit 1
fi

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

fail() {
    echo "error: $deb: $*" >&2
    exit 1
}

field() {
    dpkg-deb --field "$deb" "$1"
}

[ "$(field Package)" = "hemiola" ] || fail "Package is not hemiola"
[ "$(field Version)" = "0.0.1-1" ] || fail "Version is not 0.0.1-1"
[ "$(field Architecture)" = "$expected_arch" ] || fail "Architecture is not $expected_arch"
[ "$(field Maintainer)" = "Erich L Foster <erichlf@gmail.com>" ] || fail "Maintainer mismatch"
[ "$(field Section)" = "utils" ] || fail "Section is not utils"
[ "$(field Priority)" = "extra" ] || fail "Priority is not extra"
[ "$(field Homepage)" = "https://github.com/erichlf/Hemiola" ] || fail "Homepage mismatch"

description="$(field Description)"
[ -n "$description" ] || fail "Description is empty"
description_flat="$(printf '%s' "$description" | tr '\r\n\t' '   ' | sed -E 's/[[:space:]]+/ /g; s/^ //; s/ $//')"
case "$description_flat" in
*"Hemiola aims to turn any n-key rollover keyboard into a chordable keyboard"*) ;;
*) fail "Description missing About Hemiola summary" ;;
esac
case "$description_flat" in
*"The only physical requirements are a usb keyboard and a Raspberry Pi Zero"*) ;;
*) fail "Description missing Raspberry Pi Zero text" ;;
esac

# Bullseye versions: libc6 2.31, libstdc++6 10.2.1, libgcc-s1 10.2.1,
# libsystemd0 247.3.
declare -A bullseye_version=(
    [libc6]=2.31
    [libstdc++6]=10.2.1
    [libgcc-s1]=10.2.1
    [libsystemd0]=247.3
)
declare -A required_dep=(
    [libc6]=1
    [libstdc++6]=1
    [libgcc-s1]=1
    [libsystemd0]=1
)
declare -A seen_dep=()

depends="$(field Depends)"
[ -n "$depends" ] || fail "Depends is empty"
IFS=',' read -r -a dep_entries <<< "$depends"
for raw_entry in "${dep_entries[@]}"; do
    entry="$(printf '%s' "$raw_entry" | tr '\r\n\t' '   ' | sed 's/^[[:space:]]*//; s/[[:space:]]*$//')"
    [ -n "$entry" ] || continue
    dep_name="$(printf '%s' "$entry" | sed -E 's/^([^[:space:](]+).*/\1/; s/:any$//')"
    if [ -z "${required_dep[$dep_name]:-}" ]; then
        fail "unexpected runtime dependency: $dep_name"
    fi
    seen_dep["$dep_name"]=1
    constraint_re='\([[:space:]]*([<>=]+)[[:space:]]*([^)[:space:]]+)[[:space:]]*\)'
    if [[ "$entry" =~ $constraint_re ]]; then
        op="${BASH_REMATCH[1]}"
        wanted="${BASH_REMATCH[2]}"
        ceiling="${bullseye_version[$dep_name]}"
        case "$op" in
        ">=") dpkg --compare-versions "$wanted" le "$ceiling" || fail "$dep_name $wanted exceeds Bullseye $ceiling" ;;
        ">") dpkg --compare-versions "$wanted" lt "$ceiling" || fail "$dep_name $wanted exceeds Bullseye $ceiling" ;;
        "<=") dpkg --compare-versions "$wanted" ge "$ceiling" || fail "$dep_name constraint $wanted not met by Bullseye $ceiling" ;;
        "<") dpkg --compare-versions "$wanted" gt "$ceiling" || fail "$dep_name constraint $wanted not met by Bullseye $ceiling" ;;
        "=" | "==") dpkg --compare-versions "$wanted" eq "$ceiling" || fail "$dep_name $wanted does not match Bullseye $ceiling" ;;
        *) fail "unsupported Depends constraint: $entry" ;;
        esac
    fi
done
for dep_name in "${!required_dep[@]}"; do
    [ -n "${seen_dep[$dep_name]:-}" ] || fail "Depends missing $dep_name"
done

contents="$(dpkg-deb --contents "$deb")"
require_content() {
    local path="$1"
    printf '%s\n' "$contents" | awk -v target="./$path" '$NF == target { found = 1 } END { exit !found }' ||
        fail "missing file: /$path"
}
require_content_regex() {
    local pattern="$1" label="$2"
    printf '%s\n' "$contents" | awk -v re="$pattern" '$NF ~ re { found = 1 } END { exit !found }' ||
        fail "missing file matching $label"
}

require_content "usr/bin/hemiola"
require_content "usr/bin/hemiola_usb"
require_content_regex '^\./usr/lib/(.*/)?libhemiolalib\.so$' "libhemiolalib.so under /usr/lib"
for header in "$repo_root"/include/*.h; do
    [ -e "$header" ] || fail "no public headers in $repo_root/include"
    require_content "usr/include/$(basename "$header")"
done
require_content "usr/lib/systemd/system/hemiola.service"
require_content "usr/lib/systemd/system/hemiola-gadget.service"
require_content "usr/lib/sysusers.d/hemiola.conf"
require_content "usr/lib/udev/rules.d/99-hemiola.rules"
require_content "etc/hemiola/settings.yml"
require_content "usr/share/man/man1/hemiola.1.gz"
require_content "usr/share/man/man1/hemiola_usb.1.gz"
require_content "usr/share/doc/hemiola/copyright"
require_content "usr/share/doc/hemiola/changelog.Debian.gz"

control_dir="$tmp/control"
dpkg-deb --control "$deb" "$control_dir"
for script in postinst prerm postrm conffiles triggers; do
    [ -f "$control_dir/$script" ] || fail "control archive missing $script"
done
grep -qxF '/etc/hemiola/settings.yml' "$control_dir/conffiles" ||
    fail "conffiles does not list /etc/hemiola/settings.yml"
grep -qxF 'activate-noawait ldconfig' "$control_dir/triggers" ||
    fail "triggers does not activate the ldconfig trigger"

root_dir="$tmp/root"
dpkg-deb --extract "$deb" "$root_dir"
hemiola_bin="$root_dir/usr/bin/hemiola"
[ -f "$hemiola_bin" ] || fail "missing extracted /usr/bin/hemiola"
lib_path="$(find "$root_dir/usr/lib" -name libhemiolalib.so -print -quit)"
[ -n "$lib_path" ] || fail "missing extracted libhemiolalib.so under /usr/lib"

case "$expected_arch" in
amd64) machine_regex='^(Advanced Micro Devices X86-64|X86-64)$' ;;
arm64) machine_regex='^AArch64$' ;;
armhf) machine_regex='^ARM$' ;;
esac

version_gt() {
    local left="$1" right="$2"
    local -a a b
    IFS=. read -r -a a <<< "$left"
    IFS=. read -r -a b <<< "$right"
    local count="${#a[@]}"
    if [ "${#b[@]}" -gt "$count" ]; then
        count="${#b[@]}"
    fi
    local i x y
    for ((i = 0; i < count; i++)); do
        x="${a[i]:-0}"
        y="${b[i]:-0}"
        if ((10#$x > 10#$y)); then
            return 0
        fi
        if ((10#$x < 10#$y)); then
            return 1
        fi
    done
    return 1
}

check_elf() {
    local file="$1"
    local machine
    machine="$(readelf -h "$file" | sed -n 's/^[[:space:]]*Machine:[[:space:]]*//p')"
    [[ "$machine" =~ $machine_regex ]] || fail "wrong ELF machine for $file: $machine"

    local prefix ceiling versions version
    for spec in "GLIBC_:2.31" "GLIBCXX_:3.4.28" "CXXABI_:1.3.12"; do
        prefix="${spec%%:*}"
        ceiling="${spec#*:}"
        versions="$(readelf -V "$file" | grep -oE "${prefix}[0-9]+(\\.[0-9]+)+" | sed "s/^${prefix}//" | sort -u || true)"
        while IFS= read -r version; do
            [ -n "$version" ] || continue
            if version_gt "$version" "$ceiling"; then
                fail "$file needs ${prefix}${version} above Bullseye ceiling ${prefix}${ceiling}"
            fi
        done <<< "$versions"
    done
}

check_elf "$hemiola_bin"
check_elf "$lib_path"

echo "ok: $deb ($expected_arch)"
