// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QtGlobal>

#include <memory>
#include <optional>

class QDBusServiceWatcher;

namespace PlasmaZones {

/**
 * @brief Configurable D-Bus endpoints for SessionLockMonitor.
 *
 * Empty bus names select QDBusConnection::sessionBus() and
 * QDBusConnection::systemBus(). Tests inject private bus names and unique
 * service names so probes stay isolated from the host session.
 */
struct SessionLockMonitorOptions
{
    QString sessionBusName = {};
    QString systemBusName = {};
    QString screenSaverService = QStringLiteral("org.freedesktop.ScreenSaver");
    QString screenSaverPath = QStringLiteral("/org/freedesktop/ScreenSaver");
    QString screenSaverInterface = QStringLiteral("org.freedesktop.ScreenSaver");
    QString login1Service = QStringLiteral("org.freedesktop.login1");
    QString login1Path = QStringLiteral("/org/freedesktop/login1");
    QString login1ManagerInterface = QStringLiteral("org.freedesktop.login1.Manager");
    QString login1SessionInterface = QStringLiteral("org.freedesktop.login1.Session");
    std::optional<QString> sessionIdOverride = std::nullopt;
    std::optional<quint32> pidOverride = std::nullopt;
};

/**
 * @brief Monitors session lock state over D-Bus without blocking the loop.
 *
 * Combines org.freedesktop.ScreenSaver on the session bus and
 * org.freedesktop.login1 on the system bus. Fails closed before start() and
 * while initial probes run.
 */
class SessionLockMonitor : public QObject
{
    Q_OBJECT

public:
    using Options = SessionLockMonitorOptions;

    explicit SessionLockMonitor(Options options = {}, QObject* parent = nullptr);
    ~SessionLockMonitor() override;

    /// Start async probes and signal subscriptions. Calling while running is a no-op.
    void start();

    /// Drop D-Bus subscriptions, ignore late replies, and return to locked state.
    void stop();

    /// Return the combined session lock state. Starts true until initial probes settle.
    [[nodiscard]] bool isLocked() const;

Q_SIGNALS:
    /// Notify listeners when isLocked() changes.
    void lockedChanged(bool locked);

private Q_SLOTS:
    void onScreenSaverActiveChanged(bool active);
    void onScreenSaverOwnerChanged(const QString& service, const QString& oldOwner, const QString& newOwner);
    void onLogin1OwnerChanged(const QString& service, const QString& oldOwner, const QString& newOwner);
    void onLogin1PropertiesChanged(const QString& interfaceName, const QVariantMap& changedProperties,
                                   const QStringList& invalidatedProperties);
    void onLogin1Lock();
    void onLogin1Unlock();

private:
    enum class SourceState {
        Probing,
        Unavailable,
        Unlocked,
        Locked,
    };

    void teardown();
    void startScreenSaver();
    void probeScreenSaver();
    void handleScreenSaverUnregistered();
    void startLogin1();
    void resolveLogin1Session();
    void resolveLogin1SessionByPid(quint32 pid, bool triedAuto, quint64 resolveSeq);
    void resolveLogin1AutoSession(quint64 resolveSeq);
    void handleLogin1ResolveError(const QString& step, const QString& errorName, const QString& errorMessage,
                                  bool absenceError);
    void attachLogin1Session(const QString& sessionPath);
    void disconnectLogin1SessionSignals();
    void queryLogin1LockedHint();
    [[nodiscard]] bool computeEffectiveLocked() const;
    void updateLockedState();

    Options m_options;
    std::unique_ptr<QDBusServiceWatcher> m_screenSaverWatcher;
    std::unique_ptr<QDBusServiceWatcher> m_login1Watcher;
    QString m_login1SessionPath;
    quint64 m_generation = 0;
    quint64 m_screenSaverProbeSeq = 0;
    quint64 m_login1ResolveSeq = 0;
    quint64 m_login1ProbeSeq = 0;
    SourceState m_screenSaverState = SourceState::Probing;
    SourceState m_login1State = SourceState::Probing;
    bool m_running = false;
    bool m_locked = true;
    bool m_loggedNoLockService = false;
    bool m_screenSaverSignalConnected = false;
    bool m_login1PropsConnected = false;
    bool m_login1LockConnected = false;
    bool m_login1UnlockConnected = false;
};

} // namespace PlasmaZones
