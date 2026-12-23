# AGENTS.md

This file guides a coding agent that starts work in a fresh checkout of the
Hemiola repository. Use it to reach the native build, to find the top level
source areas, and to judge what a code change must verify. The code and the
tests are the source of truth for behavior.

Run commands from the repository root unless a command changes directory.
Build output stays out of version control.

## Commands

Use the native commands from docs/building.md to configure, build, test, and
check formatting:

```bash
cmake -B build .
cmake --build build
cd build
ctest --output-on-failure
clang-format --dry-run --Werror path/to/changed.cpp
```

The configure, build, and test steps run in order: the configure step creates
the `build` directory, the build step compiles the library, executable, and
tests, and the test step runs from inside `build`. The final line is a separate
check you run from the repository root on a changed C++ file after the build
and test sequence; the next section covers formatting in detail.

Read [docs/building.md](docs/building.md) for build dependencies and for the
Docker, sanitizer, Valgrind, cross build, and Debian package variants. The
native block above is enough for ordinary development. Use a variant when the
change touches packaging, sanitizer behavior, cross compilation, or a platform
path covered only by that build.

The first build downloads the ExternalProject dependencies. Keep build
directories and downloaded artifacts out of commits. Reuse a build directory
between runs so the dependencies stay cached.

## Formatting

Hemiola pins clang-format 22.1.5, and the Docker image installs the same
version. Format changed C++ files with that version before committing. CI does
not run clang-format or check formatting, so run the local check before you
commit.

Install the pinned version as described in the
[Formatting section of docs/building.md](docs/building.md#formatting). Activate
the virtual environment before you run clang-format.

Apply formatting to each changed C++ file:

```bash
clang-format -i path/to/changed.cpp
```

Check formatting without editing the file:

```bash
clang-format --dry-run --Werror path/to/changed.cpp
```

Run the check on every changed C++ file before you commit. The check exits
nonzero when a file needs formatting. Formatting catches style failures before
the build and test steps, so run it as part of the normal edit cycle.

## Repository map

The repository has these top level directories:

- `.github`: CI workflows and linter configuration.
- `cmake`: CMake helper modules, dependency recipes, and cross toolchain files.
- `config`: shipped default settings.
- `docker`: container definition for toolchains, sanitizers, Valgrind, and cross builds.
- `docs`: build, HID setup, and cross-compile guides.
- `hid`: USB gadget helper scripts and device-side setup files.
- `include`: public C++ headers.
- `packaging`: Debian package metadata, maintainer scripts, and man page templates.
- `scripts`: development and packaging helper scripts.
- `src`: library and executable C++ sources.
- `systemd`: service unit templates.
- `sysusers.d`: system user definition for the service.
- `tests`: unit tests, test fakes, and fixtures.
- `udev`: device rule for the gadget.

Read the relevant source and test directories before you change behavior. The
map names directories only; follow the code and the tests for local structure
and conventions.

## Verification

A code change requires a build and the tests that cover the change. Rebuild
after your edits, then run the test targets or filters that exercise the
behavior you changed.

A full ctest run is suggested, not required. When the change reaches
shared code or you are unsure which tests cover it, run:

```bash
cd build
ctest --output-on-failure
```

Reconfigure with the native commands if the build directory is missing or
stale. Finish when the build succeeds and the tests that cover the change
pass. Treat failures in those tests as failures of the change.

## Maintenance

If a change alters the build, test, or format commands in AGENTS.md, changes
the documented commands in docs/building.md or the pinned clang-format version,
adds a top-level directory, or moves or renames a directory named in the
repository map, that same change updates AGENTS.md.
