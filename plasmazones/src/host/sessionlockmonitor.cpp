// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sessionlockmonitor.h"

#include "common/engineruntimenamespace.h"

#include <PhosphorEngineRuntime/Logging.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QMetaType>
#include <QVariant>

#include <utility>

namespace PlasmaZones {

namespace {
const QString kActiveChangedSignal = QStringLiteral("ActiveChanged");
const QString kGetActiveMethod = QStringLiteral("GetActive");
const QString kGetSessionMethod = QStringLiteral("GetSession");
const QString kGetSessionByPidMethod = QStringLiteral("GetSessionByPID");
const QString kAutoSessionId = QStringLiteral("auto");
const QString kDBusPropertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");
const QString kPropertiesGetMethod = QStringLiteral("Get");
const QString kPropertiesChangedSignal = QStringLiteral("PropertiesChanged");
const QString kLockedHintProperty = QStringLiteral("LockedHint");
const QString kLockSignal = QStringLiteral("Lock");
const QString kUnlockSignal = QStringLiteral("Unlock");

QDBusConnection resolveSessionBus(const SessionLockMonitor::Options& options)
{
    return options.sessionBusName.isEmpty() ? QDBusConnection::sessionBus() : QDBusConnection(options.sessionBusName);
}

QDBusConnection resolveSystemBus(const SessionLockMonitor::Options& options)
{
    return options.systemBusName.isEmpty() ? QDBusConnection::systemBus() : QDBusConnection(options.systemBusName);
}

bool isServiceMissingError(const QDBusError& err)
{
    return err.type() == QDBusError::ServiceUnknown
        || err.name() == QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner");
}

bool isAbsenceError(const QDBusError& err)
{
    switch (err.type()) {
    case QDBusError::ServiceUnknown:
    case QDBusError::UnknownObject:
    case QDBusError::UnknownInterface:
    case QDBusError::UnknownMethod:
    case QDBusError::UnknownProperty:
        return true;
    default:
        break;
    }
    return err.name() == QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner");
}

bool isLogin1SessionAbsenceError(const QDBusError& err)
{
    return isAbsenceError(err) || err.name() == QLatin1String("org.freedesktop.login1.NoSessionForPID")
        || err.name() == QLatin1String("org.freedesktop.login1.NoSuchSession");
}

std::optional<bool> extractBoolProperty(const QVariant& raw)
{
    QVariant unwrapped = raw;
    if (unwrapped.userType() == qMetaTypeId<QDBusVariant>()) {
        unwrapped = unwrapped.value<QDBusVariant>().variant();
    }
    if (unwrapped.typeId() != QMetaType::Bool) {
        return std::nullopt;
    }
    return unwrapped.toBool();
}
} // namespace

SessionLockMonitor::SessionLockMonitor(Options options, QObject* parent)
    : QObject(parent)
    , m_options(std::move(options))
{
}

SessionLockMonitor::~SessionLockMonitor()
{
    teardown();
}

void SessionLockMonitor::start()
{
    if (m_running) {
        return;
    }

    // Reset stale state from any earlier cycle before starting async probes.
    ++m_generation;
    ++m_screenSaverProbeSeq;
    ++m_login1ResolveSeq;
    ++m_login1ProbeSeq;
    m_screenSaverState = SourceState::Probing;
    m_login1State = SourceState::Probing;
    m_loggedNoLockService = false;
    m_running = true;

    startScreenSaver();
    startLogin1();
    updateLockedState();
}

void SessionLockMonitor::stop()
{
    if (!m_running) {
        return;
    }
    teardown();
    updateLockedState();
}

bool SessionLockMonitor::isLocked() const
{
    return m_locked;
}

void SessionLockMonitor::teardown()
{
    m_running = false;
    ++m_generation;
    ++m_screenSaverProbeSeq;
    ++m_login1ResolveSeq;
    ++m_login1ProbeSeq;

    m_screenSaverWatcher.reset();
    m_login1Watcher.reset();

    if (m_screenSaverSignalConnected) {
        QDBusConnection bus = resolveSessionBus(m_options);
        bus.disconnect(m_options.screenSaverService, m_options.screenSaverPath, m_options.screenSaverInterface,
                       kActiveChangedSignal, this, SLOT(onScreenSaverActiveChanged(bool)));
        m_screenSaverSignalConnected = false;
    }

    disconnectLogin1SessionSignals();
    m_login1SessionPath.clear();

    m_screenSaverState = SourceState::Probing;
    m_login1State = SourceState::Probing;
    m_loggedNoLockService = false;
}

void SessionLockMonitor::startScreenSaver()
{
    QDBusConnection bus = resolveSessionBus(m_options);
    if (!bus.isConnected()) {
        qCDebug(lcDaemon) << "SessionLockMonitor: session bus is disconnected, ScreenSaver is unavailable";
        m_screenSaverState = SourceState::Unavailable;
        return;
    }

    m_screenSaverSignalConnected =
        bus.connect(m_options.screenSaverService, m_options.screenSaverPath, m_options.screenSaverInterface,
                    kActiveChangedSignal, this, SLOT(onScreenSaverActiveChanged(bool)));
    if (!m_screenSaverSignalConnected) {
        qCWarning(lcDaemon) << "SessionLockMonitor: failed to subscribe to ScreenSaver ActiveChanged, failing closed";
        m_screenSaverState = SourceState::Locked;
        return;
    }

    m_screenSaverWatcher = std::make_unique<QDBusServiceWatcher>(m_options.screenSaverService, bus,
                                                                 QDBusServiceWatcher::WatchForOwnerChange);
    connect(m_screenSaverWatcher.get(), &QDBusServiceWatcher::serviceOwnerChanged, this,
            &SessionLockMonitor::onScreenSaverOwnerChanged);

    probeScreenSaver();
}

void SessionLockMonitor::probeScreenSaver()
{
    QDBusConnection bus = resolveSessionBus(m_options);
    if (!bus.isConnected()) {
        if (m_screenSaverState == SourceState::Locked) {
            qCWarning(lcDaemon) << "SessionLockMonitor: session bus disconnected while ScreenSaver is locked, keeping "
                                   "locked state";
        } else {
            m_screenSaverState = SourceState::Unavailable;
        }
        updateLockedState();
        return;
    }

    const quint64 gen = m_generation;
    const quint64 probeSeq = ++m_screenSaverProbeSeq;
    QDBusMessage msg = QDBusMessage::createMethodCall(m_options.screenSaverService, m_options.screenSaverPath,
                                                      m_options.screenSaverInterface, kGetActiveMethod);
    msg.setAutoStartService(false);
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, gen, probeSeq](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (!m_running || gen != m_generation || probeSeq != m_screenSaverProbeSeq) {
            return;
        }
        const QDBusPendingReply<bool> reply = *call;
        if (reply.isError()) {
            const QDBusError err = reply.error();
            if (m_screenSaverState == SourceState::Locked) {
                qCWarning(lcDaemon) << "SessionLockMonitor: ScreenSaver GetActive failed while locked, keeping locked "
                                       "state:"
                                    << err.name() << err.message();
            } else if (isAbsenceError(err)) {
                qCDebug(lcDaemon) << "SessionLockMonitor: ScreenSaver is absent:" << err.name() << err.message();
                m_screenSaverState = SourceState::Unavailable;
            } else {
                qCWarning(lcDaemon) << "SessionLockMonitor: ScreenSaver GetActive failed with non-absence error, "
                                       "failing closed:"
                                    << err.name() << err.message();
                m_screenSaverState = SourceState::Locked;
            }
        } else {
            m_screenSaverState = reply.value() ? SourceState::Locked : SourceState::Unlocked;
        }
        updateLockedState();
    });
}

void SessionLockMonitor::onScreenSaverActiveChanged(bool active)
{
    if (!m_running) {
        return;
    }
    ++m_screenSaverProbeSeq;
    m_loggedNoLockService = false;
    m_screenSaverState = active ? SourceState::Locked : SourceState::Unlocked;
    updateLockedState();
}

void SessionLockMonitor::onScreenSaverOwnerChanged(const QString& service, const QString& oldOwner,
                                                   const QString& newOwner)
{
    Q_UNUSED(service)
    Q_UNUSED(oldOwner)
    if (!m_running) {
        return;
    }
    if (newOwner.isEmpty()) {
        handleScreenSaverUnregistered();
        return;
    }
    m_loggedNoLockService = false;
    // Keep the current state while GetActive runs so late startup avoids a
    // false lock flash and an active lock stays closed.
    probeScreenSaver();
}

void SessionLockMonitor::handleScreenSaverUnregistered()
{
    ++m_screenSaverProbeSeq;
    // Keep locked when ScreenSaver is the sole lock source so a locker crash
    // cannot fail open. Unlock resumes after ScreenSaver re-registers and
    // reports GetActive() == false.
    if (m_screenSaverState == SourceState::Locked
        && (m_login1State == SourceState::Unavailable || m_login1State == SourceState::Probing)) {
        qCWarning(lcDaemon) << "SessionLockMonitor: ScreenSaver unregistered while locked without login1, keeping "
                               "locked state";
        updateLockedState();
        return;
    }
    m_screenSaverState = SourceState::Unavailable;
    updateLockedState();
}

void SessionLockMonitor::startLogin1()
{
    QDBusConnection bus = resolveSystemBus(m_options);
    if (!bus.isConnected()) {
        qCDebug(lcDaemon) << "SessionLockMonitor: system bus is disconnected, login1 is unavailable";
        m_login1State = SourceState::Unavailable;
        return;
    }

    m_login1Watcher =
        std::make_unique<QDBusServiceWatcher>(m_options.login1Service, bus, QDBusServiceWatcher::WatchForOwnerChange);
    connect(m_login1Watcher.get(), &QDBusServiceWatcher::serviceOwnerChanged, this,
            &SessionLockMonitor::onLogin1OwnerChanged);

    resolveLogin1Session();
}

void SessionLockMonitor::onLogin1OwnerChanged(const QString& service, const QString& oldOwner, const QString& newOwner)
{
    Q_UNUSED(service)
    Q_UNUSED(oldOwner)
    if (!m_running) {
        return;
    }
    if (newOwner.isEmpty()) {
        ++m_login1ResolveSeq;
        ++m_login1ProbeSeq;
        disconnectLogin1SessionSignals();
        m_login1SessionPath.clear();
        if (m_login1State == SourceState::Locked) {
            qCWarning(lcDaemon) << "SessionLockMonitor: login1 unregistered while locked, keeping locked state";
            updateLockedState();
            return;
        }
        m_login1State = SourceState::Unavailable;
        updateLockedState();
        return;
    }

    m_loggedNoLockService = false;
    // Re-resolve the session when login1 starts or restarts. Preserve Locked
    // until a fresh LockedHint reply settles the state.
    resolveLogin1Session();
}

void SessionLockMonitor::resolveLogin1Session()
{
    ++m_login1ProbeSeq;

    QDBusConnection bus = resolveSystemBus(m_options);
    if (!bus.isConnected()) {
        if (m_login1State == SourceState::Locked) {
            qCWarning(lcDaemon) << "SessionLockMonitor: system bus disconnected while login1 is locked, keeping locked "
                                   "state";
        } else {
            m_login1State = SourceState::Unavailable;
        }
        updateLockedState();
        return;
    }

    const QString sessionId =
        m_options.sessionIdOverride.has_value() ? *m_options.sessionIdOverride : qEnvironmentVariable("XDG_SESSION_ID");
    const quint32 pid = m_options.pidOverride.has_value() ? *m_options.pidOverride
                                                          : static_cast<quint32>(QCoreApplication::applicationPid());
    const quint64 resolveSeq = ++m_login1ResolveSeq;

    if (sessionId.isEmpty()) {
        resolveLogin1SessionByPid(pid, /*triedAuto=*/false, resolveSeq);
        return;
    }

    const bool triedAuto = (sessionId == kAutoSessionId);
    const quint64 gen = m_generation;
    QDBusMessage msg = QDBusMessage::createMethodCall(m_options.login1Service, m_options.login1Path,
                                                      m_options.login1ManagerInterface, kGetSessionMethod);
    msg << sessionId;
    msg.setAutoStartService(false);
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, gen, resolveSeq, pid, triedAuto](QDBusPendingCallWatcher* call) {
                call->deleteLater();
                if (!m_running || gen != m_generation || resolveSeq != m_login1ResolveSeq) {
                    return;
                }
                const QDBusPendingReply<QDBusObjectPath> reply = *call;
                if (!reply.isError() && !reply.value().path().isEmpty()) {
                    attachLogin1Session(reply.value().path());
                    return;
                }
                const QDBusError err = reply.error();
                if (isServiceMissingError(err)) {
                    handleLogin1ResolveError(QStringLiteral("GetSession"), err.name(), err.message(),
                                             /*absenceError=*/true);
                    return;
                }
                qCDebug(lcDaemon) << "SessionLockMonitor: login1 GetSession failed, falling back to GetSessionByPID:"
                                  << err.name() << err.message();
                resolveLogin1SessionByPid(pid, triedAuto, resolveSeq);
            });
}

void SessionLockMonitor::resolveLogin1SessionByPid(quint32 pid, bool triedAuto, quint64 resolveSeq)
{
    QDBusConnection bus = resolveSystemBus(m_options);
    if (!bus.isConnected()) {
        if (m_login1State == SourceState::Locked) {
            qCWarning(lcDaemon) << "SessionLockMonitor: system bus disconnected while login1 is locked, keeping locked "
                                   "state";
        } else {
            m_login1State = SourceState::Unavailable;
        }
        updateLockedState();
        return;
    }

    const quint64 gen = m_generation;
    QDBusMessage msg = QDBusMessage::createMethodCall(m_options.login1Service, m_options.login1Path,
                                                      m_options.login1ManagerInterface, kGetSessionByPidMethod);
    msg << pid;
    msg.setAutoStartService(false);
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, gen, resolveSeq, triedAuto](QDBusPendingCallWatcher* call) {
                call->deleteLater();
                if (!m_running || gen != m_generation || resolveSeq != m_login1ResolveSeq) {
                    return;
                }
                const QDBusPendingReply<QDBusObjectPath> reply = *call;
                if (!reply.isError() && !reply.value().path().isEmpty()) {
                    attachLogin1Session(reply.value().path());
                    return;
                }
                const QDBusError err = reply.error();
                if (isServiceMissingError(err)) {
                    handleLogin1ResolveError(QStringLiteral("GetSessionByPID"), err.name(), err.message(),
                                             /*absenceError=*/true);
                    return;
                }
                if (!triedAuto) {
                    qCDebug(lcDaemon) << "SessionLockMonitor: login1 GetSessionByPID failed, falling back to "
                                         "GetSession(auto):"
                                      << err.name() << err.message();
                    resolveLogin1AutoSession(resolveSeq);
                    return;
                }
                handleLogin1ResolveError(QStringLiteral("GetSessionByPID"), err.name(), err.message(),
                                         isLogin1SessionAbsenceError(err));
            });
}

void SessionLockMonitor::resolveLogin1AutoSession(quint64 resolveSeq)
{
    QDBusConnection bus = resolveSystemBus(m_options);
    if (!bus.isConnected()) {
        if (m_login1State == SourceState::Locked) {
            qCWarning(lcDaemon) << "SessionLockMonitor: system bus disconnected while login1 is locked, keeping locked "
                                   "state";
        } else {
            m_login1State = SourceState::Unavailable;
        }
        updateLockedState();
        return;
    }

    const quint64 gen = m_generation;
    QDBusMessage msg = QDBusMessage::createMethodCall(m_options.login1Service, m_options.login1Path,
                                                      m_options.login1ManagerInterface, kGetSessionMethod);
    msg << kAutoSessionId;
    msg.setAutoStartService(false);
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, gen, resolveSeq](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (!m_running || gen != m_generation || resolveSeq != m_login1ResolveSeq) {
            return;
        }
        const QDBusPendingReply<QDBusObjectPath> reply = *call;
        if (!reply.isError() && !reply.value().path().isEmpty()) {
            attachLogin1Session(reply.value().path());
            return;
        }
        const QDBusError err = reply.error();
        handleLogin1ResolveError(QStringLiteral("GetSession(auto)"), err.name(), err.message(),
                                 isLogin1SessionAbsenceError(err));
    });
}

void SessionLockMonitor::handleLogin1ResolveError(const QString& step, const QString& errorName,
                                                  const QString& errorMessage, bool absenceError)
{
    if (m_login1State == SourceState::Locked) {
        qCWarning(lcDaemon) << "SessionLockMonitor: login1" << step
                            << "failed while locked, keeping locked state:" << errorName << errorMessage;
    } else if (absenceError) {
        qCDebug(lcDaemon) << "SessionLockMonitor: login1" << step << "reported absent session or service:" << errorName
                          << errorMessage;
        m_login1State = SourceState::Unavailable;
    } else {
        qCWarning(lcDaemon) << "SessionLockMonitor: login1" << step
                            << "failed with non-absence error, failing closed:" << errorName << errorMessage;
        m_login1State = SourceState::Locked;
    }
    updateLockedState();
}

void SessionLockMonitor::attachLogin1Session(const QString& sessionPath)
{
    disconnectLogin1SessionSignals();
    m_login1SessionPath = sessionPath;

    QDBusConnection bus = resolveSystemBus(m_options);
    if (!bus.isConnected()) {
        m_login1SessionPath.clear();
        if (m_login1State == SourceState::Locked) {
            qCWarning(lcDaemon) << "SessionLockMonitor: system bus disconnected before login1 attach, keeping locked "
                                   "state";
        } else {
            m_login1State = SourceState::Unavailable;
        }
        updateLockedState();
        return;
    }

    // Subscribe before querying LockedHint so the monitor catches transitions
    // during the initial query.
    m_login1PropsConnected =
        bus.connect(m_options.login1Service, m_login1SessionPath, kDBusPropertiesInterface, kPropertiesChangedSignal,
                    this, SLOT(onLogin1PropertiesChanged(QString, QVariantMap, QStringList)));
    m_login1LockConnected = bus.connect(m_options.login1Service, m_login1SessionPath, m_options.login1SessionInterface,
                                        kLockSignal, this, SLOT(onLogin1Lock()));
    m_login1UnlockConnected =
        bus.connect(m_options.login1Service, m_login1SessionPath, m_options.login1SessionInterface, kUnlockSignal, this,
                    SLOT(onLogin1Unlock()));

    if (!m_login1PropsConnected && !m_login1LockConnected) {
        qCWarning(lcDaemon) << "SessionLockMonitor: failed to subscribe to login1 lock signals on"
                            << m_login1SessionPath << "failing closed";
        m_login1State = SourceState::Locked;
        updateLockedState();
        return;
    }
    if (!m_login1PropsConnected || !m_login1LockConnected || !m_login1UnlockConnected) {
        qCWarning(lcDaemon) << "SessionLockMonitor: partial login1 signal subscription on" << m_login1SessionPath;
    }

    queryLogin1LockedHint();
}

void SessionLockMonitor::disconnectLogin1SessionSignals()
{
    if (m_login1SessionPath.isEmpty()) {
        m_login1PropsConnected = false;
        m_login1LockConnected = false;
        m_login1UnlockConnected = false;
        return;
    }

    QDBusConnection bus = resolveSystemBus(m_options);
    if (m_login1PropsConnected) {
        bus.disconnect(m_options.login1Service, m_login1SessionPath, kDBusPropertiesInterface, kPropertiesChangedSignal,
                       this, SLOT(onLogin1PropertiesChanged(QString, QVariantMap, QStringList)));
        m_login1PropsConnected = false;
    }
    if (m_login1LockConnected) {
        bus.disconnect(m_options.login1Service, m_login1SessionPath, m_options.login1SessionInterface, kLockSignal,
                       this, SLOT(onLogin1Lock()));
        m_login1LockConnected = false;
    }
    if (m_login1UnlockConnected) {
        bus.disconnect(m_options.login1Service, m_login1SessionPath, m_options.login1SessionInterface, kUnlockSignal,
                       this, SLOT(onLogin1Unlock()));
        m_login1UnlockConnected = false;
    }
}

void SessionLockMonitor::queryLogin1LockedHint()
{
    if (m_login1SessionPath.isEmpty()) {
        if (m_login1State == SourceState::Locked) {
            qCWarning(lcDaemon) << "SessionLockMonitor: login1 session path missing while locked, keeping locked state";
        } else {
            m_login1State = SourceState::Unavailable;
        }
        updateLockedState();
        return;
    }

    QDBusConnection bus = resolveSystemBus(m_options);
    if (!bus.isConnected()) {
        if (m_login1State == SourceState::Locked) {
            qCWarning(lcDaemon) << "SessionLockMonitor: system bus disconnected while login1 is locked, keeping locked "
                                   "state";
        } else {
            m_login1State = SourceState::Unavailable;
        }
        updateLockedState();
        return;
    }

    const quint64 gen = m_generation;
    const quint64 probeSeq = ++m_login1ProbeSeq;
    QDBusMessage msg = QDBusMessage::createMethodCall(m_options.login1Service, m_login1SessionPath,
                                                      kDBusPropertiesInterface, kPropertiesGetMethod);
    msg << m_options.login1SessionInterface << kLockedHintProperty;
    msg.setAutoStartService(false);
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, gen, probeSeq](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (!m_running || gen != m_generation || probeSeq != m_login1ProbeSeq) {
            return;
        }
        const QDBusPendingReply<QVariant> reply = *call;
        if (reply.isError()) {
            const QDBusError err = reply.error();
            if (m_login1State == SourceState::Locked) {
                qCWarning(lcDaemon) << "SessionLockMonitor: login1 LockedHint query failed while locked, keeping "
                                       "locked state:"
                                    << err.name() << err.message();
            } else if (isAbsenceError(err)) {
                qCDebug(lcDaemon) << "SessionLockMonitor: login1 LockedHint is absent:" << err.name() << err.message();
                m_login1State = SourceState::Unavailable;
            } else {
                qCWarning(lcDaemon) << "SessionLockMonitor: login1 LockedHint query failed with non-absence error, "
                                       "failing closed:"
                                    << err.name() << err.message();
                m_login1State = SourceState::Locked;
            }
            updateLockedState();
            return;
        }
        const std::optional<bool> lockedHint = extractBoolProperty(reply.value());
        if (!lockedHint.has_value()) {
            qCWarning(lcDaemon) << "SessionLockMonitor: login1 LockedHint reply is not a boolean, failing closed";
            m_login1State = SourceState::Locked;
            updateLockedState();
            return;
        }
        m_login1State = *lockedHint ? SourceState::Locked : SourceState::Unlocked;
        updateLockedState();
    });
}

void SessionLockMonitor::onLogin1PropertiesChanged(const QString& interfaceName, const QVariantMap& changedProperties,
                                                   const QStringList& invalidatedProperties)
{
    if (!m_running || interfaceName != m_options.login1SessionInterface) {
        return;
    }

    const auto it = changedProperties.constFind(kLockedHintProperty);
    if (it != changedProperties.constEnd()) {
        const std::optional<bool> lockedHint = extractBoolProperty(it.value());
        if (!lockedHint.has_value()) {
            qCWarning(lcDaemon) << "SessionLockMonitor: login1 LockedHint change is not a boolean, failing closed";
            ++m_login1ProbeSeq;
            m_login1State = SourceState::Locked;
            updateLockedState();
            return;
        }
        ++m_login1ProbeSeq;
        m_loggedNoLockService = false;
        m_login1State = *lockedHint ? SourceState::Locked : SourceState::Unlocked;
        updateLockedState();
        return;
    }

    if (invalidatedProperties.contains(kLockedHintProperty)) {
        queryLogin1LockedHint();
    }
}

void SessionLockMonitor::onLogin1Lock()
{
    if (!m_running) {
        return;
    }
    ++m_login1ProbeSeq;
    m_loggedNoLockService = false;
    m_login1State = SourceState::Locked;
    updateLockedState();
}

void SessionLockMonitor::onLogin1Unlock()
{
    if (!m_running) {
        return;
    }
    // Re-query LockedHint because logind Unlock requests unlocking while the
    // locker updates LockedHint once the screen actually unlocks.
    queryLogin1LockedHint();
}

bool SessionLockMonitor::computeEffectiveLocked() const
{
    if (!m_running) {
        return true;
    }
    if (m_screenSaverState == SourceState::Locked || m_login1State == SourceState::Locked) {
        return true;
    }
    if (m_screenSaverState == SourceState::Probing || m_login1State == SourceState::Probing) {
        return true;
    }
    return false;
}

void SessionLockMonitor::updateLockedState()
{
    if (m_running && m_screenSaverState == SourceState::Unavailable && m_login1State == SourceState::Unavailable
        && !m_loggedNoLockService) {
        m_loggedNoLockService = true;
        qCInfo(lcDaemon) << "SessionLockMonitor: neither ScreenSaver nor login1 is available, treating session as "
                            "unlocked";
    }

    const bool nextLocked = computeEffectiveLocked();
    if (nextLocked == m_locked) {
        return;
    }
    m_locked = nextLocked;
    Q_EMIT lockedChanged(m_locked);
}

} // namespace PlasmaZones
