// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "daemonwatcher.h"

#include <PhosphorProtocol/ServiceConstants.h>

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>

namespace PlasmaZones {

DaemonWatcher::DaemonWatcher(QObject* parent)
    : QObject(parent)
{
    const QDBusConnection bus = QDBusConnection::sessionBus();
    const QString service(PhosphorProtocol::Service::Name);
    m_watcher = new QDBusServiceWatcher(
        service, bus, QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration, this);
    connect(m_watcher, &QDBusServiceWatcher::serviceRegistered, this, [this] {
        setRunning(true);
    });
    connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        setRunning(false);
    });
    // The state now. The watcher reports only the changes from here on.
    // This is a blocking call. The bus daemon answers NameHasOwner itself, so it
    // does not wait for plasmazonesd. An asynchronous reply would show the
    // notice that PlasmaZones is not running, and let the GPU device change,
    // until the reply arrives.
    if (bus.isConnected() && bus.interface() != nullptr) {
        m_running = bus.interface()->isServiceRegistered(service).value();
    }
}

DaemonWatcher::~DaemonWatcher() = default;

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
