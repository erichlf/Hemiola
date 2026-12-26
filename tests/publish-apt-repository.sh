#!/usr/bin/env bash
# Exercise scripts/publish-apt-repository.sh build against fixture releases.
# Covers pool pruning, package indexes, Release checksums, signing, and
# rejection paths that must not create the output directory.
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
script="$repo_root/scripts/publish-apt-repository.sh"

for tool in dpkg-deb dpkg-scanpackages apt-ftparchive gpg gpgv; do
	if ! command -v "$tool" >/dev/null 2>&1; then
		echo "error: required tool not found: $tool" >&2
		exit 1
	fi
done

tmp="$(mktemp -d)"
gnupg_home="$tmp/gnupg"
cleanup() {
	GNUPGHOME="$gnupg_home" gpgconf --kill gpg-agent >/dev/null 2>&1 || true
	rm -rf "$tmp"
}
trap cleanup EXIT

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

fixtures="$tmp/fixtures"
mkdir -p "$fixtures"
for version in 0.1.0 0.2.0 0.3.0 0.4.0; do
	release_dir="$fixtures/$version"
	mkdir -p "$release_dir"
	for arch in arm64 armhf; do
		pkg_dir="$tmp/pkg-$version-$arch"
		mkdir -p "$pkg_dir/DEBIAN"
		cat >"$pkg_dir/DEBIAN/control" <<EOF
Package: hemiola
Version: ${version}-1
Architecture: $arch
Maintainer: Erich L Foster <erichlf@gmail.com>
Description: Hemiola APT fixture
EOF
		dpkg-deb --root-owner-group --build "$pkg_dir" \
			"$release_dir/hemiola_${version}-1_${arch}.deb" >/dev/null
	done
	(
		cd "$release_dir"
		sha256sum "hemiola_${version}-1_arm64.deb" "hemiola_${version}-1_armhf.deb" >SHA256SUMS
	)
done

fakebin="$tmp/bin"
mkdir -p "$fakebin"
cat >"$fakebin/gh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
if [ "${1:-}" != release ]; then
	echo "fake gh: unsupported command: ${1:-}" >&2
	exit 1
fi
case "${2:-}" in
list)
	printf 'v0.1.0\nv0.2.0\nv0.3.0\nv0.4.0\nv0.1\nnightly\n'
	;;
download)
	tag="${3:-}"
	version="${tag#v}"
	shift 3
	dir=""
	while [ "$#" -gt 0 ]; do
		case "$1" in
		--dir)
			dir="$2"
			shift 2
			;;
		--pattern)
			shift 2
			;;
		*)
			shift
			;;
		esac
	done
	if [ -z "$dir" ]; then
		echo "fake gh: missing --dir" >&2
		exit 1
	fi
	src="$FAKE_RELEASES/$version"
	if [ ! -d "$src" ]; then
		echo "fake gh: no fixture release $version" >&2
		exit 1
	fi
	mkdir -p "$dir"
	cp "$src"/* "$dir"/
	;;
*)
	echo "fake gh: unsupported release subcommand: ${2:-}" >&2
	exit 1
	;;
esac
EOF
chmod +x "$fakebin/gh"

export PATH="$fakebin:$PATH"
export FAKE_RELEASES="$fixtures"

mkdir -m 700 "$gnupg_home"
GNUPGHOME="$gnupg_home" gpg --batch --pinentry-mode loopback --passphrase '' \
	--quick-generate-key "Hemiola APT Test Key" ed25519 sign never >/dev/null 2>&1
secret_key="$(GNUPGHOME="$gnupg_home" gpg --batch --armor --export-secret-keys)"
public_key="$(GNUPGHOME="$gnupg_home" gpg --batch --armor --export)"
[ -n "$secret_key" ] || fail "failed to export test secret key"
[ -n "$public_key" ] || fail "failed to export test public key"

site="$tmp/site"
HEMIOLA_APT_SIGNING_KEY="$secret_key" "$script" build 0.4.0 "$site"

expected_pool="$(printf '%s\n' \
	hemiola_0.2.0-1_arm64.deb hemiola_0.2.0-1_armhf.deb \
	hemiola_0.3.0-1_arm64.deb hemiola_0.3.0-1_armhf.deb \
	hemiola_0.4.0-1_arm64.deb hemiola_0.4.0-1_armhf.deb | sort)"
actual_pool="$(find "$site/pool/main/h/hemiola" -mindepth 1 -maxdepth 1 -type f -printf '%f\n' | sort)"
assert_eq "$actual_pool" "$expected_pool" "pool contains only the newest three releases"
for deb in "$site/pool/main/h/hemiola"/*0.1.0*; do
	[ -e "$deb" ] || continue
	fail "pool still contains 0.1.0 deb"
done
pass

for arch in arm64 armhf; do
	packages="$site/dists/stable/main/binary-$arch/Packages"
	packages_gz="$packages.gz"
	[ -f "$packages" ] || fail "missing $packages"
	[ -f "$packages_gz" ] || fail "missing $packages_gz"
	gzip -dc "$packages_gz" | cmp -s - "$packages" ||
		fail "$packages_gz does not decompress to $packages"
	pass
	assert_eq "$(grep -c '^Package: hemiola$' "$packages")" 3 \
		"$arch Packages has three hemiola entries"
	for version in 0.2.0 0.3.0 0.4.0; do
		grep -qxF "Version: ${version}-1" "$packages" ||
			fail "$arch Packages missing version $version"
		grep -qxF "Filename: pool/main/h/hemiola/hemiola_${version}-1_${arch}.deb" "$packages" ||
			fail "$arch Packages missing filename for $version"
	done
	pass
	if grep -qF '0.1.0' "$packages"; then
		fail "$arch Packages still contains 0.1.0"
	fi
	pass
done

release="$site/dists/stable/Release"
for line in \
	'Origin: Hemiola' \
	'Suite: stable' \
	'Codename: stable' \
	'Components: main' \
	'Architectures: arm64 armhf'; do
	grep -qxF "$line" "$release" || fail "Release missing '$line'"
	pass
done
if grep -q '^Valid-Until:' "$release"; then
	fail "Release contains Valid-Until"
fi
pass
for section in MD5Sum SHA1 SHA256; do
	for path in \
		main/binary-arm64/Packages \
		main/binary-arm64/Packages.gz \
		main/binary-armhf/Packages \
		main/binary-armhf/Packages.gz; do
		awk -v section="$section" -v path="$path" '
			/^[^[:space:]]/ {
				in_section = ($0 == section ":")
				next
			}
			in_section && $NF == path { found = 1 }
			END { exit !found }
		' "$release" || fail "Release $section missing $path"
		pass
	done
done

[ -s "$site/hemiola.gpg" ] || fail "missing or empty hemiola.gpg"
pass
if head -n 1 "$site/hemiola.gpg" | grep -q 'BEGIN PGP'; then
	fail "hemiola.gpg is armored"
fi
pass
gpgv --keyring "$site/hemiola.gpg" "$site/dists/stable/InRelease" >/dev/null 2>&1 ||
	fail "gpgv rejected InRelease"
pass
gpgv --keyring "$site/hemiola.gpg" "$site/dists/stable/Release.gpg" \
	"$site/dists/stable/Release" >/dev/null 2>&1 ||
	fail "gpgv rejected Release.gpg"
pass

cat >"$fakebin/curl" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
out=""
url=""
while [ "$#" -gt 0 ]; do
	case "$1" in
	-o)
		out="$2"
		shift 2
		;;
	-H | --proto)
		shift 2
		;;
	-*)
		shift
		;;
	*)
		url="$1"
		shift
		;;
	esac
done
if [ -z "$out" ] || [ -z "$url" ]; then
	echo "fake curl: missing -o or URL" >&2
	exit 2
fi
clean="${url%%\?*}"
path="${clean#*/hemiola/}"
src="$FAKE_CURL_SITE/$path"
if [ ! -f "$src" ]; then
	echo "fake curl: 404 $path" >&2
	exit 22
fi
cp "$src" "$out"
EOF
cat >"$fakebin/apt-get" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
aptdir=""
arch=""
while [ "$#" -gt 0 ]; do
	case "$1" in
	-o)
		opt="$2"
		case "$opt" in
		Dir=*)
			aptdir="${opt#Dir=}"
			;;
		APT::Architecture=*)
			arch="${opt#APT::Architecture=}"
			;;
		esac
		shift 2
		;;
	*)
		shift
		;;
	esac
done
if [ -z "$aptdir" ] || [ -z "$arch" ]; then
	echo "fake apt-get: missing Dir or APT::Architecture" >&2
	exit 2
fi
if [ "${FAKE_APT_FAIL_ARCH:-}" = "$arch" ]; then
	echo "fake apt-get: failing $arch" >&2
	exit 100
fi
mkdir -p "$aptdir/var/lib/apt/lists"
: >"$aptdir/var/lib/apt/lists/fake_binary-${arch}_Packages"
EOF
chmod +x "$fakebin/curl" "$fakebin/apt-get"

verify_base_url='https://apt.test/hemiola/'
if ! VERIFY_ATTEMPTS=1 VERIFY_DELAY=0 FAKE_CURL_SITE="$site" \
	"$script" verify "$verify_base_url" >"$tmp/output" 2>&1; then
	fail "verify failed against valid fixture site: $(cat "$tmp/output")"
fi
pass

missing_release_gpg_site="$tmp/site-missing-release-gpg"
cp -a "$site" "$missing_release_gpg_site"
rm "$missing_release_gpg_site/dists/stable/Release.gpg"
if VERIFY_ATTEMPTS=1 VERIFY_DELAY=0 FAKE_CURL_SITE="$missing_release_gpg_site" \
	"$script" verify "$verify_base_url" >"$tmp/output" 2>&1; then
	fail "verify succeeded with missing Release.gpg"
fi
pass

corrupt_release_gpg_site="$tmp/site-corrupt-release-gpg"
cp -a "$site" "$corrupt_release_gpg_site"
printf 'corrupt release signature\n' >"$corrupt_release_gpg_site/dists/stable/Release.gpg"
if VERIFY_ATTEMPTS=1 VERIFY_DELAY=0 FAKE_CURL_SITE="$corrupt_release_gpg_site" \
	"$script" verify "$verify_base_url" >"$tmp/output" 2>&1; then
	fail "verify succeeded with corrupted Release.gpg"
fi
pass

if VERIFY_ATTEMPTS=1 VERIFY_DELAY=0 FAKE_CURL_SITE="$site" FAKE_APT_FAIL_ARCH=arm64 \
	"$script" verify "$verify_base_url" >"$tmp/output" 2>&1; then
	fail "verify succeeded when arm64 apt-get update failed"
fi
pass

expect_failure_without_output() {
	local label="$1" out="$2"
	shift 2
	if "$@" >"$tmp/output" 2>&1; then
		fail "$label: build unexpectedly succeeded"
	fi
	if [ -e "$out" ]; then
		fail "$label: left output directory behind"
	fi
	pass
}

for bad_version in v0.4.0 0.4 04.0.0; do
	out="$tmp/out-$bad_version"
	expect_failure_without_output "malformed version $bad_version" "$out" \
		env HEMIOLA_APT_SIGNING_KEY="$secret_key" "$script" build "$bad_version" "$out"
done

out="$tmp/out-missing-release"
expect_failure_without_output "missing release 0.9.9" "$out" \
	env HEMIOLA_APT_SIGNING_KEY="$secret_key" "$script" build 0.9.9 "$out"

out="$tmp/out-old-release"
expect_failure_without_output "release outside newest three 0.1.0" "$out" \
	env HEMIOLA_APT_SIGNING_KEY="$secret_key" "$script" build 0.1.0 "$out"

bad_deb_releases="$tmp/bad-deb-releases"
cp -a "$fixtures/." "$bad_deb_releases/"
printf 'corrupt deb\n' >"$bad_deb_releases/0.4.0/hemiola_0.4.0-1_arm64.deb"
out="$tmp/out-bad-deb"
expect_failure_without_output "corrupted deb" "$out" \
	env FAKE_RELEASES="$bad_deb_releases" HEMIOLA_APT_SIGNING_KEY="$secret_key" \
	"$script" build 0.4.0 "$out"

bad_sum_releases="$tmp/bad-sum-releases"
cp -a "$fixtures/." "$bad_sum_releases/"
sed -i '1s/^[0-9a-f]\{64\}/0000000000000000000000000000000000000000000000000000000000000000/' \
	"$bad_sum_releases/0.4.0/SHA256SUMS"
out="$tmp/out-bad-sum"
expect_failure_without_output "corrupted checksum file" "$out" \
	env FAKE_RELEASES="$bad_sum_releases" HEMIOLA_APT_SIGNING_KEY="$secret_key" \
	"$script" build 0.4.0 "$out"

out="$tmp/out-missing-secret"
expect_failure_without_output "missing secret" "$out" \
	env -u HEMIOLA_APT_SIGNING_KEY "$script" build 0.4.0 "$out"

out="$tmp/out-public-key"
expect_failure_without_output "public-key-only secret" "$out" \
	env HEMIOLA_APT_SIGNING_KEY="$public_key" "$script" build 0.4.0 "$out"

out="$tmp/out-garbage-secret"
expect_failure_without_output "garbage secret" "$out" \
	env HEMIOLA_APT_SIGNING_KEY="not a pgp secret key" "$script" build 0.4.0 "$out"

echo "ok: publish apt repository ($pass_count checks)"
