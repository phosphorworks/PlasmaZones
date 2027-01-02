<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- BEGIN shared: tools/sync writes this block from workspace/sync/claude-header.md. Change it there. -->
# PlasmaZones

This file has two parts. The rules that every phosphor-works repository follows come first, from the conventions of
the workspace repository, imported below. The sections after them belong to this repository only: what it is, its
layout, how to build and test it, and its own rules, code, skills and agents, and links to the other repositories.
A section here does not repeat a convention. When a section and the conventions disagree, change one of them so
that they agree.

The Claude Code tooling comes from the plugins that `.claude/settings.json` enables and `workspace/tools/setup`
installs. The `phosphor-works` plugin has the command guard, the shared skills (`phosphor-works:build`, `debug`,
`code-audit`, `record-lesson`, `new-repo`), the shared reviewers, and the lesson index, which adds the lessons that
fit each prompt.

@../workspace/claude/conventions.md
<!-- END shared -->

## Overview

PlasmaZones is the window placement app of the phosphor-works suite. It snaps, tiles and scrolls windows in KDE
Plasma on Wayland. It uses Qt 6, KDE Frameworks 6, Kirigami and C++23, and it builds on phosphor-libs,
phosphor-engine-libs, phosphor-mode-scrolling and phosphor-mode-tiling (see Other repositories).

| App ID | Program |
| --- | --- |
| `org.phosphor_works.PlasmaZones` | `plasmazonesd`, the daemon |

The daemon launches the standalone `mullion` app (`org.phosphor_works.Mullion`) to edit snapping layouts and scrolling
templates. The daemon and KCM launch the standalone `facet` app (`org.phosphor_works.Facet`) for settings, and
PlasmaZones ships its `plasmazones` control module plugin for Facet.

`plasmazonesd` exposes placement control, queries and events over local Unix sockets (`PhosphorPlacementIpc` and
`plasmazonesctl`). User docs are at [phosphor-works.org/plasmazones](https://phosphor-works.org/plasmazones/), and
issues are in [the PlasmaZones repository](https://github.com/phosphorworks/PlasmaZones/issues).

### Placement modes

Each screen, desktop and activity runs one of three placement modes:

| Mode | User action | Engine | Bundled data in phosphor-engine-libs |
| --- | --- | --- | --- |
| Snapping | Drags a window with a modifier held into a drawn zone | `phosphor-engine-libs/libs/phosphor-snap-engine` | `data/layouts` (user copies in `~/.local/share/phosphor-works/layouts/`) |
| Tiling | Automatic placement by a Luau algorithm (`phosphor-tiles`, `phosphor-scripting`) | `phosphor-mode-tiling/libs/phosphor-tile-engine` | `data/algorithms/*.luau` |
| Scrolling | Automatic columns on an endless strip | `phosphor-mode-scrolling/libs/phosphor-scroll-engine` | `data/scrolling-templates` |

- Bundled layouts, algorithms and templates live in `phosphor-engine-libs`. Change them there, then move the pin here.
- Shared placement policy lives in `libs/phosphor-engine` of `phosphor-engine-libs`. A decision in one mode never
  controls another mode, and each engine keeps its own float state (`PhosphorEngine/WindowPlacement.h`). A tiling mode
  that has no state of a window starts from the float that the user made in snapping. A cross-mode feature is complete
  only when every affected mode handles it.

## Layout

Each program has a folder named after its program without the `plasmazones-` prefix. The main daemon keeps the app
name. Code shared across programs lives in `libs/`.

| Folder | Program or library | Contents |
| --- | --- | --- |
| `plasmazones/` | `plasmazonesd` | `src/` (hosts `PhosphorPlacementIpc::PlacementIpcHost` from `phosphor-engine-libs`), `data/` (systemd unit, desktop entries, `translations/`, What's New list), `tests/` |
| `ctl/` | `plasmazonesctl` | Command-line client for placement IPC sockets (`PhosphorIpcCli`) |
| `settings/` | `plasmazones` control module | `modules/plasmazones/` (the `plasmazones` control module plugin and its `PlacementSettingsHost` bridge), `tests/` |
| `kwin-effect/` | `kwin_effect_plasmazones` | KWin effect: overlays, decorations, tab indicators and transitions |
| `kcm/` | `kcm_plasmazones_about` | System Settings module (`about/ui/` QML and `data/`) |
| `libs/plasmazones-core/` | `plasmazones_core` | `src/` (`core/`, `common/`, `config/`) shared across all programs and tools, `tests/` |
| `libs/plasmazones-test-support/` | `plasmazones_test_support` | Shared test fixtures (`helpers/`) and `cmake/PlasmaZonesTestSupport.cmake` (test isolation check) |
| `libs/plasmazones-mesh-sim/` | `plasmazones_mesh_sim` | Wobble-lattice integrator used by the KWin effect and settings preview |
| `tools/` | Developer tools and checks | `shader-render`, `settings-schema-dump`, `check-conventions.py`, `validate-json-schemas.py`, `nested-kwin/`, `plasmazones-report.sh` |
| `cmake/`, `nix/`, `.copr/` | Build and packaging | `PlasmaZonesDependencies.cmake` pins, CPack/translation helpers, Nix flake modules and COPR SRPM recipe |
| `docs/`, `LICENSES/` | Documentation and licensing | User and developer docs ([docs/README.md](docs/README.md)), license texts and `REUSE.toml` |

App icons install from the pinned `branding` release, shader packs and curves install from `phosphor-shader-packs`,
and `phosphor-pack-validate` builds from `phosphor-engine-libs`. See [docs/BUILD.md](docs/BUILD.md#build-options) for
every CMake option (`PLASMAZONES_USE_KDE_FRAMEWORKS=OFF` is the portable build).

## Build and test

```bash
../workspace/tools/run-slot cmake --workflow --preset dev                                          # configure into build/, build, test
../workspace/tools/run-slot ctest --test-dir build --output-on-failure --no-tests=error -R <name>  # one test
python3 tools/check-conventions.py                                                                 # conventions gate (pre-commit runs --staged)
```

- Run builds and test runs through `../workspace/tools/run-slot` for the slot lock and 15 GB memory cap.
- Follow `phosphor-works:build`, then `plasmazones:build`, for job counts, warning checks, glslang test
  gates, and the non-unity build check.
- [docs/BUILD.md](docs/BUILD.md) documents offline CPM archives, staging installs (`DESTDIR=/tmp/stage`), formatters
  and translation extraction (`cmake --build build --target update-ts`).
- [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md#conventions-checker) lists every rule of `tools/check-conventions.py`
  (including `dep5`, `dep-pins`, `recipe-prose`, `pack-data-prose` and `engine-data-prose`).
- CI calls the shared C++ CI with the `dev` preset plus a `PLASMAZONES_USE_KDE_FRAMEWORKS=OFF` build, JSON schema
  validation, conventions checks and `luau-analyze`.

## Rules

- **Licenses.** Programs, `libs/` and `tools/` are `GPL-3.0-or-later` (`libs/` are internal to the app).
  `cmake/PlasmaZonesDependencies.cmake` is `LGPL-2.1-or-later`. Config files are `CC0-1.0`.
  Add headerless files (JSON) to `REUSE.toml`, keep `reuse lint` green, and keep `debian/copyright` in `packaging`
  in sync (`dep5` rule).
- **User-facing text.** Controlled-English writing rules apply to all user-facing strings, JSON metadata,
  `CHANGELOG.md`, `.desktop`, AppStream, packaging recipes, shader/engine data and translations. Typographic
  separators (`%1 — %2`) and settings paths (`Settings → Snapping`) are allowed.
- **Security.** Validate user input at entry boundaries and canonicalize file paths so they cannot escape their target
  directory.
- **Settings and migrations.** Never add ad-hoc migrations or fallback reads inside one schema version. Full config,
  settings, shortcut and `ConfigSchemaVersion` migration rules live in `.claude/rules/config-and-settings.md`.

## Code

- **Architecture.** Services receive dependencies through constructors. Placement runs in `EngineRuntime` (`phosphor-engine-libs`), hosted by `plasmazonesd`; the KWin
  effect draws overlays, decorations and tab indicators. Logic stays in C++ and UI in QML via `Q_PROPERTY`. PlasmaZones
  is Wayland-only (custom layer-shell QPA plugin; XWayland windows run inside the Wayland session).
- **Path-scoped code rules.** Detailed rules load automatically when editing matching files:
  - `.claude/rules/cpp-and-engine.md`: naming, `PhosphorEngineRuntime` namespace/forward-declaration rules, include
    roots, export macros, `PhosphorI18n::tr()`, placement IPC, external D-Bus and Qt Test rules.
  - `.claude/rules/qml.md`: `qt_add_qml_module` aliases, Kirigami tokens ([docs/kirigami-color-map.md](docs/kirigami-color-map.md)),
    `QUuid` zone ids, `Accessible.name`, `.pragma library` within 128 bytes and QML i18n.
  - `.claude/rules/config-and-settings.md`: settings store, `ConfigDefaults::` keys, `HostSettings`, schema migrations
    and `PhosphorShortcuts::IBackend`.
- **Adding a setting.** Follow `plasmazones:add-setting` (six files in `phosphor-engine-libs`, then a pin bump here;
  host-only KWin/daemon settings go in `libs/plasmazones-core/src/common/hostsettings.{h,cpp}`).

## Other repositories

| Repository | Sibling path | Role |
| --- | --- | --- |
| [phosphorworks/phosphor-libs](https://github.com/phosphorworks/phosphor-libs) | `../phosphor-libs` | Rendering, layer-shell, animation, config, screens, rules and IPC |
| [phosphorworks/phosphor-engine-libs](https://github.com/phosphorworks/phosphor-engine-libs) | `../phosphor-engine-libs` | Snapping engine, `EngineRuntime`, bundled data and `phosphor-pack-validate` |
| [phosphorworks/phosphor-mode-scrolling](https://github.com/phosphorworks/phosphor-mode-scrolling) | `../phosphor-mode-scrolling` | Scrolling engine (`PhosphorScrollEngine`) and `scrolling.so` placement-engine mode plugin |
| [phosphorworks/phosphor-mode-tiling](https://github.com/phosphorworks/phosphor-mode-tiling) | `../phosphor-mode-tiling` | Tiling engine (`PhosphorTileEngine`) and `autotile.so` placement-engine mode plugin |
| [phosphorworks/phosphor-shader-packs](https://github.com/phosphorworks/phosphor-shader-packs) | `../phosphor-shader-packs` | Surface, animation, overlay and pointer shader packs and curves |
| [phosphorworks/packaging](https://github.com/phosphorworks/packaging) | `../packaging` | Arch, Debian, RPM, OBS recipes, release and KWin rebuild-watch workflows |

Build against a local library checkout with `-DCPM_<repo>_SOURCE=<abs path>` and point standalone scripts at it with
`PHOSPHOR_LIBS_DIR`, `PHOSPHOR_ENGINE_LIBS_DIR`, `PHOSPHOR_SHADER_PACKS_DIR` or `PLASMAZONES_PACKAGING_DIR`. See
[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md#pinned-sibling-repositories) for pin bumps, Nix `PHOSPHOR_LIBS_INSTALLED`,
CMake variables and release-dispatch details.
