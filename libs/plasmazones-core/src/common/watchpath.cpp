// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/watchpath.h"

#include <QFileInfo>
#include <QFileSystemWatcher>

namespace PlasmaZones {

void watchFileOrNearestFolder(QFileSystemWatcher& watcher, const QString& path)
{
    const QString file = QFileInfo(path).absoluteFilePath();
    QString target = file;
    while (!QFileInfo::exists(target)) {
        const QString parent = QFileInfo(target).absolutePath();
        if (parent == target) {
            break;
        }
        target = parent;
    }
    // Drop the folders of the path that are no longer the target.
    for (const QString& dir : watcher.directories()) {
        const QString prefix = dir.endsWith(QLatin1Char('/')) ? dir : dir + QLatin1Char('/');
        if (dir != target && file.startsWith(prefix)) {
            watcher.removePath(dir);
        }
    }
    if (target != file && watcher.files().contains(file)) {
        watcher.removePath(file);
    }
    if (!QFileInfo::exists(target)) {
        return;
    }
    if (target == file) {
        // Watch the file again in every case. A save can rename a new file
        // over the old one. While another process holds the old file open, the
        // watch can stay listed on it, and then no later change shows.
        watcher.removePath(file);
        watcher.addPath(file);
    } else if (!watcher.directories().contains(target)) {
        watcher.addPath(target);
    }
}

} // namespace PlasmaZones
