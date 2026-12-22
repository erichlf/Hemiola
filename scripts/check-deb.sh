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

project_version="$(sed -n 's/^[[:space:]]*project(hemiola VERSION \([^ )]*\).*/\1/p' "$repo_root/CMakeLists.txt" | head -n 1)"
[ -n "$project_version" ] || fail "could not read project version from CMakeLists.txt"
version_re="${project_version//./\\.}"
lib_name="libhemiolalib.so.${project_version}"

[ "$(field Package)" = "hemiola" ] || fail "Package is not hemiola"
[ "$(field Version)" = "${project_version}-1" ] || fail "Version is not ${project_version}-1"
[ "$(field Architecture)" = "$expected_arch" ] || fail "Architecture is not $expected_arch"
[ "$(field Maintainer)" = "Erich L Foster <erichlf@gmail.com>" ] || fail "Maintainer mismatch"
[ "$(field Section)" = "utils" ] || fail "Section is not utils"
[ "$(field Priority)" = "optional" ] || fail "Priority is not optional"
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
    printf '%s\n' "$contents" | awk -v re="$pattern" '{
        for (i = 1; i <= NF; i++) {
            if ($i ~ re) { found = 1 }
        }
    } END { exit !found }' ||
        fail "missing file matching $label"
}

require_content "usr/bin/hemiola"
require_content "usr/bin/hemiola_usb"
require_content_regex "^\./usr/lib/(.*/)?hemiola/libhemiolalib\.so\.${version_re}\$" \
    "$lib_name under /usr/lib/**/hemiola"
require_content_regex '^\./usr/lib/(.*/)?hemiola/libhemiolalib\.so\.0$' \
    "libhemiolalib.so.0 under /usr/lib/**/hemiola"
require_content_regex '^\./usr/lib/(.*/)?hemiola/libhemiolalib\.so$' \
    "libhemiolalib.so under /usr/lib/**/hemiola"
for header in "$repo_root"/include/*.h; do
    [ -e "$header" ] || fail "no public headers in $repo_root/include"
    require_content "usr/include/$(basename "$header")"
done
require_content "lib/systemd/system/hemiola.service"
require_content "lib/systemd/system/hemiola-gadget.service"
require_content "usr/lib/sysusers.d/hemiola.conf"
require_content "usr/lib/udev/rules.d/99-hemiola.rules"
require_content "etc/hemiola/settings.yml"
require_content "usr/share/man/man1/hemiola.1.gz"
require_content "usr/share/man/man1/hemiola_usb.1.gz"
require_content "usr/share/doc/hemiola/copyright"
require_content "usr/share/doc/hemiola/changelog.Debian.gz"

control_dir="$tmp/control"
dpkg-deb --control "$deb" "$control_dir"
for script in postinst prerm postrm conffiles; do
    [ -f "$control_dir/$script" ] || fail "control archive missing $script"
done
grep -qxF '/etc/hemiola/settings.yml' "$control_dir/conffiles" ||
    fail "conffiles does not list /etc/hemiola/settings.yml"

root_dir="$tmp/root"
dpkg-deb --extract "$deb" "$root_dir"
hemiola_bin="$root_dir/usr/bin/hemiola"
[ -f "$hemiola_bin" ] || fail "missing extracted /usr/bin/hemiola"

lib_rel="$(printf '%s\n' "$contents" | awk -v suffix="/hemiola/$lib_name" '
    index($NF, "./usr/lib/") == 1 && substr($NF, length($NF) - length(suffix) + 1) == suffix {
        path = $NF
        sub(/^\.\/usr\//, "", path)
        sub(/\/hemiola\/.*$/, "", path)
        print path
        exit
    }')"
[ -n "$lib_rel" ] || fail "missing libhemiola private library directory in contents"
lib_dir="$root_dir/usr/$lib_rel/hemiola"
lib_path="$lib_dir/$lib_name"
if ! test -f "$lib_path" || test -L "$lib_path"; then
    fail "$lib_name is not a regular file"
fi
for link in libhemiolalib.so.0 libhemiolalib.so; do
    test -L "$lib_dir/$link" || fail "$link is not a symlink"
done
[ "$(readlink "$lib_dir/libhemiolalib.so.0")" = "$lib_name" ] ||
    fail "libhemiolalib.so.0 does not point to $lib_name"
[ "$(readlink "$lib_dir/libhemiolalib.so")" = "libhemiolalib.so.0" ] ||
    fail "libhemiolalib.so does not point to libhemiolalib.so.0"

for man_page in hemiola.1 hemiola_usb.1; do
    man_path="$root_dir/usr/share/man/man1/${man_page}.gz"
    [ -f "$man_path" ] || fail "missing extracted /usr/share/man/man1/${man_page}.gz"
    if ! gzip -dc "$man_path" | grep -qF "\"hemiola ${project_version}\""; then
        fail "${man_page} does not name hemiola ${project_version}"
    fi
done

soname="$(readelf -d "$lib_path" | sed -n 's/.*(SONAME).*Library soname: \[\(.*\)\]/\1/p')"
[ "$soname" = "libhemiolalib.so.0" ] || fail "SONAME is not libhemiolalib.so.0: $soname"

rpath="$(readelf -d "$hemiola_bin" | sed -n 's/.*(R\(UN\)\?PATH).*Library r\(un\)\?path: \[\(.*\)\]/\3/p')"
expected_rpath="\$ORIGIN/../${lib_rel}/hemiola"
[ "$rpath" = "$expected_rpath" ] || fail "hemiola RPATH/RUNPATH is '$rpath', expected '$expected_rpath'"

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

check_armhf_evidence() {
    local file="$1"
    local attrs line
    attrs="$(readelf -A "$file" | sed -E 's/^[[:space:]]+//; s/[[:space:]]+$//')"
    for expected in 'Tag_CPU_arch: v6' 'Tag_FP_arch: VFPv2'; do
        printf '%s\n' "$attrs" | grep -qxF "$expected" ||
            fail "$file missing exact attribute line '$expected'"
    done

    local comment gcc_lines
    comment="$(readelf -p .comment "$file" 2>/dev/null || true)"
    gcc_lines="$(printf '%s\n' "$comment" | grep -o 'GCC: .*' || true)"
    [ -n "$gcc_lines" ] || fail "$file .comment has no GCC compiler string"
    local has_debian_gcc10=0
    # Sysroot libc/libstdc++ objects carry Raspbian GCC 10 tags, while the
    # final link must still include a Debian GCC 10 tag from the toolchain.
    while IFS= read -r line; do
        case "$line" in
        'GCC: (Debian 10.'*) has_debian_gcc10=1 ;;
        'GCC: (Raspbian 10.'*) ;;
        *) fail "$file .comment compiler is not GCC 10: $line" ;;
        esac
    done <<< "$gcc_lines"
    [ "$has_debian_gcc10" -eq 1 ] || fail "$file .comment has no Debian GCC 10 compiler string"
}

check_elf "$hemiola_bin"
check_elf "$lib_path"
if [ "$expected_arch" = "armhf" ]; then
    check_armhf_evidence "$hemiola_bin"
    check_armhf_evidence "$lib_path"
fi

echo "ok: $deb ($expected_arch)"
