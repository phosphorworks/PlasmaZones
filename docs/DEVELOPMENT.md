<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Development reference

This page documents PlasmaZones' conventions checker, pinned sibling repositories and release packaging workflows.
Developers and maintainers read it when changing dependencies, recipes, bundled data or repository rules.

## Conventions checker

`tools/check-conventions.py` enforces the repository rules that a script can check by inspection. It runs on
pre-commit for staged files (`--staged`) and in CI for the whole tree.

```bash
python3 tools/check-conventions.py              # the whole tree
python3 tools/check-conventions.py --list-rules
python3 tools/check-conventions.py --selftest
```

| Rule area | What it checks |
| --- | --- |
| Licenses | The SPDX headers and the license split |
| C++ | `PhosphorI18n::tr()` in place of `i18n()`, and `ConfigDefaults::` accessors in place of inline config paths |
| QML | `.pragma library` in the first 128 bytes of a `.js` library (`js-pragma`) |
| Text | The controlled-English writing rules on reachable user-facing text |
| Packaging | The DEP-5 copyright file (`dep5`), the archive pins and the copy of them in `nix/package.nix` (`dep-pins`, in `tools/conventions_dep_pins.py`) and recipe text (`recipe-prose`) |
| Shader packs | Consistent descriptions for chain-resolved shader parameters across packs (`tools/conventions_shared_text.py`) |

- The `dep5` and `recipe-prose` rules read `plasmazones/` in the packaging repository from
  `PLASMAZONES_PACKAGING_DIR`, else `../packaging`. A whole-tree run without either reports a finding. Pre-commit runs
  skip these rules, and CI checks out the packaging branch of the same name when one exists.
- The release recipes in the packaging repository hold no copy of the archive pins. Its release workflow writes the
  pins of the tree that it builds into them (`tools/recipe-pins.py` there), so a tag of `main` or of a release branch
  ships with its own pins. The `.copr/Makefile` of this repository does the same for COPR.
- The prose rules reach `plasmazones/data/**/*.json`, `whatsnew.json`, `tr()` and `i18n()`, settings schema
  descriptions, `.desktop` files, AppStream metadata, the Nix recipe, workflows, packaging recipes, shader pack and
  curve metadata (`pack-data-prose`), bundled layouts, scrolling templates and algorithms (`engine-data-prose`), and
  `CHANGELOG.md` entries.
- Any tracked path that a rule cannot read as text produces an `[unreadable]` finding with the errno. `--rules` does
  not disable this check.

## Pinned sibling repositories

PlasmaZones pins `phosphor-libs`, `phosphor-engine-libs`, `phosphor-components`, `phosphor-shader-packs`, the branding
release and glslang in `cmake/PlasmaZonesDependencies.cmake`. CPM fetches them into `.cache/cpm` and adds the C++
libraries as subprojects (`plasmazones_add_phosphor_libs()`, then `plasmazones_add_phosphor_engine_libs()`).
PlasmaZones installs its embedded library copy under `lib/phosphor-works/plasmazones` (`PHOSPHOR_EMBED_APP`).

### Local checkouts and pin bumps

| Repository | CMake override | Script override | CMake directory variables |
| --- | --- | --- | --- |
| `phosphor-libs` | `-DCPM_phosphor-libs_SOURCE=<abs path>` or `-DPHOSPHOR_LIBS_GIT_REF=<ref>` | `PHOSPHOR_LIBS_DIR=<checkout>` | `${phosphor-libs_SOURCE_DIR}`, `${phosphor-libs_BINARY_DIR}`, `${PHOSPHOR_LIBS_CMAKE_DIR}` |
| `phosphor-engine-libs` | `-DCPM_phosphor-engine-libs_SOURCE=<abs path>` or `-DPHOSPHOR_ENGINE_LIBS_GIT_REF=<ref>` | `PHOSPHOR_ENGINE_LIBS_DIR=<checkout>` | `${phosphor-engine-libs_SOURCE_DIR}`, `${phosphor-engine-libs_BINARY_DIR}` |
| `phosphor-shader-packs` | Pin move in `cmake/PlasmaZonesDependencies.cmake` | `PHOSPHOR_SHADER_PACKS_DIR=<checkout>` | `${PHOSPHOR_<FAMILY>_PACKS_DIR}`, `${PHOSPHOR_CURVES_DIR}` |

- After a library or pack pull request merges, move its commit, URL, file name and SHA-256 together in
  `cmake/PlasmaZonesDependencies.cmake` and the same archive in `nix/package.nix` (`workspace/tools/change pin`). The
  packaging repository needs no change. `dep-pins` flags a malformed pin, and a `nix/package.nix` that misses a pin,
  a moved Luau or jsoncons archive or an archive that no pin names.
- Scripts that inspect pinned trees without a build (`validate-json-schemas.py`, `dep-pins`, `pack-data-prose`,
  `engine-data-prose`) unpack archives into `.cache/` via `tools/pinned_phosphor_libs.py` and
  `tools/pinned_shader_packs.py` unless the matching `PHOSPHOR_*_DIR` environment variable is set.
- `${PHOSPHOR_LIBS_CMAKE_DIR}` is on `CMAKE_MODULE_PATH` and provides `PhosphorTestIsolation` and `PhosphorTestPch`.
- `phosphor-engine-libs` installs bundled layouts, algorithms and scrolling templates (`P_ENGINE_DATA_DIR` in tests)
  and builds `phosphor-pack-validate`, which PlasmaZones installs.
- `phosphor_install_shader_packs()` installs packs and curves under `share/phosphor-works/`. User copies live in
  `~/.local/share/phosphor-works/`. Each program calls `PhosphorSurfaceShaders::setSurfacePackDataSubdir()` with
  `${PHOSPHOR_SURFACE_PACKS_DATA_SUBDIR}` at startup.

### Nix and KDE Frameworks builds

- The Nix package builds the pinned `phosphor-libs` as its own derivation (`nix/phosphor-libs.nix`) and links it with
  `-DPHOSPHOR_LIBS_INSTALLED=ON`, so Qt loads the layer-shell plugin from Qt's plugin path with no embedded copy.
  `phosphor-engine-libs` and `phosphor-components` still build in-tree. Add any new `phosphor-libs` package that
  PlasmaZones links to `PLASMAZONES_PHOSPHOR_PACKAGES` in `cmake/PlasmaZonesDependencies.cmake`.
- `PLASMAZONES_USE_KDE_FRAMEWORKS=OFF` is the portable build. It disables the KWin effect, the KCM and dynamic
  workspaces while keeping KF6 `Kirigami` for the settings app. With `ON`, the build also needs `KCMUtils`,
  `GlobalAccel`, `ColorScheme` and `Config`. `Activities` is optional in both builds (`phosphor-workspaces` looks it
  up). Replaceable backends are `PhosphorConfig::IBackend`, `PhosphorShortcuts::IBackend` and `IWallpaperProvider`.

## Releases and packaging

- Arch, Debian, RPM and OBS recipes, `plasmazones-release.yml`, and `plasmazones-rebuild-watch.yml` live in
  [phosphorworks/packaging](https://github.com/phosphorworks/packaging) (`plasmazones/` and `.github/workflows/`,
  checked out as `../packaging`).
- Pushing a `v*` tag triggers `.github/workflows/release-dispatch.yml`, which runs the release workflow in `packaging`
  to build packages and publish the GitHub release.
- The COPR webhook clones this repository at each tag and runs `.copr/Makefile`, which reads the RPM spec from
  `packaging`.
- The Nix recipe and modules live in `nix/` beside `flake.nix`.
- A change that touches both PlasmaZones and `packaging` uses one branch name in both repositories. Each repository's
  CI checks out the matching branch of the other when one exists.

## Shared QML modules in the settings app

The settings app gets the shared QML modules from the libraries, never from a copy of its own. An earlier copy with a
hand-written file list and qmldir changed differently from the source and broke LayoutThumbnail→LayoutCard. The error
"X is not a type" occurred only in the settings app.

The settings app links no QML module, so that the process has one copy of each, which a control module loaded as a
plugin can import too. It loads the SHARED form of `Phosphor.Components`, `Phosphor.Design`,
`org.phosphor.zonerendering`, `org.phosphor.control`, `org.phosphor.animation` and `org.phosphor.surface` from
`<libdir>/phosphor-works/plasmazones/qml`, which the settings host adds to its import path. When PlasmaZones links an installed
phosphor-libs, the modules of phosphor-libs come from Qt's QML path. The daemon links the static modules with
`Q_IMPORT_QML_PLUGIN`.

| Build rule | Reason |
| --- | --- |
| Name a new shared module in `QML_MODULES` of `phosphor_install_embedded` in `settings/CMakeLists.txt`, and its `*QmlShared` target in the `add_dependencies` list above it. | Otherwise it is not installed, and an installed settings app cannot import it. The dependency builds it before the app, for the compiler of the app's QML and for a run from the build tree. |
| Do not link a QML module or its plugin into the settings app. The backing library of a SHARED module is correct when the app needs its C++ API, as for `org.phosphor.animation`. | A linked module is a second copy of the module's types. |
| Put `Q_IMPORT_QML_PLUGIN` (the daemon) at FILE scope. | In an anonymous namespace, the extern symbol binds internally, and the link gives an undefined reference. |

## The host tier of the settings app

The settings app has two tiers. The host tier in `settings/host/` (namespace `Facet`) is what the app needs for any
module that it shows. The shell of the PlasmaZones window in `settings/src/` and `settings/qml/` is the other tier.
It has these parts:

- the global search
- the shortcut overlay and What's New
- the simple or advanced mode and the window geometry
- the Reset and Discard of a page

The host links only phosphor-libs and Qt, and loads the shared QML modules from the import directory.

| Part of the host | What it does |
| --- | --- |
| `SettingsHost` | Holds the navigation through the `ApplicationController` of phosphor-control, the `ModuleHost` over it, and the deep links. It also loads the catalogs, names the app, picks the Qt Quick Controls style and adds the import directory. |
| `HostCommandLine` | Reads `--page`, `--setting` and `--section` into one address (`page#anchor`). The app adds its own options, such as `--check-pages`. |
| `HostLaunchController` | Acquires the per-display single-instance socket (`SingleInstanceSocket`). A second launch forwards its CLI arguments and XDG activation token and exits. |

The pages come from two control modules, which the `ModuleHost` loads as plugins:

| Module | Where | What |
| --- | --- | --- |
| `placement` | `libs/phosphor-placement-settings` of phosphor-engine-libs | The pages of the placement modes. It is the primary module, so its pages are at the top level of the sidebar. |
| `plasmazones` | `settings/modules/plasmazones/` | The About page, the notice of a stopped daemon, the Focused animation choice, and the sections that only KWin and Plasma have. Each section shows on a page of `placement` with the caption "From PlasmaZones". |

`main.cpp` makes the `ApplicationController` and the `SearchController`, and gives them to the host. The host sets up
the `ModuleHost` and starts it. During `ModuleHost::start()`, `PlasmaZonesModule::prepare()` runs config migration and
installs `PlacementSettingsHost`. It also registers the daemon header switch, the stopped-daemon notice, the 3.x page
aliases, the shortcut references, and the release notes. The `placement` module loads with its first page.
When the app ends, the host discards the staged edits before the `ApplicationController` goes. As a result, the config
backends of the modules do not save them. The window asks the user first when the user closes it.

The host resolves each address of an earlier version (`snapping-layouts`, `about`, `general#gpuDevice`) through
`ModuleHost::resolvePageAlias()`, using the aliases that `settings/modules/plasmazones/settingsaddress.cpp` registers.
The command line and the deep link of a second launch use this map.

### Run the settings app from the build tree

An installed app finds the installed modules. The build copies the modules of the build tree to
`<build>/plugins/control/`, and `PHOSPHOR_WORKS_PLUGIN_PATH` makes the app search there first:

```bash
PHOSPHOR_WORKS_PLUGIN_PATH=$PWD/build/plugins ./build/bin/plasmazones-settings
```

The plugin catalog refuses a module file that is a symbolic link, or a file or a directory that the group or others
can write. The page check (`test_settings_page_check`) runs the app in the same way.

The host firewall (`settings/host/cmake/SettingsHostFirewall.cmake`) runs at the end of each configure. The configure
fails in these cases. The error names the link or the include directory, and for a link the chain of links.

- The host links a target of the app, such as `plasmazones_core` or a page library.
- The host links a library other than phosphor-libs or Qt. This includes a shared QML module, which the host loads
  from the import directory.
- The host compiles with an include directory of the app.

| Build rule | Reason |
| --- | --- |
| Give the host what is the app's own at run time: the catalogs, the version, the navigator. | A link or an include of the app fails the firewall. |
| Keep `project()` and the empty `INCLUDE_DIRECTORIES` at the top of `settings/host/CMakeLists.txt`. | The firewall finds the app as every directory outside the project of the host. The root `CMakeLists.txt` gives every directory the include directory of the generated headers, which is the app's. |
| Before the host links a new library of phosphor-libs, add its package to `PLASMAZONES_PHOSPHOR_PACKAGES` in `cmake/PlasmaZonesDependencies.cmake`. | With `PHOSPHOR_LIBS_INSTALLED` (the Nix package), the firewall allows only the packages of that list. |
| Add a case to `test_settings_host_firewall_*` (`settings/tests/CMakeLists.txt`) when you change the rule. | Each case configures a fixture with the shape of the app, and a case that breaks the rule must fail with the firewall's message. |

## The plasmazones control module

`settings/modules/plasmazones/` builds the plugin `plasmazones` of the `control` seam of phosphor-control. It holds
what only PlasmaZones has: the About page, and the sections that it adds to pages of the `placement` module of
phosphor-engine-libs. These are the rendering device, the consent for KWin's per-output virtual desktops and the
replacement of the KWin desktop shortcuts. Each section has a staging domain over its keys in the config file that the
two modules share. `settings/modules/plasmazones/plasmazonesplacementhost.cpp` holds what PlasmaZones gives the
placement module through `PlacementSettingsHost`, and `settings/tests/module/` tests both.

| Build rule | Reason |
| --- | --- |
| Do not link `PhosphorPlacementSettings` into the plugin. A firewall (`phosphor_link_firewall`) at the end of `settings/modules/plasmazones/CMakeLists.txt` fails the configure when it does. | The two modules meet only through extension slots and the config file. |
| Translate the QML of the plugin with the `PlasmaZonesI18n` singleton, in the context `plasmazones`. | The strings go to `control-module-plasmazones_*.ts`. The module loads no catalog. Its host loads it, as the settings app does in `settings/src/main.cpp`. |
| Give the metadata (`plasmazones-module.json`) its translations through `TS_FILES` of `phosphor_add_control_module_metadata`. | The names of pages and search entries are translated at build time. |
| Keep the keys of a section in the HostSettings schema (`libs/plasmazones-core/src/common/hostsettings.cpp`). | Each domain takes the default and the validator of its keys from the schema. |

## See also

- [Build and install](BUILD.md)
- [D-Bus API](DBUS.md)
- [Dynamic per-monitor workspaces](dynamic-workspaces.md)
- [Kirigami color rules](kirigami-color-map.md)
