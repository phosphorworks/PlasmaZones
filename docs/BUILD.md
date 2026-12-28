<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Build and install

This page tells developers and packagers how to build PlasmaZones from source, test it, run it from the build tree,
install it and update its translations. [Install](INSTALL.md) lists the software that the build needs.

## Build

Build with a preset of `CMakePresets.json`:

```bash
cmake --workflow --preset dev
```

This command configures into `build/`, builds and runs the tests. The `dev` preset is a Debug build. It is slower, but
it gives better error messages, and a failed assert stops the program. The `release`, `relwithdebinfo` and `asan`
presets build into `build-<preset>/`. Every preset turns on the tests and the developer tools.

The first configure downloads the archives that `cmake/PlasmaZonesDependencies.cmake` pins: phosphor-libs,
phosphor-engine-libs, phosphor-components, the branding release, the shader packs and, on x86-64 Linux, glslang. CPM
keeps them in `.cache/cpm`, which every build directory shares. For a build with no network, fill a directory with
`cmake -DPHOSPHOR_DEPS_FETCH=<dir> -P cmake/PlasmaZonesDependencies.cmake`, then configure with
`-DPHOSPHOR_DEPS_ARCHIVES=<dir>`.

## Build options

| Option | Default | Effect |
| --- | --- | --- |
| `PLASMAZONES_USE_KDE_FRAMEWORKS` | `ON` | Builds the KDE integration: the KWin effect, the System Settings module and dynamic workspaces. `OFF` is the portable build. |
| `PLASMAZONES_BUILD_KWIN_EFFECT` | `ON` | Builds the KWin effect, which needs KWin 6.7 or later. Only with `PLASMAZONES_USE_KDE_FRAMEWORKS`. |
| `PLASMAZONES_BUILD_TOOLS` | `OFF` | Builds the developer tools in `tools/`. |
| `PLASMAZONES_INSTALL_SHADER_RENDER_TOOL` | `OFF` | Installs `plasmazones-shader-render`. Only with `PLASMAZONES_BUILD_TOOLS`. |
| `PLASMAZONES_INSTALL_SHADER_PACKS` | `ON` | Installs the shader packs and curves. A distribution that packages phosphor-shader-packs turns it off. |
| `PLASMAZONES_UNITY_BUILD` | `ON` | In a superbuild, builds this tree and its added libraries as unity. As the top-level project, use `CMAKE_UNITY_BUILD`. |
| `PLASMAZONES_ENABLE_LTO` | `ON` | Uses link-time optimization in a `Release` build. |
| `ENABLE_PCH` | `ON` | Uses precompiled headers. The libraries read the same option. |
| `PLASMAZONES_ZSH_COMPLETION_DIR` | empty | The directory of the zsh completion script, relative to the prefix or absolute. Empty is `share/zsh/site-functions`. |
| `BUILD_TESTING` | `OFF` | Builds the tests. The presets turn it on. |

## Test

```bash
ctest --test-dir build --output-on-failure --no-tests=error
```

Each program has its tests in its own `tests/` folder: `plasmazones/tests/` (the daemon and the tests that
cross programs), `settings/tests/` and `libs/plasmazones-core/tests/`. Add a test for each new
function, and a test that finds each bug that you fix. Register it above `phosphor_apply_directory_test_isolation()`
in its `CMakeLists.txt`. The configure stops when a test runs without the isolation.

- The `shader_validate_animations`, `shader_validate_surface` and `shader_validate_pointer` tests need
  `glslangValidator` or `glslang`. On x86-64 Linux, the configure fetches it. On other systems, install the glslang
  package of your distribution.
- The `appstreamtest` test exists only when `appstreamcli` (the `appstream` package) is present at configure time.

## Run from the build tree

```bash
cmake --build build --target plasmazones-settings && PHOSPHOR_WORKS_PLUGIN_PATH=$PWD/build/plugins build/bin/plasmazones-settings
cmake --build build --target plasmazonesd && build/bin/plasmazonesd
```

Stop the installed daemon before you start one from the build tree. Only one daemon can hold the single-instance socket.

## Install

```bash
cmake --install build
```

The install rules write to the install prefix (`/usr/local` by default), so this step needs root. To check the
layout without root, stage it with `DESTDIR=/tmp/stage cmake --install build`. After an install, refresh the KDE
service cache with `sh cmake/post-install-sycoca.sh`, so that System Settings shows PlasmaZones. The distribution
packages do this step themselves.

To remove an install, run `cmake --build build --target uninstall`. It removes the files of the install manifest
and the folders that PlasmaZones made.

## Format the code

`clang-format` and `qmlformat` (from `qt6-tools`) format the code. The pre-commit hook formats the files that you
stage. To format every file:

```bash
cmake --build build --target clang-format
cmake --build build --target format-qml
```

## Update the translations

C++ uses `PhosphorI18n::tr()`, and QML uses `i18n()` through `PhosphorLocalizedContext`. After you change text that
users see, extract the strings:

```bash
cmake --build build --target update-ts
```

This command runs `lupdate` on work copies in `build/ts-work/`. Then `tools/ts-update.py` changes the committed
catalogs in `plasmazones/data/translations/` only where a message changed: it adds new messages, removes messages
that no source has any more, and updates the translator comments. A string that moves to another context or catalog keeps its translation.
Messages that stay keep their locations, because
the locations of the pinned libraries and of the build directory are different on each machine. Review the catalog
diff, and commit it. A wave of removed messages that you did not expect means that `lupdate` missed a source. The build
compiles the `.ts` files to `.qm` files and installs them. [The translations README](../plasmazones/data/translations/README.md)
tells translators how to add a language.

## Licenses

Every file that can hold a comment starts with an SPDX header. `REUSE.toml` licenses the other files, and
`LICENSES/` holds the license texts. The Debian copyright file of the packages, `plasmazones/debian/copyright` in
[phosphorworks/packaging](https://github.com/phosphorworks/packaging), declares the license and the holders of each
file. When you add a file with another license or another holder, change that file in a pull request to the
packaging repository, on a branch with the same name as your PlasmaZones branch. The CI of each repository then
checks your branch against the other one.

## See also

- [Install](INSTALL.md)
- [The phosphor-works conventions](https://github.com/phosphorworks/workspace/blob/main/claude/conventions.md)
