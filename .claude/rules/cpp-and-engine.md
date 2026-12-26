---
paths:
  - "**/*.h"
  - "**/*.hpp"
  - "**/*.cpp"
  - "**/CMakeLists.txt"
---

<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# C++, engine runtime and IPC conventions

## Names

| Item | Form |
| --- | --- |
| Fields of a plain struct | `camelCase`, with no prefix |
| Constants | `PascalCase` in a class, `UPPER_SNAKE` at global scope |
| Signals | Past tense, for example `layoutChanged` |
| Slots | Action verb, for example `saveLayout` |
| QML files and components | `PascalCase.qml` |
| QML ids, properties and functions | `camelCase` |

## Engine runtime and headers

- PlasmaZones code uses `namespace PlasmaZones`. The engine runtime in `phosphor-engine-libs` uses
  `namespace PhosphorEngineRuntime` (`<PhosphorEngineRuntime/X.h>`), imported via `common/engineruntimenamespace.h`.
- Always forward-declare engine runtime types inside `namespace PhosphorEngineRuntime`. Forward-declaring them inside
  `namespace PlasmaZones` defines a separate, incomplete type.
- `libs/plasmazones-core/src/core/` and `config/` hold only PlasmaZones-specific code (`supportreport`,
  `modifierutils`, `settingsvaluelabels`, config migration and `version.h`). The single-instance
  service and the translation loader are in phosphor-libs (`PhosphorIpc::SingleInstanceSocket`,
  `PhosphorPaths::loadTranslations`). `common/appidentity.h` holds the app id of the editor.
  `common/translationcatalogs.h` installs their catalogs: plasmazones, then phosphor-components.
- The settings host (`settings/host/`, namespace `Facet`) holds the navigation, the `ModuleHost`, the deep links, the
  single-instance claim and the translations of the settings app. It links only phosphor-libs and Qt, and includes no
  header of the app. Its firewall (`settings/host/cmake/SettingsHostFirewall.cmake`) fails the configure otherwise.
  The app gives it what is its own at run time (the navigator, the catalogs, the version).
- Include headers relative to each program's `src/` root (`"app/x.h"` in settings, `"host/x.h"` in daemon) and
  `"core/..."`, `"common/..."`, `"config/..."` for `plasmazones_core`.
- Forward-declare in headers. Order includes: own header, project, KDE, Qt.
- Put `PLASMAZONES_EXPORT` on public classes in `libs/plasmazones-core`. Libraries use `PHOSPHOR<LIB>_EXPORT`.
  `PLASMAZONES_EXPORT` is undefined in library headers.
- `QUuid::toString()` keeps braces everywhere except filesystem paths, which use `WithoutBraces`.
- C++ uses `PhosphorI18n::tr()`. Never use `KLocalizedString`, `i18n()` or `i18nc()` in C++.

## IPC, external D-Bus and tests

- Placement control, queries, events and the KWin compositor bridge use `PhosphorPlacementIpc` over local Unix sockets.
  `org.phosphor_works.Placement` D-Bus adaptors and XML files are retired from PlasmaZones.
- Use `QDBusConnection` only for mandatory external desktop and OS services (`org.kde.KWin`, `org.kde.kglobalaccel`,
  `org.freedesktop.systemd1`, `org.freedesktop.login1`, `org.freedesktop.Notifications`, `org.freedesktop.ScreenSaver`).
- Write Qt Test cases (`QTEST_MAIN`, `QCOMPARE`, `QVERIFY`) testing behavior over implementation. Use isolated local
  sockets in IPC tests and cover edge cases (empty zones, overlapping zones, invalid coordinates).
