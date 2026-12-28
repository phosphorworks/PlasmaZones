// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingsaddress.h"

#include <QList>
#include <QPair>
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

/// Exact `page#anchor` aliases for sections and anchors that the plasmazones
/// module adds to pages of the placement module.
const QList<QPair<QString, QString>>& plasmaZonesExtensionAnchors()
{
    static const QList<QPair<QString, QString>> anchors{
        {QStringLiteral("general#rendering"), QStringLiteral("placement:general#plasmazones:rendering")},
        {QStringLiteral("general#gpuDevice"), QStringLiteral("placement:general#plasmazones:gpuDevice")},
        {QStringLiteral("workspaces-behavior#workspacesKWinConsent"),
         QStringLiteral("placement:workspaces-behavior#plasmazones:workspacesKWinConsent")},
        {QStringLiteral("workspaces-behavior#workspacesRebindKWinShortcuts"),
         QStringLiteral("placement:workspaces-behavior#plasmazones:workspacesRebindKWinShortcuts")},
        {QStringLiteral("animations-windows#focusedMode"),
         QStringLiteral("placement:animations-windows#plasmazones:focusedMode")},
        {QStringLiteral("animations-windows#animationFocusedMode"),
         QStringLiteral("placement:animations-windows#plasmazones:animationFocusedMode")},
    };
    return anchors;
}

} // namespace

QHash<QString, QString> plasmaZonesPageAliases()
{
    QHash<QString, QString> aliases;
    const QStringList& pages = placementPages();
    const QList<QPair<QString, QString>>& extAnchors = plasmaZonesExtensionAnchors();
    aliases.reserve(pages.size() + extAnchors.size() + 1);
    for (const QString& page : pages) {
        aliases.insert(page, QStringLiteral("placement:") + page);
    }
    aliases.insert(QStringLiteral("about"), QStringLiteral("plasmazones:about"));
    for (const auto& [alias, target] : extAnchors) {
        aliases.insert(alias, target);
    }
    return aliases;
}

} // namespace PlasmaZones
