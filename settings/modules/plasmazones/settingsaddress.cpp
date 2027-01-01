// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingsaddress.h"

#include <QList>
#include <QPair>
#include <QStringList>

namespace PlasmaZones {

namespace {

/// The pages of the app before the module loader that have the same ids in the
/// placement module. That module knows the new places of its other old pages.
const QStringList& placementPages()
{
    static const QStringList pages{
        QStringLiteral("profiles"),
        QStringLiteral("general"),
        QStringLiteral("workspaces"),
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
        QStringLiteral("tiling-simple"),
        QStringLiteral("tiling-library"),
        QStringLiteral("tiling-behavior"),
        QStringLiteral("tiling-algorithm"),
        QStringLiteral("scrolling-simple"),
        QStringLiteral("scrolling-templates"),
        QStringLiteral("scrolling-columns"),
        QStringLiteral("scrolling-tabs"),
        QStringLiteral("scrolling-window"),
        QStringLiteral("scrolling-zoneselector"),
        QStringLiteral("animations-simple"),
        QStringLiteral("animations-general"),
        QStringLiteral("animations-transitions"),
        QStringLiteral("animations-motion"),
        QStringLiteral("animations-library"),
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
        {QStringLiteral("general#rendering"), QStringLiteral("placement:compatibility#plasmazones:rendering")},
        {QStringLiteral("general#gpuDevice"), QStringLiteral("placement:compatibility#plasmazones:gpuDevice")},
        {QStringLiteral("placement:general#plasmazones:rendering"),
         QStringLiteral("placement:compatibility#plasmazones:rendering")},
        {QStringLiteral("placement:general#plasmazones:gpuDevice"),
         QStringLiteral("placement:compatibility#plasmazones:gpuDevice")},
        {QStringLiteral("workspaces-behavior#workspacesKWinConsent"),
         QStringLiteral("placement:workspaces#plasmazones:workspacesKWinConsent")},
        {QStringLiteral("workspaces-behavior#workspacesRebindKWinShortcuts"),
         QStringLiteral("placement:workspaces#plasmazones:workspacesRebindKWinShortcuts")},
        {QStringLiteral("animations-windows#focusedMode"),
         QStringLiteral("placement:animations-transitions#plasmazones:focusedMode")},
        {QStringLiteral("animations-windows#animationFocusedMode"),
         QStringLiteral("placement:animations-transitions#plasmazones:animationFocusedMode")},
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
