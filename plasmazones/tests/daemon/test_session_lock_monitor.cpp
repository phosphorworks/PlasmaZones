// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_session_lock_monitor.cpp
 * @brief Unit tests for SessionLockMonitor over an isolated private D-Bus.
 *
 * Mock ScreenSaver and login1 services run on separate connections to the
 * private test session bus. Tests never touch the host system bus.
 */

#include "host/sessionlockmonitor.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QList>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QVariantMap>

#include <memory>

namespace {

const QString kTestScreenSaverPeer = QStringLiteral("mock-screensaver-peer");
const QString kTestLogin1Peer = QStringLiteral("mock-login1-peer");
const QString kTestScreenSaverPath = QStringLiteral("/org/freedesktop/ScreenSaver");
const QString kTestScreenSaverInterface = QStringLiteral("org.freedesktop.ScreenSaver");
const QString kTestLogin1Path = QStringLiteral("/org/freedesktop/login1");
const QString kTestLogin1SessionPath = QStringLiteral("/org/freedesktop/login1/session/_342");
const QString kTestLogin1SessionInterface = QStringLiteral("org.freedesktop.login1.Session");
const QString kTestDBusPropertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");

QString uniqueTestService(const QString& prefix)
{
    return QStringLiteral("%1.p%2").arg(prefix).arg(QCoreApplication::applicationPid());
}

} // namespace

class MockScreenSaver : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.ScreenSaver")

public:
    bool active = false;
    bool delayGetActive = false;
    QString getActiveErrorName;
    int getActiveCalls = 0;
    QList<QDBusMessage> pendingGetActive;

    void releasePendingGetActive()
    {
        QDBusConnection peer(kTestScreenSaverPeer);
        while (!pendingGetActive.isEmpty()) {
            const QDBusMessage req = pendingGetActive.takeFirst();
            peer.send(req.createReply(active));
        }
    }

    bool emitActiveChanged(bool value)
    {
        active = value;
        QDBusMessage signal = QDBusMessage::createSignal(kTestScreenSaverPath, kTestScreenSaverInterface,
                                                         QStringLiteral("ActiveChanged"));
        signal << value;
        return QDBusConnection(kTestScreenSaverPeer).send(signal);
    }

public Q_SLOTS:
    bool GetActive()
    {
        ++getActiveCalls;
        if (delayGetActive) {
            setDelayedReply(true);
            pendingGetActive.append(message());
            return false;
        }
        if (!getActiveErrorName.isEmpty()) {
            sendErrorReply(getActiveErrorName, QStringLiteral("Injected GetActive error"));
            return false;
        }
        return active;
    }
};

class MockLogin1Session : public QDBusVirtualObject
{
    Q_OBJECT

public:
    explicit MockLogin1Session(QObject* parent = nullptr)
        : QDBusVirtualObject(parent)
    {
    }

    mutable int lockedHintReads = 0;
    QString getErrorName;
    bool returnNonBool = false;

    bool lockedHint() const
    {
        return m_lockedHint;
    }

    void setLockedHint(bool locked)
    {
        m_lockedHint = locked;
    }

    bool emitLockedHintChanged(bool locked)
    {
        m_lockedHint = locked;
        QVariantMap changed;
        changed.insert(QStringLiteral("LockedHint"), locked);
        QDBusMessage signal = QDBusMessage::createSignal(kTestLogin1SessionPath, kTestDBusPropertiesInterface,
                                                         QStringLiteral("PropertiesChanged"));
        signal << kTestLogin1SessionInterface << changed << QStringList();
        return QDBusConnection(kTestLogin1Peer).send(signal);
    }

    bool emitLockedHintInvalidated()
    {
        QDBusMessage signal = QDBusMessage::createSignal(kTestLogin1SessionPath, kTestDBusPropertiesInterface,
                                                         QStringLiteral("PropertiesChanged"));
        signal << kTestLogin1SessionInterface << QVariantMap() << QStringList{QStringLiteral("LockedHint")};
        return QDBusConnection(kTestLogin1Peer).send(signal);
    }

    bool emitLock()
    {
        QDBusMessage signal =
            QDBusMessage::createSignal(kTestLogin1SessionPath, kTestLogin1SessionInterface, QStringLiteral("Lock"));
        return QDBusConnection(kTestLogin1Peer).send(signal);
    }

    bool emitUnlock()
    {
        QDBusMessage signal =
            QDBusMessage::createSignal(kTestLogin1SessionPath, kTestLogin1SessionInterface, QStringLiteral("Unlock"));
        return QDBusConnection(kTestLogin1Peer).send(signal);
    }

    QString introspect(const QString& path) const override
    {
        Q_UNUSED(path)
        return QStringLiteral("<node/>");
    }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override
    {
        if (message.interface() != kTestDBusPropertiesInterface || message.member() != QLatin1String("Get")
            || message.arguments().size() != 2) {
            return false;
        }
        const QString interfaceName = message.arguments().at(0).toString();
        const QString propertyName = message.arguments().at(1).toString();
        if (interfaceName != kTestLogin1SessionInterface || propertyName != QLatin1String("LockedHint")) {
            connection.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.UnknownProperty"),
                                                     QStringLiteral("Unknown property")));
            return true;
        }
        ++lockedHintReads;
        if (!getErrorName.isEmpty()) {
            connection.send(message.createErrorReply(getErrorName, QStringLiteral("Injected LockedHint error")));
            return true;
        }
        const QVariant value = returnNonBool ? QVariant(QStringLiteral("not-a-bool")) : QVariant(m_lockedHint);
        connection.send(message.createReply(QVariant::fromValue(QDBusVariant(value))));
        return true;
    }

private:
    bool m_lockedHint = false;
};

class MockLogin1Manager : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.login1.Manager")

public:
    QString expectedSessionId = QStringLiteral("42");
    bool allowAutoSession = false;
    bool failGetSession = false;
    bool failGetSessionByPid = false;
    bool delayGetSession = false;
    int getSessionCalls = 0;
    int getSessionByPidCalls = 0;
    quint32 lastPid = 0;
    QStringList requestedSessionIds;
    QList<QDBusMessage> pendingGetSession;

    void releasePendingGetSession()
    {
        QDBusConnection peer(kTestLogin1Peer);
        while (!pendingGetSession.isEmpty()) {
            const QDBusMessage req = pendingGetSession.takeFirst();
            peer.send(req.createReply(QVariant::fromValue(QDBusObjectPath(kTestLogin1SessionPath))));
        }
    }

public Q_SLOTS:
    QDBusObjectPath GetSession(const QString& sessionId)
    {
        ++getSessionCalls;
        requestedSessionIds.append(sessionId);
        if (delayGetSession) {
            setDelayedReply(true);
            pendingGetSession.append(message());
            return QDBusObjectPath(kTestLogin1SessionPath);
        }
        if (allowAutoSession && sessionId == QLatin1String("auto")) {
            return QDBusObjectPath(kTestLogin1SessionPath);
        }
        if (failGetSession || sessionId != expectedSessionId) {
            sendErrorReply(QStringLiteral("org.freedesktop.login1.NoSuchSession"), QStringLiteral("Unknown session"));
            return {};
        }
        return QDBusObjectPath(kTestLogin1SessionPath);
    }

    QDBusObjectPath GetSessionByPID(quint32 pid)
    {
        ++getSessionByPidCalls;
        lastPid = pid;
        if (failGetSessionByPid) {
            sendErrorReply(QStringLiteral("org.freedesktop.login1.NoSessionForPID"),
                           QStringLiteral("No session for PID"));
            return {};
        }
        return QDBusObjectPath(kTestLogin1SessionPath);
    }
};

class TestSessionLockMonitor : public QObject
{
    Q_OBJECT

private:
    PlasmaZones::SessionLockMonitor::Options makeOptions(std::optional<QString> sessionId = QStringLiteral("42"),
                                                         quint32 pid = 12345u) const
    {
        PlasmaZones::SessionLockMonitor::Options opts;
        const QString busName = QDBusConnection::sessionBus().name();
        opts.sessionBusName = busName;
        opts.systemBusName = busName;
        opts.screenSaverService = m_screenSaverService;
        opts.login1Service = m_login1Service;
        opts.sessionIdOverride = std::move(sessionId);
        opts.pidOverride = pid;
        return opts;
    }

    [[nodiscard]] bool registerScreenSaver()
    {
        QDBusConnection peer(kTestScreenSaverPeer);
        if (!peer.isConnected()) {
            return false;
        }
        if (!peer.registerObject(kTestScreenSaverPath, m_screenSaver.get(), QDBusConnection::ExportAllSlots)) {
            return false;
        }
        if (!peer.registerService(m_screenSaverService)) {
            peer.unregisterObject(kTestScreenSaverPath);
            return false;
        }
        m_screenSaverRegistered = true;
        return true;
    }

    void unregisterScreenSaver()
    {
        if (!m_screenSaverRegistered) {
            return;
        }
        QDBusConnection peer(kTestScreenSaverPeer);
        peer.unregisterService(m_screenSaverService);
        peer.unregisterObject(kTestScreenSaverPath);
        m_screenSaverRegistered = false;
    }

    [[nodiscard]] bool registerLogin1()
    {
        QDBusConnection peer(kTestLogin1Peer);
        if (!peer.isConnected()) {
            return false;
        }
        if (!peer.registerObject(kTestLogin1Path, m_login1Manager.get(), QDBusConnection::ExportAllSlots)) {
            return false;
        }
        if (!peer.registerVirtualObject(kTestLogin1SessionPath, m_login1Session.get())) {
            peer.unregisterObject(kTestLogin1Path);
            return false;
        }
        if (!peer.registerService(m_login1Service)) {
            peer.unregisterObject(kTestLogin1SessionPath);
            peer.unregisterObject(kTestLogin1Path);
            return false;
        }
        m_login1Registered = true;
        return true;
    }

    void unregisterLogin1()
    {
        if (!m_login1Registered) {
            return;
        }
        QDBusConnection peer(kTestLogin1Peer);
        peer.unregisterService(m_login1Service);
        peer.unregisterObject(kTestLogin1SessionPath);
        peer.unregisterObject(kTestLogin1Path);
        m_login1Registered = false;
    }

    /// Flush queued D-Bus traffic across peer and client connections.
    void flushBus()
    {
        const QDBusMessage ping = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
            QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetId"));
        if (QDBusConnection ssPeer(kTestScreenSaverPeer); ssPeer.isConnected()) {
            ssPeer.call(ping, QDBus::Block, 2000);
        }
        if (QDBusConnection l1Peer(kTestLogin1Peer); l1Peer.isConnected()) {
            l1Peer.call(ping, QDBus::Block, 2000);
        }
        QDBusConnection::sessionBus().call(ping, QDBus::Block, 2000);
        QCoreApplication::processEvents();
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QDBusConnection bus = QDBusConnection::sessionBus();
        QVERIFY2(bus.isConnected(), "Private test session D-Bus must be connected");
        QVERIFY2(!bus.name().isEmpty(), "Private test session D-Bus must have a connection name");

        const QDBusMessage listMsg = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
            QStringLiteral("org.freedesktop.DBus"), QStringLiteral("ListActivatableNames"));
        const QDBusReply<QStringList> activatable = bus.call(listMsg, QDBus::Block, 2000);
        QVERIFY2(activatable.isValid(), "ListActivatableNames on the private test bus must succeed");
        QStringList externalActivatable = activatable.value();
        externalActivatable.removeAll(QStringLiteral("org.freedesktop.DBus"));
        QVERIFY2(externalActivatable.isEmpty(),
                 "Test must run on an isolated private bus with no activatable host services");

        m_screenSaverService = uniqueTestService(QStringLiteral("org.phosphor_works.Test.ScreenSaver"));
        m_login1Service = uniqueTestService(QStringLiteral("org.phosphor_works.Test.Login1"));
    }

    void init()
    {
        m_screenSaver = std::make_unique<MockScreenSaver>();
        m_login1Manager = std::make_unique<MockLogin1Manager>();
        m_login1Session = std::make_unique<MockLogin1Session>();

        QDBusConnection ssPeer = QDBusConnection::connectToBus(QDBusConnection::SessionBus, kTestScreenSaverPeer);
        QVERIFY(ssPeer.isConnected());
        QDBusConnection l1Peer = QDBusConnection::connectToBus(QDBusConnection::SessionBus, kTestLogin1Peer);
        QVERIFY(l1Peer.isConnected());
    }

    void cleanup()
    {
        unregisterScreenSaver();
        unregisterLogin1();
        QDBusConnection::disconnectFromBus(kTestScreenSaverPeer);
        QDBusConnection::disconnectFromBus(kTestLogin1Peer);
        m_login1Session.reset();
        m_login1Manager.reset();
        m_screenSaver.reset();
    }

    void failsClosedBeforeStartAndWhileProbing()
    {
        m_screenSaver->active = false;
        m_screenSaver->delayGetActive = true;
        m_login1Manager->delayGetSession = true;
        m_login1Session->setLockedHint(false);
        QVERIFY(registerScreenSaver());
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions());
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        // Before start(), monitor fails closed.
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 0);

        monitor.start();
        QTRY_COMPARE(m_screenSaver->getActiveCalls, 1);
        QTRY_COMPARE(m_login1Manager->getSessionCalls, 1);

        // Both probes remain pending, so monitor stays locked.
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 0);

        // ScreenSaver unlocks while login1 still probes, so monitor stays locked.
        m_screenSaver->releasePendingGetActive();
        flushBus();
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 0);

        // Login1 finishes probing as unlocked, and monitor unlocks once.
        m_login1Manager->releasePendingGetSession();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());
    }

    void bothSourcesUnlockedEmitsOnceAndStartIsIdempotent()
    {
        m_screenSaver->active = false;
        m_login1Session->setLockedHint(false);
        QVERIFY(registerScreenSaver());
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions());
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());

        // Second start() while running does nothing.
        monitor.start();
        flushBus();
        QCOMPARE(m_screenSaver->getActiveCalls, 1);
        QCOMPARE(m_login1Manager->getSessionCalls, 1);
        QCOMPARE(spy.count(), 1);
    }

    void bootWhileLockedByScreenSaverStaysLockedUntilUnlocked()
    {
        m_screenSaver->active = true;
        m_login1Session->setLockedHint(false);
        QVERIFY(registerScreenSaver());
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions());
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(m_screenSaver->getActiveCalls, 1);
        QTRY_COMPARE(m_login1Manager->getSessionCalls, 1);
        QTRY_COMPARE(m_login1Session->lockedHintReads, 1);
        flushBus();

        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 0);

        QVERIFY(m_screenSaver->emitActiveChanged(false));
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());
    }

    void bootWhileLockedByLogin1StaysLockedUntilUnlocked()
    {
        m_screenSaver->active = false;
        m_login1Session->setLockedHint(true);
        QVERIFY(registerScreenSaver());
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions());
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(m_screenSaver->getActiveCalls, 1);
        QTRY_COMPARE(m_login1Manager->getSessionCalls, 1);
        QTRY_COMPARE(m_login1Session->lockedHintReads, 1);
        flushBus();

        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 0);

        QVERIFY(m_login1Session->emitLockedHintChanged(false));
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());
    }

    void runtimeTransitionsAndCombinedLockSemantics()
    {
        m_screenSaver->active = false;
        m_login1Session->setLockedHint(false);
        QVERIFY(registerScreenSaver());
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions());
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QVERIFY(!monitor.isLocked());
        QCOMPARE(m_login1Session->lockedHintReads, 1);

        // Lock via ScreenSaver and then login1 to confirm one emission.
        QVERIFY(m_screenSaver->emitActiveChanged(true));
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(spy.at(1).at(0).toBool(), true);
        QVERIFY(monitor.isLocked());

        QVERIFY(m_login1Session->emitLockedHintChanged(true));
        flushBus();
        QCOMPARE(spy.count(), 2);
        QVERIFY(monitor.isLocked());

        // Unlocking ScreenSaver alone keeps the session locked while login1 stays locked.
        QVERIFY(m_screenSaver->emitActiveChanged(false));
        flushBus();
        QCOMPARE(spy.count(), 2);
        QVERIFY(monitor.isLocked());

        // Unlocking login1 emits lockedChanged(false).
        QVERIFY(m_login1Session->emitLockedHintChanged(false));
        QTRY_COMPARE(spy.count(), 3);
        QCOMPARE(spy.at(2).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());

        // Login1 Lock() locks the monitor immediately.
        m_login1Session->setLockedHint(true);
        QVERIFY(m_login1Session->emitLock());
        QTRY_COMPARE(spy.count(), 4);
        QCOMPARE(spy.at(3).at(0).toBool(), true);
        QVERIFY(monitor.isLocked());

        // Unlock() while LockedHint stays true keeps the monitor locked.
        QVERIFY(m_login1Session->emitUnlock());
        QTRY_COMPARE(m_login1Session->lockedHintReads, 2);
        flushBus();
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 4);

        // Unlock() once LockedHint becomes false re-queries LockedHint and unlocks.
        m_login1Session->setLockedHint(false);
        QVERIFY(m_login1Session->emitUnlock());
        QTRY_COMPARE(m_login1Session->lockedHintReads, 3);
        QTRY_COMPARE(spy.count(), 5);
        QCOMPARE(spy.at(4).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());

        // Invalidated LockedHint triggers an async re-query.
        m_login1Session->setLockedHint(true);
        QVERIFY(m_login1Session->emitLockedHintInvalidated());
        QTRY_COMPARE(m_login1Session->lockedHintReads, 4);
        QTRY_COMPARE(spy.count(), 6);
        QCOMPARE(spy.at(5).at(0).toBool(), true);
        QVERIFY(monitor.isLocked());
    }

    void getSessionByPidFallbackWhenSessionIdEmpty()
    {
        m_screenSaver->active = false;
        m_login1Session->setLockedHint(false);
        QVERIFY(registerScreenSaver());
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions(QString(), 54321u));
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QCOMPARE(m_login1Manager->getSessionCalls, 0);
        QCOMPARE(m_login1Manager->getSessionByPidCalls, 1);
        QCOMPARE(m_login1Manager->lastPid, 54321u);
    }

    void getSessionByPidFallbackWhenGetSessionFails()
    {
        m_screenSaver->active = false;
        m_login1Manager->failGetSession = true;
        m_login1Session->setLockedHint(false);
        QVERIFY(registerScreenSaver());
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions(QStringLiteral("stale-id"), 67890u));
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QCOMPARE(m_login1Manager->getSessionCalls, 1);
        QCOMPARE(m_login1Manager->getSessionByPidCalls, 1);
        QCOMPARE(m_login1Manager->lastPid, 67890u);
    }

    void getSessionAutoFallbackForSystemdUser()
    {
        m_screenSaver->active = false;
        m_login1Manager->failGetSessionByPid = true;
        m_login1Manager->allowAutoSession = true;
        m_login1Session->setLockedHint(false);
        QVERIFY(registerScreenSaver());
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions(QString(), 77777u));
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());
        QCOMPARE(m_login1Manager->getSessionByPidCalls, 1);
        QCOMPARE(m_login1Manager->lastPid, 77777u);
        QCOMPARE(m_login1Manager->requestedSessionIds, QStringList{QStringLiteral("auto")});
        QCOMPARE(m_login1Session->lockedHintReads, 1);
    }

    void allLogin1SessionLookupsAbsentMarksLogin1Unavailable()
    {
        m_screenSaver->active = false;
        m_login1Manager->failGetSession = true;
        m_login1Manager->failGetSessionByPid = true;
        m_login1Manager->allowAutoSession = false;
        QVERIFY(registerScreenSaver());
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions(QStringLiteral("stale-id"), 88888u));
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());
        QCOMPARE(m_login1Manager->getSessionByPidCalls, 1);
        QCOMPARE(m_login1Manager->requestedSessionIds,
                 (QStringList{QStringLiteral("stale-id"), QStringLiteral("auto")}));

        // Passing "auto" directly avoids calling GetSession("auto") twice.
        m_login1Manager->requestedSessionIds.clear();
        m_login1Manager->getSessionByPidCalls = 0;

        PlasmaZones::SessionLockMonitor autoMonitor(makeOptions(QStringLiteral("auto"), 99999u));
        QSignalSpy autoSpy(&autoMonitor, &PlasmaZones::SessionLockMonitor::lockedChanged);
        autoMonitor.start();
        QTRY_COMPARE(autoSpy.count(), 1);
        QCOMPARE(autoSpy.at(0).at(0).toBool(), false);
        QCOMPARE(m_login1Manager->requestedSessionIds, QStringList{QStringLiteral("auto")});
        QCOMPARE(m_login1Manager->getSessionByPidCalls, 1);
    }

    void transientErrorsAndMalformedLockedHintFailClosed()
    {
        m_screenSaver->active = false;
        m_login1Session->setLockedHint(false);
        QVERIFY(registerScreenSaver());
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions());
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QVERIFY(!monitor.isLocked());

        // Lock via login1 and inject AccessDenied on LockedHint re-query.
        QVERIFY(m_login1Session->emitLockedHintChanged(true));
        QTRY_COMPARE(spy.count(), 2);
        QVERIFY(monitor.isLocked());

        m_login1Session->getErrorName = QStringLiteral("org.freedesktop.DBus.Error.AccessDenied");
        QVERIFY(m_login1Session->emitLockedHintInvalidated());
        QTRY_COMPARE(m_login1Session->lockedHintReads, 2);
        flushBus();
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 2);

        // Inject a malformed non-boolean LockedHint reply while locked.
        m_login1Session->getErrorName.clear();
        m_login1Session->returnNonBool = true;
        QVERIFY(m_login1Session->emitLockedHintInvalidated());
        QTRY_COMPARE(m_login1Session->lockedHintReads, 3);
        flushBus();
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 2);

        // Restoring a valid false LockedHint unlocks the monitor again.
        m_login1Session->returnNonBool = false;
        m_login1Session->setLockedHint(false);
        QVERIFY(m_login1Session->emitUnlock());
        QTRY_COMPARE(m_login1Session->lockedHintReads, 4);
        QTRY_COMPARE(spy.count(), 3);
        QCOMPARE(spy.at(2).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());

        // AccessDenied on ScreenSaver GetActive fails closed at startup.
        m_screenSaver->getActiveErrorName = QStringLiteral("org.freedesktop.DBus.Error.AccessDenied");
        PlasmaZones::SessionLockMonitor deniedMonitor(makeOptions());
        QSignalSpy deniedSpy(&deniedMonitor, &PlasmaZones::SessionLockMonitor::lockedChanged);
        deniedMonitor.start();
        QTRY_COMPARE(m_screenSaver->getActiveCalls, 2);
        QTRY_COMPARE(m_login1Session->lockedHintReads, 5);
        flushBus();
        QVERIFY(deniedMonitor.isLocked());
        QCOMPARE(deniedSpy.count(), 0);
    }

    void missingScreenSaverThenLateRegistrationAndUnregistration()
    {
        // Only login1 runs at startup.
        m_login1Session->setLockedHint(false);
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions());
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());

        // Late ScreenSaver registration while unlocked runs GetActive without flashing locked.
        m_screenSaver->active = false;
        QVERIFY(registerScreenSaver());
        QTRY_COMPARE(m_screenSaver->getActiveCalls, 1);
        flushBus();
        QVERIFY(!monitor.isLocked());
        QCOMPARE(spy.count(), 1);

        // ScreenSaver locks the session.
        QVERIFY(m_screenSaver->emitActiveChanged(true));
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(spy.at(1).at(0).toBool(), true);
        QVERIFY(monitor.isLocked());

        // ScreenSaver unregisters while login1 reports unlocked, so the lock clears.
        unregisterScreenSaver();
        QTRY_COMPARE(spy.count(), 3);
        QCOMPARE(spy.at(2).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());

        // When both sources are locked and ScreenSaver crashes, login1 keeps the lock.
        m_screenSaver->active = true;
        QVERIFY(m_login1Session->emitLockedHintChanged(true));
        QTRY_COMPARE(spy.count(), 4);
        QVERIFY(monitor.isLocked());

        QVERIFY(registerScreenSaver());
        QTRY_COMPARE(m_screenSaver->getActiveCalls, 2);
        flushBus();
        unregisterScreenSaver();
        flushBus();
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 4);
    }

    void screenSaverUnregisterWhileSoleLockSourceStaysLocked()
    {
        // Only ScreenSaver runs, and login1 stays absent.
        m_screenSaver->active = false;
        QVERIFY(registerScreenSaver());

        PlasmaZones::SessionLockMonitor monitor(makeOptions());
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());

        // Lock via ScreenSaver, then unregister it while login1 is unavailable.
        QVERIFY(m_screenSaver->emitActiveChanged(true));
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(spy.at(1).at(0).toBool(), true);
        QVERIFY(monitor.isLocked());

        unregisterScreenSaver();
        flushBus();
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 2);

        // Re-registering ScreenSaver as unlocked clears the lock.
        m_screenSaver->active = false;
        QVERIFY(registerScreenSaver());
        QTRY_COMPARE(m_screenSaver->getActiveCalls, 2);
        QTRY_COMPARE(spy.count(), 3);
        QCOMPARE(spy.at(2).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());
    }

    void login1LateRegistrationAndRestartViaServiceWatcher()
    {
        // Only ScreenSaver runs at startup.
        m_screenSaver->active = false;
        QVERIFY(registerScreenSaver());

        PlasmaZones::SessionLockMonitor monitor(makeOptions());
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());

        // Late login1 registration reports LockedHint=true and locks the monitor.
        m_login1Session->setLockedHint(true);
        QVERIFY(registerLogin1());
        QTRY_COMPARE(m_login1Session->lockedHintReads, 1);
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(spy.at(1).at(0).toBool(), true);
        QVERIFY(monitor.isLocked());

        // Login1 disappearing while locked keeps the monitor locked.
        unregisterLogin1();
        flushBus();
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 2);

        // Login1 re-registering with LockedHint=false re-resolves and unlocks.
        m_login1Session->setLockedHint(false);
        QVERIFY(registerLogin1());
        QTRY_COMPARE(m_login1Session->lockedHintReads, 2);
        QTRY_COMPARE(spy.count(), 3);
        QCOMPARE(spy.at(2).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());
    }

    void neitherServicePresentUnlocks()
    {
        // Neither ScreenSaver nor login1 is registered on the test bus.
        PlasmaZones::SessionLockMonitor monitor(makeOptions());
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());
    }

    void disconnectedBusesUnlock()
    {
        PlasmaZones::SessionLockMonitor::Options opts = makeOptions();
        opts.sessionBusName = QStringLiteral("nonexistent-session-bus");
        opts.systemBusName = QStringLiteral("nonexistent-system-bus");

        PlasmaZones::SessionLockMonitor monitor(opts);
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());
    }

    void stopMidProbeIgnoresLateRepliesAndDisconnectsSignals()
    {
        m_screenSaver->active = false;
        m_screenSaver->delayGetActive = true;
        m_login1Manager->delayGetSession = true;
        m_login1Session->setLockedHint(false);
        QVERIFY(registerScreenSaver());
        QVERIFY(registerLogin1());

        PlasmaZones::SessionLockMonitor monitor(makeOptions());
        QSignalSpy spy(&monitor, &PlasmaZones::SessionLockMonitor::lockedChanged);

        monitor.start();
        QTRY_COMPARE(m_screenSaver->getActiveCalls, 1);
        QTRY_COMPARE(m_login1Manager->getSessionCalls, 1);

        // Stop while both probes stay in flight.
        monitor.stop();
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 0);

        // Release late replies and emit signals, which the stopped monitor ignores.
        m_screenSaver->releasePendingGetActive();
        m_login1Manager->releasePendingGetSession();
        QVERIFY(m_screenSaver->emitActiveChanged(false));
        QVERIFY(m_login1Session->emitLockedHintChanged(false));
        flushBus();
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 0);

        // Restarting cleanly probes again and unlocks.
        m_screenSaver->delayGetActive = false;
        m_login1Manager->delayGetSession = false;
        monitor.start();
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QVERIFY(!monitor.isLocked());

        // Stopping while unlocked fails closed and drops D-Bus subscriptions.
        monitor.stop();
        QCOMPARE(spy.count(), 2);
        QCOMPARE(spy.at(1).at(0).toBool(), true);
        QVERIFY(monitor.isLocked());

        QVERIFY(m_screenSaver->emitActiveChanged(false));
        QVERIFY(m_login1Session->emitLockedHintChanged(false));
        flushBus();
        QVERIFY(monitor.isLocked());
        QCOMPARE(spy.count(), 2);
    }

private:
    QString m_screenSaverService;
    QString m_login1Service;
    std::unique_ptr<MockScreenSaver> m_screenSaver;
    std::unique_ptr<MockLogin1Manager> m_login1Manager;
    std::unique_ptr<MockLogin1Session> m_login1Session;
    bool m_screenSaverRegistered = false;
    bool m_login1Registered = false;
};

QTEST_GUILESS_MAIN(TestSessionLockMonitor)
#include "test_session_lock_monitor.moc"
