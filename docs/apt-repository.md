# Hemiola APT Repository

[Back to readme](../README.md) | [Building Hemiola](building.md) | [Setting Up HID and Running Hemiola](hid.md)

Hemiola publishes signed Debian packages for Raspberry Pi OS through a
GitHub Pages repository at `https://erichlf.github.io/Hemiola/`. Users add the
repository once, install `hemiola` with apt, and receive new versions through
`apt upgrade`. The repository reuses the debs attached to GitHub Releases; no
publish step rebuilds a package.

## Repository site

The site is served from GitHub Pages using the GitHub Actions source:

```text
https://erichlf.github.io/Hemiola/
  hemiola.gpg
  pool/main/h/hemiola/hemiola_<version>-1_arm64.deb
  pool/main/h/hemiola/hemiola_<version>-1_armhf.deb
  dists/stable/Release
  dists/stable/Release.gpg
  dists/stable/InRelease
  dists/stable/main/binary-arm64/Packages
  dists/stable/main/binary-arm64/Packages.gz
  dists/stable/main/binary-armhf/Packages
  dists/stable/main/binary-armhf/Packages.gz
```

`hemiola.gpg` is the binary, unarmored public signing key exported from the
signing secret during each publish, so the deployed key matches the key that
signs the metadata. The pool holds the debs for the newest three published
releases.

`Release` names `Origin: Hemiola`, `Suite: stable`, `Codename: stable`,
`Components: main`, and `Architectures: arm64 armhf`. It carries `MD5Sum`,
`SHA1`, and `SHA256` entries for both architectures' `Packages` and
`Packages.gz` files and contains no `Valid-Until:`. `Release.gpg` is the
armored detached signature of `Release`, and `InRelease` is the armored
clearsigned form of `Release`. One `stable` suite serves every Raspberry Pi OS
release that can install the Bullseye-built debs.

## Publish script

`scripts/publish-apt-repository.sh` builds and verifies the site:

```text
publish-apt-repository.sh build <version> <output-dir>
publish-apt-repository.sh verify [base-url]
```

`build` accepts `X.Y.Z` without a leading `v`, for example `0.1.0`, and needs
`GH_TOKEN` or `gh` authentication plus `HEMIOLA_APT_SIGNING_KEY` in the
environment. It needs `gh`, `dpkg-scanpackages`, `apt-ftparchive`, `gpg`,
`sha256sum`, and `gzip`. It lists non-draft GitHub Releases, keeps tags that
match `vX.Y.Z`, chooses the newest three by version, and rejects a version
that is malformed, has no published Release, or falls outside those newest
three. It downloads both debs and `SHA256SUMS` for each selected release and
checks every deb against that checksum file.

The script regenerates the package indices with `dpkg-scanpackages`, writes
`Release` with `apt-ftparchive`, signs `Release` twice with the imported key,
and exports the public key to `hemiola.gpg`. It copies the completed tree into
`<output-dir>` only after every check and signature succeeds; it fails if the
output directory exists and is not empty. The secret is imported into a
temporary GnuPG home inside a temporary work directory, is never printed, and
the work directory is removed on exit.

`verify` defaults to the base URL `https://erichlf.github.io/Hemiola/`. It
fetches `hemiola.gpg`, `InRelease`, `Release`, and `Release.gpg` with a
cache-busting query string, checks both signatures with `gpgv`, and for
`arm64` and `armhf` runs `apt-get update` in isolated apt directories with a
`signed-by` source for the `stable` suite, checking that the architecture's
`Packages` list file exists. It retries while Pages propagates. Override the
defaults of 12 attempts and 15 seconds with `VERIFY_ATTEMPTS` and
`VERIFY_DELAY`. A verification failure exits nonzero after the last attempt;
the deploy has already happened, so rerun the manual workflow to retry.

## Tag publish flow

Pushing a `v*` tag runs the `CMake` workflow:

1. `package` builds the `arm64` and `armhf` debs in Debian Bullseye.
2. `release` validates the tag version and creates the GitHub Release
   `vX.Y.Z` with both debs and `SHA256SUMS`.
3. `publish-apt` runs after `release` and calls the reusable workflow
   `.github/workflows/publish-apt-job.yml` with the tag name and
   `strip_v: true`. That workflow strips the leading `v`, passes the version to
   `scripts/publish-apt-repository.sh build`, uploads the `site` directory as
   the Pages artifact, deploys it, and runs the live `verify` step.

The reusable workflow holds the shared checkout, tool install, build, deploy,
and verify steps. The tag caller passes the tag name with its leading `v` and
`strip_v: true`; the manual caller passes its `version` input with the default
`strip_v: false`. Both callers grant `contents: read`, `pages: write`, and
`id-token: write` and pass `HEMIOLA_APT_SIGNING_KEY` as a workflow-call
secret. Only the tag publish job and the manual publish workflow read the
secret, and the reusable workflow exposes it only in the build step.

## Enable GitHub Pages

Enable Pages once before the first publish. In the repository settings, open
**Pages** and set **Build and deployment** -> **Source** to **GitHub Actions**.

The caller jobs declare the permissions the deployment needs: `contents: read`
for checkout and `gh release download`, `pages: write`, and `id-token: write`.
The reusable workflow's publish job uses the `github-pages` environment and
the `pages` concurrency group with `cancel-in-progress: false`, so a tag
publish and a manual publish cannot race.

## Signing key

Create one dedicated sign-only Ed25519 signing key outside CI, with no expiry
date and no passphrase. Do not reuse a personal GPG key. Run the commands in a
private temporary directory with `umask 077`, or another trusted offline
environment:

```bash
umask 077
export GNUPGHOME="$(mktemp -d)"
key_export="$(mktemp -d)"
gpg --batch --pinentry-mode loopback --passphrase '' \
  --quick-generate-key "Hemiola APT Repository Signing Key" ed25519 sign never
gpg --armor --export-secret-keys >"$key_export/hemiola-apt-signing-key.asc"
gpg --show-keys --with-fingerprint "$key_export/hemiola-apt-signing-key.asc"
```

The last command prints the public key fingerprint. Put that fingerprint in
the `Fingerprint:` value below and replace the fingerprint placeholder in
[README.md](../README.md).

Fingerprint: <HEMIOLA_APT_KEY_FINGERPRINT>

Store the contents of `$key_export/hemiola-apt-signing-key.asc` as the GitHub
Actions repository secret `HEMIOLA_APT_SIGNING_KEY` (for example, with
`gh secret set HEMIOLA_APT_SIGNING_KEY < "$key_export/hemiola-apt-signing-key.asc"`
or in **Settings** -> **Secrets and variables** -> **Actions**). Keep an
offline backup of that armored private key outside the repository, such as on
encrypted media or in a password manager. Do not commit it. As soon as the
secret and offline backup are stored, delete the export and temporary GnuPG
home:

```bash
rm -rf "$key_export" "$GNUPGHOME"
unset GNUPGHOME
```

Only the tag publish job and the manual publish workflow read
`HEMIOLA_APT_SIGNING_KEY`. The script imports it into a temporary GnuPG home,
signs the metadata, exports the public key, and deletes the temporary home on
exit.

## Manual publish workflow

Run the **Publish APT repository** workflow from the default branch through
**Actions** -> **Publish APT repository** -> **Run workflow**. Its `version`
input accepts `X.Y.Z` without a leading `v`, for example `0.1.0`. The version
must be a published GitHub Release within the newest three published
releases.

Use this workflow to recover a failed tag publish and to perform the v0.1.0
launch publish. It downloads the existing Release assets and republishes them
without recreating the GitHub Release or re-pushing the tag. Do not recreate
or re-push a tag to recover. GitHub restricts workflow dispatch to users with
write access.

## Failure recovery

If the apt publish job fails before deployment, such as from a missing or
wrong signing secret, a checksum failure, or a missing or out-of-window
version, the previously deployed signed tree stays live. Fix the cause and
run the manual publish workflow for that version.

If the job fails after deployment at the live verification step, the new tree
is already deployed. Rerun the manual publish workflow for that version to
retry the publish and verification.

## Key rotation

If the signing key is suspected to have leaked:

1. Create a new dedicated sign-only Ed25519 key outside CI using the commands
   above.
2. Replace the `HEMIOLA_APT_SIGNING_KEY` repository secret with the new
   armored private key, keep its offline backup, and retire the old key.
3. Run the manual publish workflow for the newest published version. The tree
   redeploys with the new `hemiola.gpg` and fresh signatures from the new key.
4. Replace the `Fingerprint:` value in the Signing key section and the
   fingerprint placeholder in [README.md](../README.md) with the new
   fingerprint.
5. Tell users to replace `/usr/share/keyrings/hemiola.gpg` by rerunning the
   keyring download step and then run `sudo apt update`.

Users who skip the keyring replacement fail signature checks until they
replace `/usr/share/keyrings/hemiola.gpg` and update apt.

## Pool behavior and pruning

The pool keeps the newest three published releases by version. Every publish
rebuilds the entire site tree from those three releases, so older debs are
pruned at publish time. Rollback through apt covers only that three-release
window.

There is no yank or exclude tool. Fix a bad release by publishing a newer
release; users who installed the bad version receive the fix through
`apt upgrade`. The bad version stays installable until three newer releases
push it out of the pool.

## Launch steps for v0.1.0

1. Merge this change.
2. Enable GitHub Pages with the GitHub Actions source.
3. Create the dedicated signing key, store it as
   `HEMIOLA_APT_SIGNING_KEY`, and keep the offline backup.
4. Confirm the `v0.1.0` GitHub Release exists with both debs and
   `SHA256SUMS`. The tag workflow publishes that Release; do not recreate the
   Release or re-push the `v0.1.0` tag.
5. Replace the `Fingerprint:` value in the Signing key section and the
   fingerprint placeholder in [README.md](../README.md) with the new key
   fingerprint.
6. Run the manual publish workflow with version `0.1.0` from the default
   branch.
7. Verify the live repository:
   - `https://erichlf.github.io/Hemiola/hemiola.gpg`,
     `pool/main/h/hemiola/hemiola_0.1.0-1_arm64.deb`,
     `pool/main/h/hemiola/hemiola_0.1.0-1_armhf.deb`, both architectures'
     `Packages` and `Packages.gz`, `Release`, `Release.gpg`, and `InRelease`
     all exist.
   - `gpgv --keyring hemiola.gpg InRelease` and
     `gpgv --keyring hemiola.gpg Release.gpg Release` accept the live
     metadata using the downloaded `hemiola.gpg`.
   - `gpg --show-keys --with-fingerprint hemiola.gpg` matches the `Fingerprint:`
     value in the Signing key section and the fingerprint in
     [README.md](../README.md).
   - A clean apt source with
     `deb [signed-by=/usr/share/keyrings/hemiola.gpg] https://erichlf.github.io/Hemiola/ stable main`
     passes `apt update`, and `apt-cache policy hemiola` shows `0.1.0-1` as
     the candidate for the target architecture.
8. Run the Raspberry Pi smoke tests: install and launch Hemiola from this
   repository on 64-bit Raspberry Pi OS and on a 32-bit Pi OS target, covering
   both `arm64` and `armhf`.
9. On the first release after launch, test the upgrade path before announcing
   it: install the prior version from the repository, publish the new
   release, run `apt upgrade`, and confirm the new version installs.

## Local fixture test

`tests/publish-apt-repository.sh` is a standalone test that builds fixture
releases, injects fake `gh`, `curl`, and `apt-get` commands and a temporary
Ed25519 key, runs `build 0.4.0` and `verify` against the fixture site, and
checks pool pruning, package indices, `Release` checksums, signatures,
rejection cases, and verification failure cases. It needs no GitHub access,
Pages deployment, network, or real secret. It requires `dpkg-deb`,
`dpkg-scanpackages` (`dpkg-dev`), `apt-ftparchive` (`apt-utils`), and `gnupg`
(`gpg` and `gpgv`). Run it from the repository root:

```bash
bash tests/publish-apt-repository.sh
```
