// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

namespace PlasmaZones {

/// The address of the settings window that @p address opens. A deep link of
/// an older version names a page with no module, such as `snapping-layouts`
/// or `about`, and an anchor of a PlasmaZones section without its module,
/// such as `general#gpuDevice`. This gives each one its page in the modules:
///
/// | Old address | Address |
/// | --- | --- |
/// | `<page>[#anchor]`, a page of the placement module | `placement:<page>[#anchor]` |
/// | `about` | `plasmazones:about` |
/// | `<page>#<section>`, a section of the plasmazones module or its anchor | `placement:<page>#plasmazones:<section>` |
///
/// An address that names its module, a category node, an empty address and
/// an unknown page stay as they are.
QString settingsAddress(const QString& address);

/// The address that the window opens at its start: @p requested, the address
/// of the command line, or the overview of the placement module when the
/// command line names none.
QString startAddress(const QString& requested);

} // namespace PlasmaZones
