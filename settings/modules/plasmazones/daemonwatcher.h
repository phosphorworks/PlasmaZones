// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>

class QDBusServiceWatcher;

namespace PlasmaZones {

/// Whether plasmazonesd is on the session bus (PhosphorProtocol::Service::Name).
class DaemonWatcher : public QObject
{
    Q_OBJECT

public:
    explicit DaemonWatcher(QObject* parent = nullptr);
    ~DaemonWatcher() override;

    bool isRunning() const;

Q_SIGNALS:
    /// isRunning() changed.
    void runningChanged();

private:
    void setRunning(bool running);

    QDBusServiceWatcher* m_watcher = nullptr;
    bool m_running = false;
};

} // namespace PlasmaZones
