// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "daemonwatcher.h"

#include <PhosphorIpc/IpcReconnectingClient.h>
#include <PhosphorPlacementIpc/Names.h>
#include <PhosphorPlacementIpc/PlacementTypes.h>

#include <QJsonArray>
#include <QLatin1StringView>
#include <QPointer>

#include <optional>
#include <utility>

namespace PlasmaZones {

namespace {

constexpr QLatin1StringView kPlasmaZonesHostName("plasmazones");

bool isPlasmaZonesDaemonStatus(const PhosphorPlacementIpc::PlacementStatus& status)
{
    return status.running && !status.inProcess && status.hostName == kPlasmaZonesHostName;
}

} // namespace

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
    // Subscribe to placement.statusChanged so ready() fires once a live
    // placement host owns the placement target, then query placement.status()
    // to verify that the host is the PlasmaZones daemon rather than another
    // placement host (such as an in-process compositor).
    m_client->subscribe(QString(PhosphorPlacementIpc::Target::Placement),
                        QString(PhosphorPlacementIpc::Event::StatusChanged));
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::ready, this, &DaemonWatcher::probeHost);
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::disconnected, this, [this](const QString&) {
        ++m_probeGen;
        setState(/*running=*/false, /*otherPlacementHostRunning=*/false);
    });
    m_client->start();
}

DaemonWatcher::~DaemonWatcher()
{
    ++m_probeGen;
    if (m_client) {
        m_client->disconnect(this);
        m_client->stop();
        m_client.reset();
    }
}

bool DaemonWatcher::isRunning() const
{
    return m_running;
}

bool DaemonWatcher::isOtherPlacementHostRunning() const
{
    return m_otherPlacementHostRunning;
}

void DaemonWatcher::requestQuit(PhosphorIpc::IpcClient::Callback callback)
{
    if (!m_running || !m_client) {
        return;
    }
    m_client->call(QString(PhosphorPlacementIpc::Target::Daemon), QStringLiteral("quit"), QJsonArray{},
                   std::move(callback));
}

void DaemonWatcher::probeHost()
{
    if (!m_client) {
        return;
    }
    const quint64 gen = ++m_probeGen;
    QPointer<DaemonWatcher> self(this);
    m_client->call(QString(PhosphorPlacementIpc::Target::Placement), QStringLiteral("status"), QJsonArray{},
                   [self, gen](const PhosphorIpc::IpcReply& reply) {
                       if (!self || gen != self->m_probeGen) {
                           return;
                       }
                       if (reply.isError() || !reply.result.isObject()) {
                           self->setState(/*running=*/false, /*otherPlacementHostRunning=*/false);
                           return;
                       }
                       const std::optional<PhosphorPlacementIpc::PlacementStatus> status =
                           PhosphorPlacementIpc::PlacementStatus::fromJson(reply.result.toObject());
                       if (!status || !status->running) {
                           self->setState(/*running=*/false, /*otherPlacementHostRunning=*/false);
                           return;
                       }
                       if (isPlasmaZonesDaemonStatus(*status)) {
                           self->setState(/*running=*/true, /*otherPlacementHostRunning=*/false);
                       } else {
                           self->setState(/*running=*/false, /*otherPlacementHostRunning=*/true);
                       }
                   });
}

void DaemonWatcher::setState(bool running, bool otherPlacementHostRunning)
{
    const bool runningDidChange = (m_running != running);
    const bool otherDidChange = (m_otherPlacementHostRunning != otherPlacementHostRunning);
    m_running = running;
    m_otherPlacementHostRunning = otherPlacementHostRunning;
    QPointer<DaemonWatcher> self(this);
    if (runningDidChange) {
        Q_EMIT runningChanged();
    }
    if (otherDidChange && self) {
        Q_EMIT otherPlacementHostRunningChanged();
    }
}

} // namespace PlasmaZones
