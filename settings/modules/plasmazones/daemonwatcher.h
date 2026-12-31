// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIpc/IpcClient.h>

#include <QObject>
#include <QString>
#include <QtTypes>

#include <memory>

namespace PhosphorIpc {
class IpcReconnectingClient;
} // namespace PhosphorIpc

namespace PlasmaZones {

/// Whether the PlasmaZones daemon is reachable on the placement IPC socket.
class DaemonWatcher : public QObject
{
    Q_OBJECT

public:
    explicit DaemonWatcher(QObject* parent = nullptr);
    /// Connects to @p socketPath. An empty path leaves isRunning() and
    /// isOtherPlacementHostRunning() false.
    explicit DaemonWatcher(QString socketPath, QObject* parent = nullptr);
    ~DaemonWatcher() override;

    bool isRunning() const;
    /// True while a placement host other than the PlasmaZones daemon (such as
    /// an in-process compositor) serves the placement IPC socket.
    bool isOtherPlacementHostRunning() const;

    /// Sends daemon.quit() to the connected PlasmaZones daemon when running.
    /// Does nothing when the PlasmaZones daemon is not connected.
    void requestQuit(PhosphorIpc::IpcClient::Callback callback);

Q_SIGNALS:
    /// isRunning() changed.
    void runningChanged();
    /// isOtherPlacementHostRunning() changed.
    void otherPlacementHostRunningChanged();

private:
    void probeHost();
    void setState(bool running, bool otherPlacementHostRunning);

    quint64 m_probeGen = 0;
    bool m_running = false;
    bool m_otherPlacementHostRunning = false;
    std::unique_ptr<PhosphorIpc::IpcReconnectingClient> m_client;
};

} // namespace PlasmaZones
