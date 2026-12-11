// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "plasmazones_export.h"

#include <QString>

class QFileSystemWatcher;

namespace PlasmaZones {

/// Make @p watcher watch the file @p path, so a later change shows. While the
/// file does not exist, it watches the nearest folder of the path that exists.
///
/// Call it again on each signal of the watcher. The call watches the file
/// again, because a save that renames a new file over the old one can drop
/// the watch. A folder that appears moves the watch one step closer to the
/// file. After the call, the watcher watches nothing else of this path.
PLASMAZONES_EXPORT void watchFileOrNearestFolder(QFileSystemWatcher& watcher, const QString& path);

} // namespace PlasmaZones
