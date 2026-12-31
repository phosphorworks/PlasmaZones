// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QtTypes>

#include <functional>
#include <memory>

namespace PlasmaZones {

class DaemonWatcher;

namespace KCMConstants {
constexpr const char* SystemdServiceName = "plasmazones.service";
}

/**
 * @brief Manages the PlasmaZones daemon lifecycle (start/stop/enable/disable)
 *
 * Handles systemd service management and asynchronous placement IPC presence
 * tracking. Standalone — no dependency on KCM or D-Bus.
 */
class DaemonController : public QObject
{
    Q_OBJECT
    /// True while the PlasmaZones daemon is reachable on the placement IPC socket.
    Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)
    /// True while a placement host other than the PlasmaZones daemon serves the socket.
    Q_PROPERTY(bool otherPlacementHostRunning READ isOtherPlacementHostRunning NOTIFY otherPlacementHostRunningChanged)
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)
    Q_PROPERTY(bool workspacesAvailable READ workspacesAvailable CONSTANT)

public:
    using SystemctlCallback = std::function<void(bool success, const QString& output)>;
    using SystemctlRunner = std::function<void(const QStringList& args, SystemctlCallback callback)>;

    explicit DaemonController(QObject* parent = nullptr);
    /// Connects to @p socketPath and uses @p systemctlRunner (or the real
    /// `systemctl` binary when null). An empty socket path leaves isRunning()
    /// and isOtherPlacementHostRunning() false.
    explicit DaemonController(QString socketPath, SystemctlRunner systemctlRunner = {}, QObject* parent = nullptr);
    ~DaemonController() override;

    bool isRunning() const;
    bool isOtherPlacementHostRunning() const;
    bool isEnabled() const;
    /// True while an enable/disable chain is in flight. QML binds the
    /// daemon-toggle's `enabled` to `!busy` so a rapid re-click cannot
    /// dispatch a parallel systemctl chain on the same unit, and so the
    /// user gets visible feedback that the previous click is still
    /// landing rather than the switch silently flicking back.
    bool isBusy() const;
    bool workspacesAvailable() const;
    Q_INVOKABLE void setEnabled(bool enabled);

    Q_INVOKABLE void startDaemon();
    Q_INVOKABLE void stopDaemon();

Q_SIGNALS:
    void runningChanged();
    void otherPlacementHostRunningChanged();
    void enabledChanged();
    void busyChanged();

private:
    void refreshEnabledState();
    void setAutostart(bool enabled, std::function<void()> onComplete = nullptr);
    void setChainInFlight(bool inFlight);
    void runSystemctl(const QStringList& args, SystemctlCallback callback = nullptr);
    void runSystemctlProcess(const QStringList& args, SystemctlCallback callback);

    // m_enabled tracks the systemd "is-enabled" state of plasmazones.service
    // (the on-disk autostart symlink). m_watcher tracks placement IPC presence
    // of the PlasmaZones daemon specifically. They intentionally diverge: a
    // manually-started daemon against a disabled unit is a real configuration,
    // and the UI surfaces "enabled" and "running" as independent signals.
    bool m_enabled = false;
    // Set while an async enable/disable or legacy-unmask chain is in flight so
    // a rapid QML re-click can't fire a parallel chain on the same systemd unit
    // (parallel systemctl invocations on the same unit have undefined final
    // state). Cleared via setChainInFlight(), which also emits busyChanged() so
    // QML can disable the toggle for the chain's duration.
    bool m_chainInFlight = false;
    // PlasmaZones 3.x masked plasmazones.service on disable to block D-Bus
    // activation. Attempt unmasking once per controller instance if is-enabled
    // reports masked, so an unremovable system mask cannot cause an infinite
    // refresh loop.
    bool m_legacyUnmaskAttempted = false;
    // Active startDaemon() / stopDaemon() systemctl operations in flight.
    // Checked alongside m_chainInFlight so legacy unmask never overlaps a
    // start or stop call on the same unit.
    int m_activeLifecycleOps = 0;
    quint64 m_startGen = 0;
    quint64 m_stopGen = 0;
    quint64 m_enabledGen = 0;
    SystemctlRunner m_systemctlRunner;
    std::unique_ptr<DaemonWatcher> m_watcher;
};

} // namespace PlasmaZones
