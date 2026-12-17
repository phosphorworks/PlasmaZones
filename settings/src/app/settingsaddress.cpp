// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingsaddress.h"

#include <QLatin1Char>
#include <QStringList>

namespace PlasmaZones {

namespace {

/// The pages of the app before the module loader: the pages of the placement
/// module have the same ids in that module.
const QStringList& placementPages()
{
    static const QStringList pages{
        QStringLiteral("overview"),
        QStringLiteral("profiles"),
        QStringLiteral("general"),
        QStringLiteral("virtualscreens"),
        QStringLiteral("workspaces"),
        QStringLiteral("workspaces-behavior"),
        QStringLiteral("workspaces-named"),
        QStringLiteral("workspaces-shortcuts"),
        QStringLiteral("placement"),
        QStringLiteral("appearance"),
        QStringLiteral("decorations"),
        QStringLiteral("animations"),
        QStringLiteral("rules"),
        QStringLiteral("editor"),
        QStringLiteral("snapping"),
        QStringLiteral("tiling"),
        QStringLiteral("scrolling"),
        QStringLiteral("gestures"),
        QStringLiteral("snapping-simple"),
        QStringLiteral("snapping-layouts"),
        QStringLiteral("snapping-overlay-behavior"),
        QStringLiteral("snapping-zoneselector"),
        QStringLiteral("snapping-window-behavior"),
        QStringLiteral("snapping-config-cat"),
        QStringLiteral("snapping-ordering"),
        QStringLiteral("snapping-shortcuts"),
        QStringLiteral("tiling-simple"),
        QStringLiteral("tiling-library"),
        QStringLiteral("tiling-behavior"),
        QStringLiteral("tiling-algorithm"),
        QStringLiteral("tiling-config-cat"),
        QStringLiteral("tiling-ordering"),
        QStringLiteral("tiling-shortcuts"),
        QStringLiteral("scrolling-simple"),
        QStringLiteral("scrolling-templates"),
        QStringLiteral("scrolling-columns"),
        QStringLiteral("scrolling-tabs"),
        QStringLiteral("scrolling-window"),
        QStringLiteral("scrolling-zoneselector"),
        QStringLiteral("scrolling-config-cat"),
        QStringLiteral("scrolling-ordering"),
        QStringLiteral("scrolling-shortcuts"),
        QStringLiteral("animations-simple"),
        QStringLiteral("animations-general"),
        QStringLiteral("animations-transitions"),
        QStringLiteral("animations-motion"),
        QStringLiteral("animations-library"),
        QStringLiteral("animations-windows"),
        QStringLiteral("animations-osds"),
        QStringLiteral("animations-overlays"),
        QStringLiteral("animations-desktops"),
        QStringLiteral("animations-shell"),
        QStringLiteral("animations-scrolling"),
        QStringLiteral("animations-window-motion"),
        QStringLiteral("animations-window-dragging"),
        QStringLiteral("animations-side-panels"),
        QStringLiteral("animations-widgets"),
        QStringLiteral("animations-editor"),
        QStringLiteral("animations-presets"),
        QStringLiteral("animations-motionsets"),
        QStringLiteral("animations-shaders"),
        QStringLiteral("window-appearance"),
        QStringLiteral("decorations-surfaces"),
        QStringLiteral("decorations-library"),
        QStringLiteral("decorations-windows"),
        QStringLiteral("decorations-osds"),
        QStringLiteral("decorations-popups"),
        QStringLiteral("decorations-shell"),
        QStringLiteral("decorations-pointer"),
        QStringLiteral("decorations-sets"),
        QStringLiteral("decorations-shaders"),
        QStringLiteral("overlays"),
        QStringLiteral("overlays-appearance"),
        QStringLiteral("overlays-assignments"),
        QStringLiteral("overlays-library"),
        QStringLiteral("overlays-sets"),
        QStringLiteral("overlays-shaders"),
    };
    return pages;
}

/// The sections that the plasmazones module adds to the pages of the
/// placement module, and the anchors in them. Their anchors carry the module.
const QStringList& plasmaZonesAnchors()
{
    static const QStringList anchors{
        QStringLiteral("rendering"),
        QStringLiteral("gpuDevice"),
        QStringLiteral("workspacesKWinConsent"),
        QStringLiteral("workspacesRebindKWinShortcuts"),
        QStringLiteral("focusedMode"),
        QStringLiteral("animationFocusedMode"),
    };
    return anchors;
}

} // namespace

QString settingsAddress(const QString& address)
{
    const qsizetype hash = address.indexOf(QLatin1Char('#'));
    const QString page = hash < 0 ? address : address.left(hash);
    const QString anchor = hash < 0 ? QString() : address.mid(hash + 1);
    if (page.isEmpty() || page.contains(QLatin1Char(':')) || page.startsWith(QLatin1Char('@'))) {
        return address;
    }
    QString module;
    if (page == QLatin1String("about")) {
        module = QStringLiteral("plasmazones");
    } else if (placementPages().contains(page)) {
        module = QStringLiteral("placement");
    } else {
        return address;
    }
    QString target = module + QLatin1Char(':') + page;
    if (!anchor.isEmpty()) {
        const bool plasmaZonesAnchor = module == QLatin1String("placement") && plasmaZonesAnchors().contains(anchor);
        target += QLatin1Char('#') + (plasmaZonesAnchor ? QStringLiteral("plasmazones:") + anchor : anchor);
    }
    return target;
}

QString startAddress(const QString& requested)
{
    return requested.isEmpty() ? QStringLiteral("placement:overview") : requested;
}

} // namespace PlasmaZones
