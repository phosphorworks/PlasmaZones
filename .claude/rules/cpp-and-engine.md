---
paths:
  - "**/*.h"
  - "**/*.hpp"
  - "**/*.cpp"
  - "**/CMakeLists.txt"
---

<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# C++, engine runtime and D-Bus conventions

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
  `modifierutils`, `dbusvariantutils`, `settingsvaluelabels`, config migration and `version.h`). The single-instance
  service and the translation loader are in phosphor-libs (`PhosphorDBus::SingleInstanceService`,
  `PhosphorPaths::loadTranslations`). `common/appidentity.h` holds the app id of the editor.
  `common/translationcatalogs.h` installs their catalogs: plasmazones, then phosphor-components.
- The settings host (`settings/host/`, namespace `Facet`) holds the navigation, the `ModuleHost`, the deep links, the
  single-instance claim and the translations of the settings app. It links only phosphor-libs and Qt, and includes no
  header of the app. Its firewall (`settings/host/cmake/SettingsHostFirewall.cmake`) fails the configure otherwise.
  The app gives it what is its own at run time (the navigator, the catalogs, the version).
- Include headers relative to each program's `src/` root (`"pages/x.h"` in settings, `"host/x.h"` in daemon) and
  `"core/..."`, `"common/..."`, `"config/..."` for `plasmazones_core`.
- Forward-declare in headers. Order includes: own header, project, KDE, Qt.
- Put `PLASMAZONES_EXPORT` on public classes in `libs/plasmazones-core`. `plasmazones_shaderpreview` and
  `plasmazones_dbus` define their own export macros. Libraries use `PHOSPHOR<LIB>_EXPORT`; `PLASMAZONES_EXPORT` is
  undefined in library headers.
- `QUuid::toString()` keeps braces everywhere except filesystem paths, which use `WithoutBraces`.
- C++ uses `PhosphorI18n::tr()`. Never use `KLocalizedString`, `i18n()` or `i18nc()` in C++.

## D-Bus and tests

- Daemon adaptors in `plasmazones/src/dbus` are hand-written `QDBusAbstractAdaptor` subclasses. Keep them synchronized
  with `plasmazones/data/dbus/*.xml`. Only shell service libraries generate adaptors with `qt6_add_dbus_adaptor()`.
- Use `QDBusConnection::sessionBus()` and `QVariantMap` for complex payloads.
- Write Qt Test cases (`QTEST_MAIN`, `QCOMPARE`, `QVERIFY`) testing behavior over implementation. Mock D-Bus in daemon
  tests and cover edge cases (empty zones, overlapping zones, invalid coordinates).
