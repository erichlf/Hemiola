#!/usr/bin/env bash
# Build and verify the Hemiola APT repository published on GitHub Pages.
#
# Usage: publish-apt-repository.sh build <version> <output-dir>
#        publish-apt-repository.sh verify [base-url]
set -euo pipefail

usage() {
	echo "usage: $0 build <version> <output-dir>" >&2
	echo "       $0 verify [base-url]" >&2
	exit 2
}

fail() {
	echo "error: $*" >&2
	exit 1
}

require_tool() {
	local tool
	for tool in "$@"; do
		command -v "$tool" >/dev/null 2>&1 || fail "required tool not found: $tool"
	done
}

version_re='^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$'
release_tag_re='^v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$'

work=""
cleanup() {
	if [ -n "$work" ] && [ -d "$work" ]; then
		if [ -d "$work/gnupg" ]; then
			gpgconf --homedir "$work/gnupg" --kill gpg-agent >/dev/null 2>&1 || true
		fi
		rm -rf "$work"
	fi
}

build_repository() {
	local version="$1" output_dir="$2"
	if [[ ! "$version" =~ $version_re ]]; then
		fail "invalid version '$version'; expected X.Y.Z without a leading v"
	fi
	require_tool gh dpkg-scanpackages apt-ftparchive gpg sha256sum gzip
	if [ -z "${HEMIOLA_APT_SIGNING_KEY:-}" ]; then
		fail "HEMIOLA_APT_SIGNING_KEY is not set"
	fi

	work="$(mktemp -d)"
	local gnupg="$work/gnupg"
	mkdir -m 700 "$gnupg"
	if ! printf '%s\n' "$HEMIOLA_APT_SIGNING_KEY" |
		gpg --homedir "$gnupg" --batch --import >/dev/null 2>&1; then
		fail "failed to import HEMIOLA_APT_SIGNING_KEY"
	fi
	unset HEMIOLA_APT_SIGNING_KEY
	local fingerprint
	fingerprint="$(gpg --homedir "$gnupg" --batch --with-colons --list-secret-keys 2>/dev/null |
		awk -F: '$1 == "fpr" { print $10; exit }')" # codespell:ignore fpr
	[ -n "$fingerprint" ] || fail "HEMIOLA_APT_SIGNING_KEY contains no secret key"

	local tags tag
	tags="$(gh release list --exclude-drafts --limit 100 --json tagName --jq '.[].tagName')"
	local -a versions=()
	while IFS= read -r tag; do
		if [[ "$tag" =~ $release_tag_re ]]; then
			versions+=("${tag#v}")
		fi
	done <<<"$tags"
	[ "${#versions[@]}" -gt 0 ] || fail "no published GitHub Releases found"
	local selected
	selected="$(printf '%s\n' "${versions[@]}" | sort -t. -k1,1n -k2,2n -k3,3n | tail -n 3)"
	if ! printf '%s\n' "${versions[@]}" | grep -qxF -- "$version"; then
		fail "version $version has no published GitHub Release"
	fi
	if ! printf '%s\n' "$selected" | grep -qxF -- "$version"; then
		fail "version $version is outside the newest three published releases"
	fi

	local -a selected_versions
	mapfile -t selected_versions <<<"$selected"
	local releases_dir="$work/releases"
	local v dir arch deb
	for v in "${selected_versions[@]}"; do
		dir="$releases_dir/$v"
		mkdir -p "$dir"
		gh release download "v$v" --dir "$dir" \
			--pattern "hemiola_${v}-1_arm64.deb" \
			--pattern "hemiola_${v}-1_armhf.deb" \
			--pattern SHA256SUMS
		local arm64="hemiola_${v}-1_arm64.deb"
		local armhf="hemiola_${v}-1_armhf.deb"
		local file
		for file in "$arm64" "$armhf" SHA256SUMS; do
			[ -f "$dir/$file" ] || fail "missing release asset $file for $v"
		done
		for deb in "$arm64" "$armhf"; do
			awk -v file="$deb" '
				$2 == file || $2 == "*" file { found = 1 }
				END { exit !found }
			' "$dir/SHA256SUMS" ||
				fail "SHA256SUMS for $v does not list $deb"
		done
		(cd "$dir" && sha256sum -c SHA256SUMS)
	done

	local site="$work/site"
	local pool="$site/pool/main/h/hemiola"
	mkdir -p "$pool" \
		"$site/dists/stable/main/binary-arm64" \
		"$site/dists/stable/main/binary-armhf"
	for v in "${selected_versions[@]}"; do
		cp "$releases_dir/$v/hemiola_${v}-1_arm64.deb" \
			"$releases_dir/$v/hemiola_${v}-1_armhf.deb" "$pool/"
	done
	for arch in arm64 armhf; do
		(
			cd "$site"
			dpkg-scanpackages --multiversion --arch "$arch" pool /dev/null \
				>"dists/stable/main/binary-$arch/Packages"
			gzip -9 -n -c "dists/stable/main/binary-$arch/Packages" \
				>"dists/stable/main/binary-$arch/Packages.gz"
		)
	done

	local release_tmp="$work/Release"
	(
		cd "$site"
		apt-ftparchive \
			-o APT::FTPArchive::Release::Origin=Hemiola \
			-o APT::FTPArchive::Release::Suite=stable \
			-o APT::FTPArchive::Release::Codename=stable \
			-o APT::FTPArchive::Release::Components=main \
			-o 'APT::FTPArchive::Release::Architectures=arm64 armhf' \
			release dists/stable
	) >"$release_tmp"

	local required_line
	for required_line in \
		'Origin: Hemiola' \
		'Suite: stable' \
		'Codename: stable' \
		'Components: main' \
		'Architectures: arm64 armhf'; do
		grep -qxF -- "$required_line" "$release_tmp" ||
			fail "Release is missing '$required_line'"
	done
	if grep -q '^Valid-Until:' "$release_tmp"; then
		fail "Release must not contain Valid-Until"
	fi
	local section path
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
			' "$release_tmp" || fail "Release $section is missing $path"
		done
	done
	mv "$release_tmp" "$site/dists/stable/Release"

	gpg --homedir "$gnupg" --batch --export "$fingerprint" >"$site/hemiola.gpg"
	[ -s "$site/hemiola.gpg" ] || fail "failed to export public signing key"
	gpg --homedir "$gnupg" --batch --yes --local-user "$fingerprint" \
		--armor --detach-sign --output "$site/dists/stable/Release.gpg" \
		"$site/dists/stable/Release"
	gpg --homedir "$gnupg" --batch --yes --local-user "$fingerprint" \
		--armor --clearsign --output "$site/dists/stable/InRelease" \
		"$site/dists/stable/Release"

	if [ -e "$output_dir" ] && [ ! -d "$output_dir" ]; then
		fail "output path is not a directory: $output_dir"
	fi
	if [ -d "$output_dir" ] && [ -n "$(ls -A "$output_dir")" ]; then
		fail "output directory is not empty: $output_dir"
	fi
	mkdir -p "$output_dir"
	cp -a "$site/." "$output_dir/"
}

verify_attempt() {
	local dir="$1" base_url="$2" attempt="$3"
	local query="?attempt=$attempt"
	curl -fsSL --proto '=https' --tlsv1.2 -H 'Cache-Control: no-cache' \
		-o "$dir/hemiola.gpg" "${base_url}hemiola.gpg$query" || return 1
	curl -fsSL --proto '=https' --tlsv1.2 -H 'Cache-Control: no-cache' \
		-o "$dir/InRelease" "${base_url}dists/stable/InRelease$query" || return 1
	curl -fsSL --proto '=https' --tlsv1.2 -H 'Cache-Control: no-cache' \
		-o "$dir/Release" "${base_url}dists/stable/Release$query" || return 1
	curl -fsSL --proto '=https' --tlsv1.2 -H 'Cache-Control: no-cache' \
		-o "$dir/Release.gpg" "${base_url}dists/stable/Release.gpg$query" || return 1
	gpgv --keyring "$dir/hemiola.gpg" "$dir/InRelease" || return 1
	gpgv --keyring "$dir/hemiola.gpg" "$dir/Release.gpg" "$dir/Release" || return 1

	local arch
	for arch in arm64 armhf; do
		local aptdir="$dir/apt-$arch"
		mkdir -p \
			"$aptdir/etc/apt/apt.conf.d" \
			"$aptdir/etc/apt/preferences.d" \
			"$aptdir/var/lib/apt/lists/partial" \
			"$aptdir/var/cache/apt/archives/partial" \
			"$aptdir/var/lib/dpkg" || return 1
		: >"$aptdir/var/lib/dpkg/status" || return 1
		printf 'deb [signed-by=%s] %s stable main\n' \
			"$dir/hemiola.gpg" "$base_url" >"$aptdir/etc/apt/sources.list" || return 1
		apt-get \
			-o Dir="$aptdir" \
			-o Dir::Etc::sourcelist="$aptdir/etc/apt/sources.list" \
			-o Dir::Etc::sourceparts=- \
			-o Dir::State::status="$aptdir/var/lib/dpkg/status" \
			-o APT::Architecture="$arch" \
			-o APT::Sandbox::User="$(id -un)" \
			-o Acquire::Languages=none \
			-o Debug::NoLocking=1 \
			update || return 1
		compgen -G "$aptdir/var/lib/apt/lists/*_binary-${arch}_Packages" >/dev/null || return 1
	done
	return 0
}

verify_repository() {
	local base_url="${1:-https://erichlf.github.io/hemiola/}"
	base_url="${base_url%/}/"
	require_tool curl gpgv apt-get
	local attempts="${VERIFY_ATTEMPTS:-12}"
	local delay="${VERIFY_DELAY:-15}"
	work="$(mktemp -d)"
	local attempt=1
	while [ "$attempt" -le "$attempts" ]; do
		local dir="$work/attempt-$attempt"
		mkdir -p "$dir"
		if verify_attempt "$dir" "$base_url" "$attempt"; then
			return 0
		fi
		if [ "$attempt" -lt "$attempts" ]; then
			sleep "$delay"
		fi
		attempt=$((attempt + 1))
	done
	fail "live APT repository verification failed after $attempts attempt(s)"
}

main() {
	[ "$#" -ge 1 ] || usage
	local command="$1"
	shift
	case "$command" in
	build)
		[ "$#" -eq 2 ] || usage
		build_repository "$1" "$2"
		;;
	verify)
		[ "$#" -le 1 ] || usage
		verify_repository "${1:-}"
		;;
	*) usage ;;
	esac
}

trap cleanup EXIT
main "$@"
