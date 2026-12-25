// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/interfacefont.h"

#include <PhosphorDesign/Fonts.h>

#include <QFontDatabase>
#include <QLocale>

namespace PlasmaZones {

/// The desktop of the user and the rule of Phosphor.Design for a font. This is
/// a header because each program links Phosphor.Design in its own form, static
/// or shared, and the core library has no copy.
inline InterfaceFont::Sources interfaceFontSources()
{
    return {.usable =
                [](const QString& family) {
                    return PhosphorDesign::isInterfaceFont(family, QLocale());
                },
            .desktopFont =
                [] {
                    return QFontDatabase::systemFont(QFontDatabase::GeneralFont);
                },
            .setApplicationFont = {}};
}

} // namespace PlasmaZones
