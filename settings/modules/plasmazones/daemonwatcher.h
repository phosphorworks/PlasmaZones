// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>

#include <memory>

namespace PhosphorIpc {
class IpcReconnectingClient;
} // namespace PhosphorIpc

namespace PlasmaZones {

/// Whether a placement host is reachable on the placement IPC socket.
class DaemonWatcher : public QObject
{
    Q_OBJECT

public:
    explicit DaemonWatcher(QObject* parent = nullptr);
    /// Connects to @p socketPath. An empty path leaves isRunning() false.
    explicit DaemonWatcher(QString socketPath, QObject* parent = nullptr);
    ~DaemonWatcher() override;

    bool isRunning() const;

Q_SIGNALS:
    /// isRunning() changed.
    void runningChanged();

private:
    void setRunning(bool running);

    std::unique_ptr<PhosphorIpc::IpcReconnectingClient> m_client;
    bool m_running = false;
};

} // namespace PlasmaZones
