// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "daemoninstance.h"

#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorIpc/IpcRouter.h>

#include <QDir>
#include <QFileInfo>
#include <QLatin1Char>
#include <QLatin1String>

#include <algorithm>

namespace PlasmaZones {

QString defaultDaemonInstanceSocketPath()
{
    return PhosphorIpc::IpcRouter::displaySocketPathForApp(QStringLiteral("plasmazonesd"));
}

DaemonInstance::DaemonInstance(const QString& socketPath, QObject* parent)
    : QObject(parent)
    , m_socketPath(socketPath)
    , m_socket(std::make_unique<PhosphorIpc::SingleInstanceSocket>(socketPath))
{
    connect(m_socket.get(), &PhosphorIpc::SingleInstanceSocket::activated, this, &DaemonInstance::handleActivated);
}

DaemonInstance::~DaemonInstance() = default;

DaemonInstance::Outcome DaemonInstance::acquire(bool replace, int replaceWaitMs)
{
    if (m_socketPath.isEmpty() || !m_socketPath.startsWith(QLatin1Char('/'))) {
        qCCritical(PhosphorEngineRuntime::lcDaemon)
            << "Single-instance socket path is empty or relative:" << m_socketPath
            << "Check XDG_RUNTIME_DIR and PLASMAZONESD_SOCKET.";
        return Outcome::Error;
    }

    const QDir parentDir = QFileInfo(m_socketPath).dir();
    if (!parentDir.exists() && !parentDir.mkpath(QStringLiteral("."))) {
        qCCritical(PhosphorEngineRuntime::lcDaemon)
            << "Cannot create parent directory for single-instance socket:" << parentDir.path();
        return Outcome::Error;
    }

    using Result = PhosphorIpc::SingleInstanceSocket::Result;
    const Result initial = m_socket->acquire(0);
    if (initial == Result::Primary) {
        return Outcome::Primary;
    }
    if (initial == Result::Error) {
        qCCritical(PhosphorEngineRuntime::lcDaemon) << "Failed to acquire single-instance socket:" << m_socketPath;
        return Outcome::Error;
    }

    if (!replace) {
        qCWarning(PhosphorEngineRuntime::lcDaemon) << "Already running (instance lock held)";
        return Outcome::AlreadyRunning;
    }

    if (!m_socket->activate({QStringLiteral("--replace")}, QString())) {
        qCDebug(PhosphorEngineRuntime::lcDaemon) << "--replace: activate() received no reply from the running instance."
                                                 << "Waiting for the lock to release.";
    }

    const int waitMs = std::max(0, replaceWaitMs);
    const Result replaced = m_socket->acquire(waitMs);
    if (replaced == Result::Primary) {
        return Outcome::Primary;
    }
    if (replaced == Result::Secondary) {
        qCCritical(PhosphorEngineRuntime::lcDaemon)
            << "--replace: timed out waiting for the running instance to exit after" << waitMs << "ms:" << m_socketPath;
    } else {
        qCCritical(PhosphorEngineRuntime::lcDaemon)
            << "--replace: failed to acquire single-instance socket:" << m_socketPath;
    }
    return Outcome::Error;
}

bool DaemonInstance::isReplaceRequested() const
{
    return m_replaceRequested;
}

QString DaemonInstance::socketPath() const
{
    return m_socketPath;
}

void DaemonInstance::handleActivated(const QStringList& arguments, const QString& activationToken)
{
    Q_UNUSED(activationToken)
    if (!arguments.contains(QLatin1String("--replace"))) {
        qCWarning(PhosphorEngineRuntime::lcDaemon)
            << "Ignoring unexpected single-instance activation arguments:" << arguments;
        return;
    }
    if (m_replaceRequested) {
        qCDebug(PhosphorEngineRuntime::lcDaemon) << "Ignoring duplicate --replace request during shutdown";
        return;
    }
    m_replaceRequested = true;
    Q_EMIT replaceRequested();
}

} // namespace PlasmaZones
