// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/workspacesprerequisite.h"

#include "common/kwinperoutputdesktops.h"
#include "common/watchpath.h"

#include <QCoreApplication>
#include <QFileSystemWatcher>
#include <QStandardPaths>

namespace PlasmaZones {

namespace {

/// The kwinrc that the user of this session edits. KWin's per-output switch
/// in System Settings writes here, and so does the daemon once the user
/// consented.
QString userKWinConfigPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QLatin1Char('/')
        + kwinConfigFileName();
}

/// The object of the process. A QPointer, so a new application gets a new
/// object after the old one went with its application.
QPointer<WorkspacesPrerequisite>& processInstance()
{
    static QPointer<WorkspacesPrerequisite> instance;
    return instance;
}

} // namespace

WorkspacesPrerequisite& WorkspacesPrerequisite::instance()
{
    QPointer<WorkspacesPrerequisite>& instance = processInstance();
    if (!instance) {
        // Without the application the object has no owner, and its watch no
        // event loop.
        if (QCoreApplication::instance() == nullptr) {
            qFatal("WorkspacesPrerequisite::instance() needs a QCoreApplication");
        }
        instance = new WorkspacesPrerequisite(QCoreApplication::instance());
    }
    return *instance;
}

WorkspacesPrerequisite::WorkspacesPrerequisite(QObject* parent)
    : QObject(parent)
{
#ifdef PLASMAZONES_USE_KDE_FRAMEWORKS
    m_watcher = new QFileSystemWatcher(this);
    const auto onTouched = [this] {
        armWatch();
        reread();
    };
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, onTouched);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, onTouched);
    armWatch();
    m_kwinPerOutputDesktops = kwinPerOutputVirtualDesktopsEnabled();
#endif
}

bool WorkspacesPrerequisite::kwinPerOutputDesktops() const
{
    return m_kwinPerOutputDesktops;
}

void WorkspacesPrerequisite::notifyConsentChanged()
{
    Q_EMIT changed();
}

void WorkspacesPrerequisite::armWatch()
{
    watchFileOrNearestFolder(*m_watcher, userKWinConfigPath());
}

void WorkspacesPrerequisite::reread()
{
    const bool enabled = kwinPerOutputVirtualDesktopsEnabled();
    if (enabled == m_kwinPerOutputDesktops) {
        return;
    }
    m_kwinPerOutputDesktops = enabled;
    Q_EMIT changed();
}

} // namespace PlasmaZones
