// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/interfacefont.h"
#include "common/interfacefontsources.h"

#include <QApplication>
#include <QStyle>

#include <memory>
#include <utility>

namespace PlasmaZones {

/// Apply @p font again after each change of the widget style. A new style
/// brings the fonts of the widget classes back from the platform theme, with
/// no event. QApplication deletes the old style when it takes a new one.
inline void applyAfterStyleChanges(InterfaceFont* font)
{
    QObject::connect(
        QApplication::style(), &QObject::destroyed, font,
        [font] {
            font->applyAgain();
            applyAfterStyleChanges(font);
        },
        Qt::QueuedConnection);
}

/// The interface font of a program with a QApplication. This is a header
/// because the core library, which the daemon links too, has no widgets.
inline std::unique_ptr<InterfaceFont> makeWidgetInterfaceFont(QQmlEngine& engine)
{
    InterfaceFont::Sources sources = interfaceFontSources();
    sources.setApplicationFont = [](const QFont& font) {
        QApplication::setFont(font);
    };
    auto font = std::make_unique<InterfaceFont>(engine, std::move(sources));
    applyAfterStyleChanges(font.get());
    return font;
}

} // namespace PlasmaZones
