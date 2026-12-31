// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_daemon_window_screen_resolver.cpp
 * @brief End-to-end daemon tests for compositor window-screen forwarding and
 *        WindowTracker::setWindowScreenResolver() wiring (workspace#290).
 */

#include "host/compositorwindowscreens.h"
#include "host/daemonipcserver.h"

#include "FakePhysicalScreenSource.h"

#include <PhosphorEngine/EngineTypes.h>
#include <PhosphorEngine/WindowRegistry.h>
#include <PhosphorEngineRules/MatchFields.h>
#include <PhosphorEngineRules/Registration.h>
#include <PhosphorEngineRuntime/EngineRuntime.h>
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorEngineRuntime/SnapService.h>
#include <PhosphorEngineRuntime/TilingService.h>
#include <PhosphorEngineRuntime/WindowTracker.h>
#include <PhosphorIpc/IpcClient.h>
#include <PhosphorIpc/IpcProtocol.h>
#include <PhosphorLayer/ILayerShellTransport.h>
#include <PhosphorPlacementIpc/IpcPlacementTransport.h>
#include <PhosphorProtocol/ServiceConstants.h>
#include <PhosphorRules/FieldRegistry.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorScreens/Manager.h>
#include <PhosphorScreens/VirtualScreen.h>
#include <PhosphorWorkspaces/IActivityBackend.h>
#include <PhosphorWorkspaces/IVirtualDesktopBackend.h>
#include <PhosphorZones/Layout.h>
#include <PhosphorZones/LayoutRegistry.h>
#include <PhosphorZones/Zone.h>

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonObject>
#include <QRect>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QVariantMap>

#include <memory>
#include <optional>
#include <unistd.h>
#include <utility>

namespace {

using PhosphorEngineRuntime::EngineRuntime;
using PhosphorScreens::FakePhysicalScreenSource;
using PlasmaZones::CompositorWindowScreens;
using PlasmaZones::DaemonIpcServer;

const QString kScreenLeftName = QStringLiteral("DP-1");
const QString kScreenLeftId = QStringLiteral("Acme:DisplayLeft:1001");
const QString kScreenRightName = QStringLiteral("DP-2");
const QString kScreenRightId = QStringLiteral("Acme:DisplayRight:1002");

const QString kWindowInstance = QStringLiteral("11111111-2222-3333-4444-555555555555");
const QString kWindowId = QStringLiteral("org.example.editor|") + kWindowInstance;
const QString kOtherInstance = QStringLiteral("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee");
const QString kOtherWindowId = QStringLiteral("org.example.other|") + kOtherInstance;

class StubLayerShellTransport final : public PhosphorLayer::ILayerShellTransport
{
public:
    bool isSupported() const override
    {
        return false;
    }
    std::unique_ptr<PhosphorLayer::ITransportHandle> attach(QQuickWindow*,
                                                            const PhosphorLayer::TransportAttachArgs&) override
    {
        return nullptr;
    }
    CompositorLostCookie addCompositorLostCallback(CompositorLostCallback) override
    {
        return 1;
    }
    void removeCompositorLostCallback(CompositorLostCookie) override
    {
    }
};

class StubVirtualDesktopBackend final : public PhosphorWorkspaces::IVirtualDesktopBackend
{
    Q_OBJECT
public:
    explicit StubVirtualDesktopBackend(QObject* parent = nullptr)
        : PhosphorWorkspaces::IVirtualDesktopBackend(parent)
    {
        m_snapshot.desktops = {
            PhosphorWorkspaces::DesktopEntry{.position = 0,
                                             .id = QStringLiteral("desktop-1"),
                                             .name = QStringLiteral("Desktop 1")},
            PhosphorWorkspaces::DesktopEntry{.position = 1,
                                             .id = QStringLiteral("desktop-2"),
                                             .name = QStringLiteral("Desktop 2")},
        };
        m_snapshot.currentId = QStringLiteral("desktop-1");
        m_snapshot.rows = 1;
    }

    bool connectToSource() override
    {
        return true;
    }
    bool isReachable() const override
    {
        return true;
    }
    void subscribe() override
    {
    }
    void unsubscribe() override
    {
    }
    std::optional<Snapshot> readSnapshot() override
    {
        return m_snapshot;
    }
    void readSnapshotAsync(SnapshotCallback done) override
    {
        if (done) {
            done(m_snapshot);
        }
    }
    void setCurrentDesktop(const QString& desktopId) override
    {
        m_snapshot.currentId = desktopId;
        Q_EMIT currentChanged(desktopId);
    }
    void createDesktop(uint, const QString&, AnswerCallback done) override
    {
        if (done) {
            done(false);
        }
    }
    void removeDesktop(const QString&, AnswerCallback done) override
    {
        if (done) {
            done(false);
        }
    }
    void setDesktopName(const QString&, const QString&) override
    {
    }

private:
    Snapshot m_snapshot;
};

class StubActivityBackend final : public PhosphorWorkspaces::IActivityBackend
{
    Q_OBJECT
public:
    explicit StubActivityBackend(QObject* parent = nullptr)
        : PhosphorWorkspaces::IActivityBackend(parent)
    {
    }
    void connectToSource() override
    {
    }
    bool isRunning() const override
    {
        return true;
    }
    QString currentActivity() const override
    {
        return QStringLiteral("default");
    }
    QStringList activities() const override
    {
        return {QStringLiteral("default")};
    }
    QString activityName(const QString& activityId) const override
    {
        return activityId;
    }
    QString activityIcon(const QString&) const override
    {
        return {};
    }
};

PhosphorIpc::IpcReply callSync(PhosphorIpc::IpcClient& client, const QString& target, const QString& fn,
                               const QJsonArray& args = {})
{
    PhosphorIpc::IpcReply out;
    bool done = false;
    QEventLoop loop;
    client.call(
        target, fn, args,
        [&](const PhosphorIpc::IpcReply& reply) {
            out = reply;
            done = true;
            loop.quit();
        },
        5000);
    if (!done) {
        loop.exec();
    }
    return out;
}

bool connectClient(PhosphorIpc::IpcClient& client, const QString& socketPath)
{
    return client.connectToServer(socketPath);
}

struct DaemonCycle
{
    FakePhysicalScreenSource* screens = nullptr;
    StubVirtualDesktopBackend* desktops = nullptr;
    std::unique_ptr<EngineRuntime> runtime;
    std::unique_ptr<DaemonIpcServer> server;
    QString roleSocket;
    QString appSocket;
    QString screenSocket;

    bool start(const QString& dir, bool allowCompositor = true, bool includeRightScreen = true)
    {
        EngineRuntime::Platform platform;
        platform.layerShell = std::make_unique<StubLayerShellTransport>();
        auto screenSource = std::make_unique<FakePhysicalScreenSource>();
        screens = screenSource.get();
        screenSource->addScreen(kScreenLeftName, QRect(0, 0, 1920, 1080), kScreenLeftId);
        if (includeRightScreen) {
            screenSource->addScreen(kScreenRightName, QRect(1920, 0, 1920, 1080), kScreenRightId);
        }
        platform.physicalScreens = std::move(screenSource);
        auto desktopBackend = std::make_unique<StubVirtualDesktopBackend>();
        desktops = desktopBackend.get();
        platform.desktops = std::move(desktopBackend);
        platform.activities = std::make_unique<StubActivityBackend>();
        platform.useGeometrySensors = false;

        runtime = std::make_unique<EngineRuntime>(std::move(platform));
        if (!runtime->init()) {
            return false;
        }
        runtime->start();
        QCoreApplication::processEvents();

        roleSocket = QDir(dir).filePath(QStringLiteral("role.sock"));
        appSocket = QDir(dir).filePath(QStringLiteral("app.sock"));
        screenSocket = QDir(dir).filePath(QStringLiteral("screens.sock"));

        DaemonIpcServer::Options opts;
        opts.roleSocketPath = roleSocket;
        opts.appSocketPath = appSocket;
        opts.descriptorSocketPath.clear();
        opts.windowScreenSocketPath = screenSocket;
        opts.initialLocked = false;
        const qint64 selfPid = static_cast<qint64>(::getpid());
        opts.isCompositor = [allowCompositor, selfPid](qint64 pid) {
            return allowCompositor && pid == selfPid;
        };
        server = std::make_unique<DaemonIpcServer>(std::move(opts));
        return server->start(runtime.get());
    }

    void stop()
    {
        if (server) {
            server->stop();
            server.reset();
        }
        if (runtime) {
            runtime->stop();
            runtime.reset();
        }
        screens = nullptr;
        desktops = nullptr;
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    ~DaemonCycle()
    {
        stop();
    }
};

void pushMultiDesktopMetadata(PhosphorEngineRuntime::WindowTracker* tracker, const QString& instanceId,
                              const QString& appId, const QRect& frame, bool maximized = false, bool fullscreen = false)
{
    namespace Key = PhosphorProtocol::Service::WindowMetadataKey;
    QVariantMap extended;
    extended.insert(Key::IsMinimized, false);
    extended.insert(Key::IsMaximized, maximized);
    extended.insert(Key::IsFullscreen, fullscreen);
    extended.insert(Key::Width, frame.width());
    extended.insert(Key::Height, frame.height());
    extended.insert(Key::PositionX, frame.x());
    extended.insert(Key::PositionY, frame.y());
    extended.insert(Key::VirtualDesktops, QVariantList{1, 2});
    tracker->setWindowMetadata(instanceId, appId, QString(), QStringLiteral("Editor"), QString(), 1234, 1,
                               QStringLiteral("default"), 0, extended);
    const QString composite = appId + QLatin1Char('|') + instanceId;
    tracker->setFrameGeometry(composite, frame.x(), frame.y(), frame.width(), frame.height());
}

QString addTwoColumnSnappingLayout(EngineRuntime* runtime, const QString& screenId)
{
    auto* lm = runtime->layoutManager();
    auto* layout = new PhosphorZones::Layout(QStringLiteral("Test Columns"), lm);
    auto* z1 = new PhosphorZones::Zone(layout);
    z1->setRelativeGeometry(QRectF(0.0, 0.0, 0.5, 1.0));
    z1->setZoneNumber(1);
    layout->addZone(z1);
    auto* z2 = new PhosphorZones::Zone(layout);
    z2->setRelativeGeometry(QRectF(0.5, 0.0, 0.5, 1.0));
    z2->setZoneNumber(2);
    layout->addZone(z2);
    lm->addLayout(layout);
    lm->assignLayoutById(screenId, 1, QString(), layout->id().toString());
    lm->assignLayoutById(screenId, 2, QString(), QStringLiteral("scrolling:"));
    lm->saveAssignments();
    lm->saveLayouts();
    return z1->id().toString();
}

} // namespace

class TestDaemonWindowScreenResolver : public QObject
{
    Q_OBJECT

private:
    struct SavedEnvVar
    {
        QByteArray name;
        std::optional<QByteArray> value;
    };

    QList<SavedEnvVar> m_savedEnv;
    std::unique_ptr<QTemporaryDir> m_xdgDir;
    std::unique_ptr<QTemporaryDir> m_socketDir;

    void restoreEnv()
    {
        for (const SavedEnvVar& saved : std::as_const(m_savedEnv)) {
            if (saved.value.has_value()) {
                qputenv(saved.name.constData(), *saved.value);
            } else {
                qunsetenv(saved.name.constData());
            }
        }
        m_savedEnv.clear();
    }

private Q_SLOTS:
    void initTestCase()
    {
        PhosphorEngineRules::registerAllActions(PhosphorRules::ActionRegistry::instance());
        PhosphorEngineRules::registerPlacementFields(PhosphorRules::FieldRegistry::instance());
    }

    void init()
    {
        restoreEnv();
        m_xdgDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/pzw-xdg-XXXXXX"));
        QVERIFY(m_xdgDir->isValid());
        for (const char* const name : {"CONFIG", "DATA", "STATE", "CACHE"}) {
            const QString dirPath = QDir(m_xdgDir->path()).filePath(QString::fromLatin1(name));
            QVERIFY(QDir().mkpath(dirPath));
            const QByteArray envVar = QByteArray("XDG_") + name + "_HOME";
            const std::optional<QByteArray> prev = qEnvironmentVariableIsSet(envVar.constData())
                ? std::optional<QByteArray>(qgetenv(envVar.constData()))
                : std::nullopt;
            m_savedEnv.append(SavedEnvVar{envVar, prev});
            qputenv(envVar.constData(), dirPath.toUtf8());
        }
        m_socketDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/pzw-sock-XXXXXX"));
        QVERIFY(m_socketDir->isValid());
        const QByteArray runtimeVar("XDG_RUNTIME_DIR");
        const std::optional<QByteArray> prevRuntime = qEnvironmentVariableIsSet(runtimeVar.constData())
            ? std::optional<QByteArray>(qgetenv(runtimeVar.constData()))
            : std::nullopt;
        m_savedEnv.append(SavedEnvVar{runtimeVar, prevRuntime});
        qputenv(runtimeVar.constData(), m_socketDir->path().toUtf8());
    }

    void cleanup()
    {
        m_socketDir.reset();
        m_xdgDir.reset();
        restoreEnv();
    }

    void accessControlAllowsCompositorWhileLockedAndRejectsNonCompositor()
    {
        {
            DaemonCycle denied;
            QVERIFY(denied.start(m_socketDir->path(), /*allowCompositor=*/false));
            QVERIFY(denied.server->isWindowScreenListening());

            PhosphorIpc::IpcClient client;
            QVERIFY(connectClient(client, denied.screenSocket));
            const PhosphorIpc::IpcReply reply =
                callSync(client, QString(CompositorWindowScreens::TargetName), QStringLiteral("sync"),
                         QJsonArray{QJsonObject{{kWindowInstance, kScreenLeftId}}});
            QVERIFY(reply.isError());
            QCOMPARE(reply.errorCode, QString::fromLatin1(PhosphorIpc::ErrorCode::AccessDenied));
            QVERIFY(denied.runtime->windowTracker()->hostScreenForWindow(kWindowId).isEmpty());
        }
        {
            DaemonCycle allowed;
            QVERIFY(allowed.start(m_socketDir->path(), /*allowCompositor=*/true));
            allowed.server->setSessionLocked(true);

            PhosphorIpc::IpcClient client;
            QVERIFY(connectClient(client, allowed.screenSocket));
            const PhosphorIpc::IpcReply reply =
                callSync(client, QString(CompositorWindowScreens::TargetName), QStringLiteral("sync"),
                         QJsonArray{QJsonObject{{kWindowInstance, kScreenLeftId}}});
            QVERIFY(!reply.isError());
            QCOMPARE(allowed.runtime->windowTracker()->hostScreenForWindow(kWindowId), kScreenLeftId);
        }
    }

    void scrolledColumnPastEdgeKeepsOtherDesktopZoneAcrossRestart_data()
    {
        QTest::addColumn<bool>("maximized");
        QTest::addColumn<bool>("fullscreen");
        QTest::newRow("normal-past-edge") << false << false;
        QTest::newRow("maximized-past-edge") << true << false;
        QTest::newRow("fullscreen-past-edge") << false << true;
    }

    void scrolledColumnPastEdgeKeepsOtherDesktopZoneAcrossRestart()
    {
        QFETCH(bool, maximized);
        QFETCH(bool, fullscreen);

        // Frame center (2050, 540) lies over kScreenRightId [1920..3840), even though
        // the column belongs to kScreenLeftId's strip on desktop 2.
        const QRect pastEdgeFrame(1600, 40, 900, 1000);
        QString zoneId;

        // Session 1: snap window into desktop 1 zone on left screen, save state, then stop daemon.
        {
            DaemonCycle cycle1;
            QVERIFY(cycle1.start(m_socketDir->path()));
            zoneId = addTwoColumnSnappingLayout(cycle1.runtime.get(), kScreenLeftId);
            auto* tracker = cycle1.runtime->windowTracker();
            tracker->seedScreenDesktop(kScreenLeftId, 1);
            tracker->seedScreenDesktop(kScreenRightId, 1);
            pushMultiDesktopMetadata(tracker, kWindowInstance, QStringLiteral("org.example.editor"),
                                     QRect(0, 0, 960, 1080));
            cycle1.runtime->snapService()->windowSnapped(kWindowId, zoneId, kScreenLeftId);
            QCoreApplication::processEvents();
            QCOMPARE(tracker->getZoneForWindow(kWindowId), zoneId);

            // Switch to desktop 2 (scrolling) and simulate the scrolled column past the edge.
            tracker->screenDesktopChanged(kScreenLeftId, 2);
            pushMultiDesktopMetadata(tracker, kWindowInstance, QStringLiteral("org.example.editor"), pastEdgeFrame,
                                     maximized, fullscreen);
            cycle1.stop();
        }

        // Session 2 (restart #1) and Session 3 (repeated restart #2): sync retained
        // host screen BEFORE pruneStaleWindows, verify zone on desktop 1 survives both
        // pruneStaleWindows() and reapplyWindowAppearance() and restores on desktop 1.
        for (int restart = 1; restart <= 2; ++restart) {
            DaemonCycle cycle;
            QVERIFY(cycle.start(m_socketDir->path()));
            auto* tracker = cycle.runtime->windowTracker();
            tracker->seedScreenDesktop(kScreenLeftId, 2);
            tracker->seedScreenDesktop(kScreenRightId, 1);

            pushMultiDesktopMetadata(tracker, kWindowInstance, QStringLiteral("org.example.editor"), pastEdgeFrame,
                                     maximized, fullscreen);

            PhosphorIpc::IpcClient screenClient;
            QVERIFY(connectClient(screenClient, cycle.screenSocket));
            const PhosphorIpc::IpcReply syncReply =
                callSync(screenClient, QString(CompositorWindowScreens::TargetName), QStringLiteral("sync"),
                         QJsonArray{QJsonObject{{kWindowInstance, kScreenLeftId}}});
            QVERIFY(!syncReply.isError());
            QCOMPARE(tracker->hostScreenForWindow(kWindowId), kScreenLeftId);

            tracker->pruneStaleWindows({kWindowId});
            tracker->reapplyWindowAppearance();
            QCoreApplication::processEvents();

            // Switching back to desktop 1 on the left monitor must still have the zone
            // (reclaimed automatically on desktop switch, or restored on DaemonRestartSweep
            // when maximized/fullscreen).
            tracker->screenDesktopChanged(kScreenLeftId, 1);
            QCoreApplication::processEvents();
            if (tracker->getZoneForWindow(kWindowId).isEmpty()) {
                int snapX = 0;
                int snapY = 0;
                int snapW = 0;
                int snapH = 0;
                bool shouldSnap = false;
                cycle.runtime->snapService()->resolveWindowRestore(
                    kWindowId, kScreenLeftId, /*sticky=*/false,
                    static_cast<int>(PhosphorEngine::RestoreReason::DaemonRestartSweep), snapX, snapY, snapW, snapH,
                    shouldSnap);
                QVERIFY2(shouldSnap, qPrintable(QStringLiteral("restart %1 lost zone on desktop 1").arg(restart)));
                QVERIFY(snapW > 0 && snapH > 0);
            }
            QCOMPARE(tracker->getZoneForWindow(kWindowId), zoneId);

            if (restart == 1) {
                tracker->screenDesktopChanged(kScreenLeftId, 2);
            }
        }
    }

    void inSessionBridgeReconnectKeepsZoneWhenHostScreensSyncedBeforePrune()
    {
        const QRect pastEdgeFrame(1600, 40, 900, 1000);
        DaemonCycle cycle;
        QVERIFY(cycle.start(m_socketDir->path()));
        const QString zoneId = addTwoColumnSnappingLayout(cycle.runtime.get(), kScreenLeftId);
        auto* tracker = cycle.runtime->windowTracker();
        tracker->seedScreenDesktop(kScreenLeftId, 1);
        tracker->seedScreenDesktop(kScreenRightId, 1);

        pushMultiDesktopMetadata(tracker, kWindowInstance, QStringLiteral("org.example.editor"),
                                 QRect(0, 0, 960, 1080));
        cycle.runtime->snapService()->windowSnapped(kWindowId, zoneId, kScreenLeftId);
        QCoreApplication::processEvents();

        // Connect bridge + window-screen client, then disconnect both (in-session reconnect).
        {
            PhosphorPlacementIpc::IpcPlacementTransport transport(cycle.roleSocket);
            QSignalSpy connectedSpy(&transport, &PhosphorPlacementIpc::IpcPlacementTransport::connected);
            transport.start();
            QVERIFY(transport.isConnected() || connectedSpy.wait(3000));
            QSignalSpy bridgeRegSpy(cycle.server.get(), &DaemonIpcServer::compositorBridgeRegistered);
            transport.callAsync(
                this, PhosphorProtocol::Service::Interface::CompositorBridge, QStringLiteral("registerBridge"),
                {QStringLiteral("kwin"), QString::number(PhosphorProtocol::Service::ApiVersion), QStringList{}},
                [](const PhosphorCompositor::TransportReply&) { });
            QVERIFY(bridgeRegSpy.wait(3000));

            PhosphorIpc::IpcClient screenClient;
            QVERIFY(connectClient(screenClient, cycle.screenSocket));
            QVERIFY(!callSync(screenClient, QString(CompositorWindowScreens::TargetName), QStringLiteral("sync"),
                              QJsonArray{QJsonObject{{kWindowInstance, kScreenLeftId}}})
                         .isError());
            QCOMPARE(tracker->hostScreenForWindow(kWindowId), kScreenLeftId);

            QSignalSpy bridgeDiscSpy(cycle.server.get(), &DaemonIpcServer::compositorBridgeDisconnected);
            transport.stop();
            QVERIFY(bridgeDiscSpy.wait(3000));
        }

        // Disconnection must have cleared stale entries.
        QVERIFY(tracker->hostScreenForWindow(kWindowId).isEmpty());

        // Effect reconnects in the SAME daemon session while the column is past the edge.
        tracker->screenDesktopChanged(kScreenLeftId, 2);
        pushMultiDesktopMetadata(tracker, kWindowInstance, QStringLiteral("org.example.editor"), pastEdgeFrame);

        PhosphorIpc::IpcClient reconnectScreens;
        QVERIFY(connectClient(reconnectScreens, cycle.screenSocket));
        QVERIFY(!callSync(reconnectScreens, QString(CompositorWindowScreens::TargetName), QStringLiteral("sync"),
                          QJsonArray{QJsonObject{{kWindowInstance, kScreenLeftId}}})
                     .isError());

        tracker->pruneStaleWindows({kWindowId});
        tracker->reapplyWindowAppearance();
        QCoreApplication::processEvents();

        tracker->screenDesktopChanged(kScreenLeftId, 1);
        QCoreApplication::processEvents();
        if (tracker->getZoneForWindow(kWindowId).isEmpty()) {
            int snapX = 0;
            int snapY = 0;
            int snapW = 0;
            int snapH = 0;
            bool shouldSnap = false;
            cycle.runtime->snapService()->resolveWindowRestore(
                kWindowId, kScreenLeftId, false, static_cast<int>(PhosphorEngine::RestoreReason::DaemonRestartSweep),
                snapX, snapY, snapW, snapH, shouldSnap);
            QVERIFY(shouldSnap);
        }
        QCOMPARE(tracker->getZoneForWindow(kWindowId), zoneId);
    }

    void realMoveWhileDisconnectedOrAfterReconnectDropsZoneAndDoesNotPullBack()
    {
        const QRect movedToRightFrame(2200, 120, 900, 800); // genuinely moved onto right monitor
        QString zoneId;

        {
            DaemonCycle cycle1;
            QVERIFY(cycle1.start(m_socketDir->path()));
            zoneId = addTwoColumnSnappingLayout(cycle1.runtime.get(), kScreenLeftId);
            auto* tracker = cycle1.runtime->windowTracker();
            tracker->seedScreenDesktop(kScreenLeftId, 1);
            tracker->seedScreenDesktop(kScreenRightId, 1);
            pushMultiDesktopMetadata(tracker, kWindowInstance, QStringLiteral("org.example.editor"),
                                     QRect(0, 0, 960, 1080));
            cycle1.runtime->snapService()->windowSnapped(kWindowId, zoneId, kScreenLeftId);
            QCoreApplication::processEvents();
            cycle1.stop();
        }

        // Case A: window really moved to monitor B while daemon was down.
        // Effect dropped retained scroll screen, so windowScreens.sync omits it.
        {
            DaemonCycle cycle2;
            QVERIFY(cycle2.start(m_socketDir->path()));
            auto* tracker = cycle2.runtime->windowTracker();
            tracker->seedScreenDesktop(kScreenLeftId, 2);
            tracker->seedScreenDesktop(kScreenRightId, 1);
            pushMultiDesktopMetadata(tracker, kWindowInstance, QStringLiteral("org.example.editor"), movedToRightFrame);

            PhosphorIpc::IpcClient screenClient;
            QVERIFY(connectClient(screenClient, cycle2.screenSocket));
            QVERIFY(!callSync(screenClient, QString(CompositorWindowScreens::TargetName), QStringLiteral("sync"),
                              QJsonArray{QJsonObject{}})
                         .isError());
            QVERIFY(tracker->hostScreenForWindow(kWindowId).isEmpty());

            tracker->pruneStaleWindows({kWindowId});
            QCoreApplication::processEvents();

            tracker->screenDesktopChanged(kScreenLeftId, 1);
            int snapX = 0;
            int snapY = 0;
            int snapW = 0;
            int snapH = 0;
            bool shouldSnap = false;
            cycle2.runtime->snapService()->resolveWindowRestore(
                kWindowId, kScreenRightId, false, static_cast<int>(PhosphorEngine::RestoreReason::DaemonRestartSweep),
                snapX, snapY, snapW, snapH, shouldSnap);
            QVERIFY(!shouldSnap);
            QVERIFY(tracker->getZoneForWindow(kWindowId).isEmpty());
        }

        // Case B: window retained initially, then moved/released after reconnect (remove()).
        {
            DaemonCycle cycle3;
            QVERIFY(cycle3.start(m_socketDir->path()));
            const QString zone3 = addTwoColumnSnappingLayout(cycle3.runtime.get(), kScreenLeftId);
            auto* tracker = cycle3.runtime->windowTracker();
            tracker->seedScreenDesktop(kScreenLeftId, 1);
            tracker->seedScreenDesktop(kScreenRightId, 1);
            pushMultiDesktopMetadata(tracker, kWindowInstance, QStringLiteral("org.example.editor"),
                                     QRect(0, 0, 960, 1080));
            cycle3.runtime->snapService()->windowSnapped(kWindowId, zone3, kScreenLeftId);
            QCoreApplication::processEvents();

            PhosphorIpc::IpcClient screenClient;
            QVERIFY(connectClient(screenClient, cycle3.screenSocket));
            QVERIFY(!callSync(screenClient, QString(CompositorWindowScreens::TargetName), QStringLiteral("set"),
                              QJsonArray{kWindowId, kScreenLeftId})
                         .isError());
            QCOMPARE(tracker->hostScreenForWindow(kWindowId), kScreenLeftId);

            // User moves window to right monitor -> effect calls remove() and updates frame.
            QVERIFY(!callSync(screenClient, QString(CompositorWindowScreens::TargetName), QStringLiteral("remove"),
                              QJsonArray{kWindowId})
                         .isError());
            QVERIFY(tracker->hostScreenForWindow(kWindowId).isEmpty());
            tracker->setFrameGeometry(kWindowId, movedToRightFrame.x(), movedToRightFrame.y(),
                                      movedToRightFrame.width(), movedToRightFrame.height());
            tracker->reapplyWindowAppearance();
            QCoreApplication::processEvents();
            QVERIFY(tracker->getZoneForWindow(kWindowId).isEmpty());
        }
    }

    void closePruneDisconnectedScreenAndTeardownAreCleanAndSafe()
    {
        DaemonCycle cycle;
        QVERIFY(cycle.start(m_socketDir->path()));
        auto* tracker = cycle.runtime->windowTracker();

        pushMultiDesktopMetadata(tracker, kWindowInstance, QStringLiteral("org.example.editor"),
                                 QRect(1600, 40, 900, 1000));
        pushMultiDesktopMetadata(tracker, kOtherInstance, QStringLiteral("org.example.other"),
                                 QRect(100, 100, 800, 600));

        PhosphorIpc::IpcClient screenClient;
        QVERIFY(connectClient(screenClient, cycle.screenSocket));
        QVERIFY(!callSync(screenClient, QString(CompositorWindowScreens::TargetName), QStringLiteral("sync"),
                          QJsonArray{QJsonObject{{kWindowInstance, kScreenLeftId}, {kOtherInstance, kScreenLeftId}}})
                     .isError());
        QCOMPARE(tracker->hostScreenForWindow(kWindowId), kScreenLeftId);
        QCOMPARE(tracker->hostScreenForWindow(kOtherWindowId), kScreenLeftId);

        // 1. Closing kWindowId triggers WindowRegistry::windowDisappeared -> removes stale map entry.
        tracker->windowClosed(kWindowId, kScreenLeftId);
        QVERIFY(tracker->hostScreenForWindow(kWindowId).isEmpty());
        QCOMPARE(tracker->hostScreenForWindow(kOtherWindowId), kScreenLeftId);

        // 2. pruneStaleWindows without kOtherWindowId removes it via WindowRegistry::pruneStaleInstances.
        const QString aliveOnly = QStringLiteral("org.example.alive|99999999-9999-9999-9999-999999999999");
        tracker->pruneStaleWindows({aliveOnly});
        QVERIFY(tracker->hostScreenForWindow(kOtherWindowId).isEmpty());

        // 3. Disconnected/unknown screen reported by compositor fails closed.
        QVERIFY(!callSync(screenClient, QString(CompositorWindowScreens::TargetName), QStringLiteral("set"),
                          QJsonArray{aliveOnly, QStringLiteral("Acme:Gone:9999")})
                     .isError());
        QVERIFY(tracker->hostScreenForWindow(aliveOnly).isEmpty());

        // 4. Stopping DaemonIpcServer clears WindowTracker::setWindowScreenResolver cleanly
        //    so subsequent tracker calls never touch destroyed server state.
        QVERIFY(!callSync(screenClient, QString(CompositorWindowScreens::TargetName), QStringLiteral("set"),
                          QJsonArray{aliveOnly, kScreenLeftId})
                     .isError());
        QCOMPARE(tracker->hostScreenForWindow(aliveOnly), kScreenLeftId);
        cycle.server->stop();
        cycle.server.reset();
        QVERIFY(tracker->hostScreenForWindow(aliveOnly).isEmpty());
        QCOMPARE(tracker->liveScreenForWindow(aliveOnly), QString());
    }

    void splitMonitorVirtualScreenPreservedAcrossRestart()
    {
        const QString vsLeft = kScreenLeftId + QStringLiteral("/vs:0");
        const QString vsRight = kScreenLeftId + QStringLiteral("/vs:1");
        const QRect overRightHalfFrame(1200, 40, 800, 1000); // center x=1600 -> over vs:1
        QString zoneId;

        PhosphorScreens::VirtualScreenConfig splitCfg;
        splitCfg.physicalScreenId = kScreenLeftId;
        splitCfg.screens = {
            PhosphorScreens::VirtualScreenDef{.id = vsLeft,
                                              .physicalScreenId = kScreenLeftId,
                                              .displayName = QStringLiteral("Left"),
                                              .region = QRectF(0.0, 0.0, 0.5, 1.0),
                                              .index = 0},
            PhosphorScreens::VirtualScreenDef{.id = vsRight,
                                              .physicalScreenId = kScreenLeftId,
                                              .displayName = QStringLiteral("Right"),
                                              .region = QRectF(0.5, 0.0, 0.5, 1.0),
                                              .index = 1},
        };

        {
            DaemonCycle cycle1;
            QVERIFY(cycle1.start(m_socketDir->path()));
            QVERIFY(cycle1.runtime->settings()->setVirtualScreenConfig(kScreenLeftId, splitCfg));
            QTRY_VERIFY(cycle1.runtime->screenManager()->effectiveScreenIds().contains(vsRight));
            zoneId = addTwoColumnSnappingLayout(cycle1.runtime.get(), vsLeft);
            auto* tracker = cycle1.runtime->windowTracker();
            tracker->seedScreenDesktop(vsLeft, 1);
            tracker->seedScreenDesktop(vsRight, 1);
            pushMultiDesktopMetadata(tracker, kWindowInstance, QStringLiteral("org.example.editor"),
                                     QRect(0, 0, 480, 1080));
            cycle1.runtime->snapService()->windowSnapped(kWindowId, zoneId, vsLeft);
            QCoreApplication::processEvents();
            cycle1.stop();
        }

        {
            DaemonCycle cycle2;
            QVERIFY(cycle2.start(m_socketDir->path()));
            QTRY_VERIFY(cycle2.runtime->screenManager()->effectiveScreenIds().contains(vsRight));
            auto* tracker = cycle2.runtime->windowTracker();
            tracker->seedScreenDesktop(vsLeft, 2);
            tracker->seedScreenDesktop(vsRight, 1);
            pushMultiDesktopMetadata(tracker, kWindowInstance, QStringLiteral("org.example.editor"),
                                     overRightHalfFrame);

            PhosphorIpc::IpcClient screenClient;
            QVERIFY(connectClient(screenClient, cycle2.screenSocket));
            QVERIFY(!callSync(screenClient, QString(CompositorWindowScreens::TargetName), QStringLiteral("sync"),
                              QJsonArray{QJsonObject{{kWindowInstance, vsLeft}}})
                         .isError());
            QCOMPARE(tracker->hostScreenForWindow(kWindowId, vsRight), vsLeft);

            tracker->pruneStaleWindows({kWindowId});
            QCoreApplication::processEvents();

            tracker->screenDesktopChanged(vsLeft, 1);
            QCoreApplication::processEvents();
            if (tracker->getZoneForWindow(kWindowId).isEmpty()) {
                int snapX = 0;
                int snapY = 0;
                int snapW = 0;
                int snapH = 0;
                bool shouldSnap = false;
                cycle2.runtime->snapService()->resolveWindowRestore(
                    kWindowId, vsLeft, false, static_cast<int>(PhosphorEngine::RestoreReason::DaemonRestartSweep),
                    snapX, snapY, snapW, snapH, shouldSnap);
                QVERIFY(shouldSnap);
            }
            QCOMPARE(tracker->getZoneForWindow(kWindowId), zoneId);
        }
    }

    void compositorDisconnectClearsScreensDespiteIdleNonCompositorConnection()
    {
        DaemonCycle cycle;
        QVERIFY(cycle.start(m_socketDir->path()));
        auto* tracker = cycle.runtime->windowTracker();

        // Keep two idle connections open (simulating non-compositor same-UID
        // peers holding socket FDs) alongside the authenticated compositor client.
        PhosphorIpc::IpcClient idleClient1;
        PhosphorIpc::IpcClient idleClient2;
        PhosphorIpc::IpcClient compositorClient;
        QVERIFY(connectClient(idleClient1, cycle.screenSocket));
        QVERIFY(connectClient(idleClient2, cycle.screenSocket));
        QVERIFY(connectClient(compositorClient, cycle.screenSocket));
        QTRY_COMPARE(idleClient1.state(), PhosphorIpc::IpcClient::State::Connected);
        QTRY_COMPARE(idleClient2.state(), PhosphorIpc::IpcClient::State::Connected);
        QTRY_COMPARE(compositorClient.state(), PhosphorIpc::IpcClient::State::Connected);

        QVERIFY(!callSync(compositorClient, QString(CompositorWindowScreens::TargetName), QStringLiteral("set"),
                          QJsonArray{kWindowId, kScreenLeftId})
                     .isError());
        QCOMPARE(tracker->hostScreenForWindow(kWindowId), kScreenLeftId);

        // Closing an idle non-compositor connection must NOT clear compositor entries.
        idleClient1.close();
        QTRY_COMPARE(idleClient1.state(), PhosphorIpc::IpcClient::State::Unconnected);
        QCoreApplication::processEvents();
        QCOMPARE(tracker->hostScreenForWindow(kWindowId), kScreenLeftId);

        // Closing the authenticated compositor connection MUST clear m_windowScreens
        // even though idleClient2 is still connected to the router.
        compositorClient.close();
        QTRY_VERIFY(tracker->hostScreenForWindow(kWindowId).isEmpty());
        QCOMPARE(idleClient2.state(), PhosphorIpc::IpcClient::State::Connected);
    }

    void defaultWindowScreenSocketPathHonorsEnvOverride()
    {
        const QByteArray envVar("PLASMAZONES_WINDOW_SCREENS_SOCKET");
        const std::optional<QByteArray> prev = qEnvironmentVariableIsSet(envVar.constData())
            ? std::optional<QByteArray>(qgetenv(envVar.constData()))
            : std::nullopt;
        m_savedEnv.append(SavedEnvVar{envVar, prev});

        qputenv(envVar.constData(), "  /tmp/custom-window-screens.sock  ");
        QCOMPARE(PlasmaZones::defaultPlacementWindowScreenSocketPath(),
                 QStringLiteral("/tmp/custom-window-screens.sock"));

        qputenv(envVar.constData(), "   ");
        const QString fallback = PlasmaZones::defaultPlacementWindowScreenSocketPath();
        QVERIFY(fallback.contains(QStringLiteral("plasmazones-screens-")));
        QVERIFY(fallback.endsWith(QStringLiteral(".sock")));

        qunsetenv(envVar.constData());
        QCOMPARE(PlasmaZones::defaultPlacementWindowScreenSocketPath(), fallback);
    }
};

QTEST_MAIN(TestDaemonWindowScreenResolver)
#include "test_daemon_window_screen_resolver.moc"
