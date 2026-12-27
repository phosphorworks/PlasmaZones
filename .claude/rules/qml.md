---
paths:
  - "**/*.qml"
  - "**/*.js"
  - "**/CMakeLists.txt"
---

<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# QML and JavaScript modules

- List every QML file in `qt_add_qml_module`. An unlisted file fails at run time with a "not a type" error.
- Keep each `settings/qml/` file's `QT_RESOURCE_ALIAS` intact via the glob next to each
  `qt_add_qml_module`.
- Use Kirigami, `QtQuick.Controls` and `QtQuick.Layouts`.
- Take colors from `Kirigami.Theme` (see `docs/kirigami-color-map.md`) and spacing from `Kirigami.Units`. Never
  hardcode color or spacing literals.
- Refer to a zone by its `QUuid` id, never by its index.
- Give every interactive element an `Accessible.name`.
- Put `.pragma library` in the first 128 bytes of every `PascalCase.js` library. `qt_add_qml_module` reads only 128
  bytes, and the `js-pragma` rule checks this.
- QML uses `i18n()` and `i18nc()` through `PhosphorLocalizedContext`.
