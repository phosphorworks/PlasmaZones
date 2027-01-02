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

PlasmaZones pins `phosphor-libs`, `phosphor-engine-libs`, `phosphor-mode-scrolling`, `phosphor-mode-tiling`,
`phosphor-components`, `phosphor-shader-packs`, the branding release and glslang in
`cmake/PlasmaZonesDependencies.cmake`. CPM fetches them into `.cache/cpm` and adds the C++ libraries as subprojects
(`plasmazones_add_phosphor_libs()`, `plasmazones_add_phosphor_engine_libs()`,
`plasmazones_add_phosphor_mode_scrolling()`, then `plasmazones_add_phosphor_mode_tiling()`). PlasmaZones installs its
embedded library copy under `lib/phosphor-works/plasmazones` (`PHOSPHOR_EMBED_APP`).

### Local checkouts and pin bumps

| Repository | CMake override | Script override | CMake directory variables |
| --- | --- | --- | --- |
| `phosphor-libs` | `-DCPM_phosphor-libs_SOURCE=<abs path>` or `-DPHOSPHOR_LIBS_GIT_REF=<ref>` | `PHOSPHOR_LIBS_DIR=<checkout>` | `${phosphor-libs_SOURCE_DIR}`, `${phosphor-libs_BINARY_DIR}`, `${PHOSPHOR_LIBS_CMAKE_DIR}` |
| `phosphor-engine-libs` | `-DCPM_phosphor-engine-libs_SOURCE=<abs path>` or `-DPHOSPHOR_ENGINE_LIBS_GIT_REF=<ref>` | `PHOSPHOR_ENGINE_LIBS_DIR=<checkout>` | `${phosphor-engine-libs_SOURCE_DIR}`, `${phosphor-engine-libs_BINARY_DIR}` |
| `phosphor-mode-scrolling` | `-DCPM_phosphor-mode-scrolling_SOURCE=<abs path>` or `-DPHOSPHOR_MODE_SCROLLING_GIT_REF=<ref>` | none | `${phosphor-mode-scrolling_SOURCE_DIR}`, `${phosphor-mode-scrolling_BINARY_DIR}` |
| `phosphor-mode-tiling` | `-DCPM_phosphor-mode-tiling_SOURCE=<abs path>` or `-DPHOSPHOR_MODE_TILING_GIT_REF=<ref>` | none | `${phosphor-mode-tiling_SOURCE_DIR}`, `${phosphor-mode-tiling_BINARY_DIR}` |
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
  `phosphor-engine-libs`, `phosphor-mode-scrolling`, `phosphor-mode-tiling` and `phosphor-components` still build
  in-tree. Add any new `phosphor-libs` package that PlasmaZones links to `PLASMAZONES_PHOSPHOR_PACKAGES` in
  `cmake/PlasmaZonesDependencies.cmake`.
- `PLASMAZONES_USE_KDE_FRAMEWORKS=OFF` is the portable build. It disables the KWin effect, the KCM and dynamic
  workspaces while keeping KF6 `Kirigami` for the `plasmazones` control module. With `ON`, the build also needs
  `KCMUtils`, `GlobalAccel`, `ColorScheme` and `Config`. `Activities` is optional in both builds (`phosphor-workspaces`
  looks it up). Replaceable backends are `PhosphorConfig::IBackend`, `PhosphorShortcuts::IBackend` and
  `IWallpaperProvider`.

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

## The plasmazones control module

`settings/modules/plasmazones/` builds the `plasmazones` plugin of the `control` seam of phosphor-control. The
standalone Facet app (`facet`) hosts the settings window and the `placement` module from phosphor-engine-libs, and
loads `plasmazones.so` as a plugin.

The module holds what only PlasmaZones has:

- The daemon header switch and stopped-daemon notice.
- The Focused animation choice, 3.x page aliases, shortcut reference provider, and release notes.
- KWin and Plasma sections: the rendering device, KWin per-output virtual desktop consent, and KWin desktop shortcut
  replacement.

Each section has a staging domain over its keys in the config file that the two modules share.
`settings/modules/plasmazones/plasmazonesplacementhost.cpp` holds what PlasmaZones gives the placement module through
`PlacementSettingsHost`, and `settings/tests/module/` tests both.

During `ModuleHost::start()`, `PlasmaZonesModule::prepare()` loads the `control-module-plasmazones` catalog and runs
config migration. It installs `PlacementSettingsHost` only when no host is installed and `HostDirectory("placement")`
resolves `plasmazones` (or no host descriptors exist).

### Run the module from the build tree

An installed Facet finds installed modules. The build copies `plasmazones.so` to `<build>/plugins/control/`, and
`PHOSPHOR_WORKS_PLUGIN_PATH` makes Facet search there first:

```bash
PHOSPHOR_WORKS_PLUGIN_PATH=$PWD/build/plugins facet --module placement
```

The plugin catalog refuses a module file that is a symbolic link, or a file or a directory that the group or others can
write.

| Build rule | Reason |
| --- | --- |
| Do not link `PhosphorPlacementSettings` into the plugin. A firewall (`phosphor_link_firewall`) at the end of `settings/modules/plasmazones/CMakeLists.txt` fails the configure when it does. | The two modules meet only through extension slots and the config file. |
| Translate the QML of the plugin with the `PlasmaZonesI18n` singleton, in the context `plasmazones`. | The strings go to `control-module-plasmazones_*.ts`. `PlasmaZonesModule::prepare()` loads the catalog on the host application. |
| Give the metadata (`plasmazones-module.json`) its translations through `TS_FILES` of `phosphor_add_control_module_metadata`. | The names of pages and search entries are translated at build time. |
| Keep the keys of a section in the HostSettings schema (`libs/plasmazones-core/src/common/hostsettings.cpp`). | Each domain takes the default and the validator of its keys from the schema. |
| Put `Q_IMPORT_QML_PLUGIN` (the daemon) at FILE scope. | In an anonymous namespace, the extern symbol binds internally, and the link gives an undefined reference. |

## See also

- [Build and install](BUILD.md)
- [D-Bus API](DBUS.md)
- [Dynamic per-monitor workspaces](dynamic-workspaces.md)
- [Kirigami color rules](kirigami-color-map.md)
