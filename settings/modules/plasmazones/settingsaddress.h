// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QHash>
#include <QString>

namespace PlasmaZones {

/// PlasmaZones 3.x legacy page and `page#anchor` alias table registered with
/// PhosphorControl::ModulePrepareContext::registerPageAliases():
///
/// | Old address | Target |
/// | --- | --- |
/// | `<page>`, a page of the placement module | `placement:<page>` |
/// | `about` | `plasmazones:about` |
/// | `<page>#<section>`, a PlasmaZones extension or anchor | `placement:<page>#plasmazones:<section>` |
///
/// ModuleHost::resolvePageAlias() checks exact `page#anchor` matches first,
/// then maps the page part before `#` while preserving any remaining anchor.
[[nodiscard]] QHash<QString, QString> plasmaZonesPageAliases();

} // namespace PlasmaZones
