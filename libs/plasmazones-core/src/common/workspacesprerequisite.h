// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "plasmazones_export.h"

#include <QObject>
#include <QPointer>

class QFileSystemWatcher;

namespace PlasmaZones {

/**
 * The state that dynamic workspaces need from KWin, for a settings process:
 * KWin's per-output virtual desktops flag in kwinrc, cached and followed.
 *
 * The workspaces of the placement settings module are active when the
 * feature is on and one of these is true:
 *  - KWin's flag is on.
 *  - The user consented to turn it on (HostSettings::manageKWinPerOutputKey()).
 *
 * The settings module of PlasmaZones writes that consent on the shared config
 * document, outside the Settings of the placement module. So it calls
 * notifyConsentChanged() after each write, and changed() tells the placement
 * module to ask again.
 *
 * One object for the process, in the thread of the application. It reads
 * kwinrc when it is made and each time the file changes. KConfig replaces
 * kwinrc by renaming a new file over it, which drops an inotify watch on the
 * old file. So every change arms the watch again. The folder is watched only
 * while kwinrc does not exist, to see it appear. A build without KDE
 * Frameworks has no dynamic workspaces, so it reads and watches nothing and
 * kwinPerOutputDesktops() is false.
 */
class PLASMAZONES_EXPORT WorkspacesPrerequisite : public QObject
{
    Q_OBJECT

public:
    /// The object of the process. Made at the first call, as a child of the
    /// application, so it goes with it. Call it in the thread of the
    /// application, after the application exists.
    static WorkspacesPrerequisite& instance();

    /// KWin's per-output virtual desktops flag, as kwinrc held it at the
    /// last read. The object watches kwinrc, or while the file does not
    /// exist the nearest of its folders that exists.
    bool kwinPerOutputDesktops() const;

    /// Tell the readers that the consent key changed. Emits changed().
    void notifyConsentChanged();

Q_SIGNALS:
    /// kwinPerOutputDesktops() or the consent key changed.
    void changed();

private:
    explicit WorkspacesPrerequisite(QObject* parent);
    void armWatch();
    void reread();

    QFileSystemWatcher* m_watcher = nullptr;
    bool m_kwinPerOutputDesktops = false;
};

} // namespace PlasmaZones
