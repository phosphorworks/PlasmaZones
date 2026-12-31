// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QStringList>

namespace PlasmaZones {

/// Placement-engine host capabilities advertised by plasmazonesd.
/// Used by PlacementModePluginLoader to vet plugin metadata before dlopen and
/// reported by the generic modes IPC target.
[[nodiscard]] inline QStringList hostPlacementCapabilities()
{
    return {
        QStringLiteral("zones"),
        QStringLiteral("tiling"),
        QStringLiteral("scrolling"),
        QStringLiteral("drag-insert"),
    };
}

/// Resolve the app-private placement-engine plugin directory.
///
/// Search order:
///   1. Installed tree relative to @p applicationDir (@p relativeInstalledDir)
///   2. Uninstalled build tree sibling `../plugins/placement-engine`
///   3. Uninstalled build tree child `plugins/placement-engine`
///   4. Compiled install prefix fallback (@p fallbackInstalledDir)
[[nodiscard]] inline QString resolvePlacementPluginDir(const QString& applicationDir = {},
                                                       const QString& relativeInstalledDir = {},
                                                       const QString& fallbackInstalledDir = {})
{
    const QString appDir = applicationDir.isEmpty()
        ? (QCoreApplication::instance() ? QCoreApplication::applicationDirPath() : QString())
        : applicationDir;
    const QString relInstalled = relativeInstalledDir.isEmpty()
#ifdef PLASMAZONES_PLACEMENT_PLUGIN_REL_DIR
        ? QStringLiteral(PLASMAZONES_PLACEMENT_PLUGIN_REL_DIR)
#else
        ? QString()
#endif
        : relativeInstalledDir;
    const QString fallback = fallbackInstalledDir.isEmpty()
#ifdef PLASMAZONES_PLACEMENT_PLUGIN_DIR
        ? QStringLiteral(PLASMAZONES_PLACEMENT_PLUGIN_DIR)
#else
        ? QString()
#endif
        : fallbackInstalledDir;

    if (!appDir.isEmpty()) {
        const QDir base(QFileInfo(appDir).absoluteFilePath());
        const QStringList candidates = {
            relInstalled.isEmpty() ? QString() : QDir::cleanPath(base.filePath(relInstalled)),
            QDir::cleanPath(base.filePath(QStringLiteral("../plugins/placement-engine"))),
            QDir::cleanPath(base.filePath(QStringLiteral("plugins/placement-engine"))),
        };
        for (const QString& candidate : candidates) {
            if (!candidate.isEmpty() && QDir(candidate).exists()) {
                return candidate;
            }
        }
    }
    return fallback;
}

} // namespace PlasmaZones
