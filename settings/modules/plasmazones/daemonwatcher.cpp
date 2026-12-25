// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "daemonwatcher.h"

#include <PhosphorIpc/IpcReconnectingClient.h>
#include <PhosphorPlacementIpc/Names.h>

#include <utility>

namespace PlasmaZones {

DaemonWatcher::DaemonWatcher(QObject* parent)
    : DaemonWatcher(PhosphorPlacementIpc::roleSocketPath(), parent)
{
}

DaemonWatcher::DaemonWatcher(QString socketPath, QObject* parent)
    : QObject(parent)
{
    if (socketPath.isEmpty()) {
        return;
    }
    m_client = std::make_unique<PhosphorIpc::IpcReconnectingClient>(std::move(socketPath), this);
    // Subscribe to placement.statusChanged so ready() fires only once a live
    // placement host accepts the connection and owns the placement target.
    m_client->subscribe(QString(PhosphorPlacementIpc::Target::Placement),
                        QString(PhosphorPlacementIpc::Event::StatusChanged));
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::ready, this, [this] {
        setRunning(true);
    });
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::disconnected, this, [this](const QString&) {
        setRunning(false);
    });
    m_client->start();
}

DaemonWatcher::~DaemonWatcher()
{
    if (m_client) {
        m_client->disconnect(this);
        m_client->stop();
    }
}

bool DaemonWatcher::isRunning() const
{
    return m_running;
}

void DaemonWatcher::setRunning(bool running)
{
    if (m_running == running) {
        return;
    }
    m_running = running;
    Q_EMIT runningChanged();
}

} // namespace PlasmaZones
