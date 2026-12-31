// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_daemon_watcher_controller.cpp
 * @brief Verifies DaemonWatcher and DaemonController async placement IPC
 *        presence tracking, systemctl sequencing, busy re-entrancy guard,
 *        daemon.quit() fallback, and destruction safety.
 */

#include "daemoncontroller.h"
#include "daemonwatcher.h"

#include <PhosphorIpc/IpcClient.h>
#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorPlacementIpc/Names.h>
#include <PhosphorPlacementIpc/PlacementTypes.h>

#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>
#include <utility>
#include <vector>

using namespace PlasmaZones;

namespace {

class FakePlacementTarget : public QObject
{
    Q_OBJECT

public:
    QString hostName = QStringLiteral("plasmazones");
    bool inProcess = false;
    bool running = true;
    bool returnMalformed = false;
    mutable int statusCalls = 0;

    Q_INVOKABLE QJsonObject status() const
    {
        ++statusCalls;
        if (returnMalformed) {
            return QJsonObject{{QStringLiteral("bad"), true}};
        }
        PhosphorPlacementIpc::PlacementStatus s;
        s.running = running;
        s.locked = false;
        s.apiMajor = PhosphorPlacementIpc::ApiMajor;
        s.apiMinor = PhosphorPlacementIpc::ApiMinor;
        s.hostName = hostName;
        s.inProcess = inProcess;
        if (!inProcess) {
            s.capabilities = {QString(PhosphorPlacementIpc::Capability::Bridge),
                              QString(PhosphorPlacementIpc::Capability::Quit)};
        }
        return s.toJson();
    }

Q_SIGNALS:
    void statusChanged(const QJsonObject& status);
};

class FakeStatuslessPlacementTarget : public QObject
{
    Q_OBJECT

public:
    mutable int pingCalls = 0;

    Q_INVOKABLE bool ping() const
    {
        ++pingCalls;
        return true;
    }

Q_SIGNALS:
    void statusChanged(const QJsonObject& status);
};

class FakeDaemonTarget : public QObject
{
    Q_OBJECT

public:
    int quitCalls = 0;

    Q_INVOKABLE void quit()
    {
        ++quitCalls;
    }
};

/// Isolated in-process placement IPC server. Declares IpcRouter AFTER targets
/// so targets always outlive router teardown.
struct FakeIpcServer
{
    QTemporaryDir dir;
    QString socketPath;
    FakePlacementTarget placement;
    FakeDaemonTarget daemon;
    PhosphorIpc::IpcRouter router;

    explicit FakeIpcServer(QString hostName = QStringLiteral("plasmazones"), bool inProcess = false,
                           bool registerDaemonTarget = true)
    {
        placement.hostName = std::move(hostName);
        placement.inProcess = inProcess;
        if (!dir.isValid()) {
            return;
        }
        socketPath = dir.filePath(QStringLiteral("placement.sock"));
        (void)router.registerTarget(QString(PhosphorPlacementIpc::Target::Placement), &placement);
        if (registerDaemonTarget) {
            (void)router.registerTarget(QString(PhosphorPlacementIpc::Target::Daemon), &daemon);
        }
    }

    ~FakeIpcServer()
    {
        stop();
    }

    bool start()
    {
        return !socketPath.isEmpty() && router.start(socketPath);
    }

    void stop()
    {
        router.stop();
    }

    bool fence(const QString& fn = QStringLiteral("status")) const
    {
        PhosphorIpc::IpcClient probe;
        if (!probe.connectToServer(socketPath)) {
            return false;
        }
        bool done = false;
        probe.call(QString(PhosphorPlacementIpc::Target::Placement), fn, QJsonArray{},
                   [&done](const PhosphorIpc::IpcReply&) {
                       done = true;
                   });
        return QTest::qWaitFor([&done] {
            return done;
        });
    }
};

} // namespace

struct PendingSystemctlCall
{
    QStringList args;
    DaemonController::SystemctlCallback callback;
};

class TestDaemonWatcherController : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void daemonWatcher_emptySocketStaysFalse()
    {
        DaemonWatcher watcher(QString{});
        QVERIFY(!watcher.isRunning());
        QVERIFY(!watcher.isOtherPlacementHostRunning());
    }

    void daemonWatcher_tracksConnectDisconnectAndReconnect()
    {
        FakeIpcServer server;
        QVERIFY(!server.socketPath.isEmpty());

        DaemonWatcher watcher(server.socketPath);
        QSignalSpy runningSpy(&watcher, &DaemonWatcher::runningChanged);
        QVERIFY(!watcher.isRunning());

        QVERIFY(server.start());
        QTRY_VERIFY(watcher.isRunning());
        QCOMPARE(runningSpy.count(), 1);

        server.stop();
        QTRY_VERIFY(!watcher.isRunning());
        QCOMPARE(runningSpy.count(), 2);

        QVERIFY(server.start());
        QTRY_VERIFY(watcher.isRunning());
        QCOMPARE(runningSpy.count(), 3);
    }

    void daemonController_tracksPresenceAndRefreshesEnabledState()
    {
        FakeIpcServer server;
        QVERIFY(!server.socketPath.isEmpty());

        QList<QStringList> calls;
        QString enabledOutput = QStringLiteral("disabled");
        auto runner = [&](const QStringList& args, DaemonController::SystemctlCallback cb) {
            calls.append(args);
            if (cb) {
                cb(true, args.contains(QStringLiteral("is-enabled")) ? enabledOutput : QString());
            }
        };

        DaemonController controller(server.socketPath, runner);
        QVERIFY(!controller.isRunning());
        QVERIFY(!controller.isEnabled());
        QCOMPARE(calls.size(), 1);
        QCOMPARE(calls.first(),
                 (QStringList{QStringLiteral("--user"), QStringLiteral("is-enabled"),
                              QStringLiteral("plasmazones.service")}));

        enabledOutput = QStringLiteral("enabled");
        QVERIFY(server.start());
        QTRY_VERIFY(controller.isRunning());
        QVERIFY(controller.isEnabled());

        enabledOutput = QStringLiteral("disabled");
        server.stop();
        QTRY_VERIFY(!controller.isRunning());
        QVERIFY(!controller.isEnabled());
    }

    void daemonController_setEnabledSequencesAndDropsOverlapWhileBusy()
    {
        std::vector<PendingSystemctlCall> pending;
        QList<QStringList> recorded;
        auto runner = [&](const QStringList& args, DaemonController::SystemctlCallback cb) {
            recorded.append(args);
            pending.push_back(PendingSystemctlCall{args, std::move(cb)});
        };
        const auto finishNext = [&](bool success, const QString& output = {}) -> bool {
            if (pending.empty()) {
                return false;
            }
            PendingSystemctlCall call = std::move(pending.front());
            pending.erase(pending.begin());
            if (call.callback) {
                call.callback(success, output);
            }
            return true;
        };

        DaemonController controller(QString{}, runner);
        QCOMPARE(recorded.size(), 1);
        QVERIFY(finishNext(true, QStringLiteral("disabled")));
        QVERIFY(!controller.isEnabled());
        QVERIFY(!controller.isBusy());

        QSignalSpy busySpy(&controller, &DaemonController::busyChanged);
        controller.setEnabled(true);
        QVERIFY(controller.isBusy());
        QCOMPARE(busySpy.count(), 1);
        QCOMPARE(recorded.last().at(1), QStringLiteral("unmask"));

        // Overlapping click while busy is dropped cleanly.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("setEnabled.*dropped")));
        controller.setEnabled(false);
        QCOMPARE(pending.size(), static_cast<size_t>(1));

        // unmask -> enable -> (is-enabled + start chain: unmask -> reset-failed -> start)
        QVERIFY(finishNext(true));
        QCOMPARE(recorded.last().at(1), QStringLiteral("enable"));
        QVERIFY(finishNext(true));
        QVERIFY(!controller.isBusy());
        QCOMPARE(busySpy.count(), 2);

        // Drain is-enabled and start chain.
        QVERIFY(finishNext(true, QStringLiteral("enabled")));
        QVERIFY(controller.isEnabled());
        QVERIFY(!pending.empty());
        QCOMPARE(pending.front().args.at(1), QStringLiteral("unmask"));
        QVERIFY(finishNext(true));
        QVERIFY(!pending.empty());
        QCOMPARE(pending.front().args.at(1), QStringLiteral("reset-failed"));
        QVERIFY(finishNext(true));
        QVERIFY(!pending.empty());
        QCOMPARE(pending.front().args.at(1), QStringLiteral("start"));
        QVERIFY(finishNext(true));
        QVERIFY(pending.empty());
    }

    void daemonController_stopFallsBackToIpcQuitAndStartCancelsStaleStop()
    {
        FakeIpcServer server;
        QVERIFY(server.start());

        std::vector<PendingSystemctlCall> pending;
        auto runner = [&](const QStringList& args, DaemonController::SystemctlCallback cb) {
            pending.push_back(PendingSystemctlCall{args, std::move(cb)});
        };

        DaemonController controller(server.socketPath, runner);
        QTRY_VERIFY(controller.isRunning());
        pending.clear();

        // stopDaemon runs systemctl stop; when the host is still connected after
        // systemctl returns (e.g. manually started daemon), it sends daemon.quit().
        controller.stopDaemon();
        QCOMPARE(pending.size(), static_cast<size_t>(1));
        QCOMPARE(pending.front().args.at(1), QStringLiteral("stop"));
        auto stopCb = std::move(pending.front().callback);
        pending.clear();
        stopCb(true, QString());

        QTRY_COMPARE(server.daemon.quitCalls, 1);

        // Now verify startDaemon() cancels a stale in-flight stop callback so
        // it never emits daemon.quit().
        controller.stopDaemon();
        QCOMPARE(pending.size(), static_cast<size_t>(1));
        auto staleStopCb = std::move(pending.front().callback);
        pending.clear();

        controller.startDaemon();
        staleStopCb(true, QString());

        // Trigger another real stop to act as a FIFO fence on the IPC connection.
        controller.stopDaemon();
        QCOMPARE(pending.size(), static_cast<size_t>(1));
        auto fenceStopCb = std::move(pending.front().callback);
        pending.clear();
        fenceStopCb(true, QString());

        QTRY_COMPARE(server.daemon.quitCalls, 2);
    }

    void daemonController_destroyedDuringPendingCallbacksDoesNotCrash()
    {
        std::vector<PendingSystemctlCall> pending;
        auto runner = [&](const QStringList& args, DaemonController::SystemctlCallback cb) {
            pending.push_back(PendingSystemctlCall{args, std::move(cb)});
        };

        {
            DaemonController controller(QString{}, runner);
            controller.setEnabled(true);
            QVERIFY(pending.size() >= 2);
        }

        // Delivering callbacks after controller destruction must be a safe no-op.
        for (auto& call : pending) {
            if (call.callback) {
                call.callback(true, QStringLiteral("enabled"));
            }
        }
    }

    void daemonController_unmasksLegacyMaskedUnitOnRefresh()
    {
        std::vector<PendingSystemctlCall> pending;
        QList<QStringList> recorded;
        auto runner = [&](const QStringList& args, DaemonController::SystemctlCallback cb) {
            recorded.append(args);
            pending.push_back(PendingSystemctlCall{args, std::move(cb)});
        };
        const auto finishNext = [&](bool success, const QString& output = {}) -> bool {
            if (pending.empty()) {
                return false;
            }
            PendingSystemctlCall call = std::move(pending.front());
            pending.erase(pending.begin());
            if (call.callback) {
                call.callback(success, output);
            }
            return true;
        };

        DaemonController controller(QString{}, runner);
        QSignalSpy busySpy(&controller, &DaemonController::busyChanged);
        QCOMPARE(recorded.size(), 1);
        QCOMPARE(recorded.last().at(1), QStringLiteral("is-enabled"));

        // A unit masked by PlasmaZones 3.x triggers a one-shot unmask and re-check.
        QVERIFY(finishNext(false, QStringLiteral("masked")));
        QVERIFY(!controller.isEnabled());
        QVERIFY(controller.isBusy());
        QCOMPARE(busySpy.count(), 1);
        QCOMPARE(
            recorded.last(),
            (QStringList{QStringLiteral("--user"), QStringLiteral("unmask"), QStringLiteral("plasmazones.service")}));

        QVERIFY(finishNext(true));
        QVERIFY(!controller.isBusy());
        QCOMPARE(busySpy.count(), 2);
        QCOMPARE(recorded.last().at(1), QStringLiteral("is-enabled"));

        QVERIFY(finishNext(false, QStringLiteral("disabled")));
        QVERIFY(!controller.isEnabled());
        QVERIFY(pending.empty());

        // Guard against an infinite loop if a system-level mask stays masked after unmask.
        recorded.clear();
        DaemonController stubborn(QString{}, runner);
        QVERIFY(finishNext(false, QStringLiteral("masked")));
        QCOMPARE(recorded.last().at(1), QStringLiteral("unmask"));
        QVERIFY(finishNext(false));
        QCOMPARE(recorded.last().at(1), QStringLiteral("is-enabled"));
        QVERIFY(finishNext(false, QStringLiteral("masked")));
        QVERIFY(pending.empty());
        QCOMPARE(recorded.size(), 3);
    }

    void daemonController_setEnabledFalseUnmasksAndDisablesWithoutMasking()
    {
        FakeIpcServer server;
        QVERIFY(server.start());

        std::vector<PendingSystemctlCall> pending;
        QList<QStringList> recorded;
        auto runner = [&](const QStringList& args, DaemonController::SystemctlCallback cb) {
            recorded.append(args);
            pending.push_back(PendingSystemctlCall{args, std::move(cb)});
        };
        const auto finishNext = [&](bool success, const QString& output = {}) -> bool {
            if (pending.empty()) {
                return false;
            }
            PendingSystemctlCall call = std::move(pending.front());
            pending.erase(pending.begin());
            if (call.callback) {
                call.callback(success, output);
            }
            return true;
        };

        DaemonController controller(server.socketPath, runner);
        QTRY_VERIFY(controller.isRunning());
        while (finishNext(true, QStringLiteral("enabled"))) { }
        QVERIFY(controller.isEnabled());
        recorded.clear();

        QSignalSpy busySpy(&controller, &DaemonController::busyChanged);
        controller.setEnabled(false);
        QVERIFY(controller.isBusy());
        QCOMPARE(busySpy.count(), 1);
        QCOMPARE(recorded.last().at(1), QStringLiteral("unmask"));

        // unmask -> disable -> is-enabled + stop (never mask).
        QVERIFY(finishNext(true));
        QCOMPARE(recorded.last().at(1), QStringLiteral("disable"));
        QVERIFY(finishNext(true));
        QVERIFY(!controller.isBusy());
        QCOMPARE(busySpy.count(), 2);

        QVERIFY(finishNext(false, QStringLiteral("disabled")));
        QVERIFY(!controller.isEnabled());
        QVERIFY(!pending.empty());
        QCOMPARE(pending.front().args.at(1), QStringLiteral("stop"));
        QVERIFY(finishNext(true));
        QVERIFY(pending.empty());

        for (const QStringList& args : std::as_const(recorded)) {
            QVERIFY2(!args.contains(QStringLiteral("mask")),
                     qPrintable(QStringLiteral("unexpected mask call: %1").arg(args.join(QLatin1Char(' ')))));
        }
    }

    void daemonController_doesNotUnmaskRuntimeMaskedUnit()
    {
        std::vector<PendingSystemctlCall> pending;
        QList<QStringList> recorded;
        auto runner = [&](const QStringList& args, DaemonController::SystemctlCallback cb) {
            recorded.append(args);
            pending.push_back(PendingSystemctlCall{args, std::move(cb)});
        };
        const auto finishNext = [&](bool success, const QString& output = {}) -> bool {
            if (pending.empty()) {
                return false;
            }
            PendingSystemctlCall call = std::move(pending.front());
            pending.erase(pending.begin());
            if (call.callback) {
                call.callback(success, output);
            }
            return true;
        };

        DaemonController controller(QString{}, runner);
        QCOMPARE(recorded.size(), 1);
        QCOMPARE(recorded.last().at(1), QStringLiteral("is-enabled"));

        // Runtime masks ("masked-runtime") are not legacy 3.x persistent masks.
        QVERIFY(finishNext(false, QStringLiteral("masked-runtime")));
        QVERIFY(!controller.isEnabled());
        QVERIFY(!controller.isBusy());
        QVERIFY(pending.empty());
        QCOMPARE(recorded.size(), 1);
    }

    void daemonController_noParallelUnmaskWhenActionStartsBeforeRefreshLands()
    {
        // Case 1: setEnabled(true) starts while initial is-enabled is still in flight.
        {
            std::vector<PendingSystemctlCall> pending;
            QList<QStringList> recorded;
            auto runner = [&](const QStringList& args, DaemonController::SystemctlCallback cb) {
                recorded.append(args);
                pending.push_back(PendingSystemctlCall{args, std::move(cb)});
            };

            DaemonController controller(QString{}, runner);
            QCOMPARE(pending.size(), static_cast<size_t>(1));
            QCOMPARE(pending.front().args.at(1), QStringLiteral("is-enabled"));

            controller.setEnabled(true);
            QCOMPARE(pending.size(), static_cast<size_t>(2));
            QCOMPARE(pending.back().args.at(1), QStringLiteral("unmask"));

            // Initial is-enabled lands with "masked" while setEnabled's unmask is in flight.
            PendingSystemctlCall refresh = std::move(pending.front());
            pending.erase(pending.begin());
            refresh.callback(false, QStringLiteral("masked"));

            // Must NOT enqueue a parallel unmask.
            QCOMPARE(pending.size(), static_cast<size_t>(1));
            QCOMPARE(pending.front().args.at(1), QStringLiteral("unmask"));
        }

        // Case 2: startDaemon() starts while initial is-enabled is still in flight.
        {
            std::vector<PendingSystemctlCall> pending;
            QList<QStringList> recorded;
            auto runner = [&](const QStringList& args, DaemonController::SystemctlCallback cb) {
                recorded.append(args);
                pending.push_back(PendingSystemctlCall{args, std::move(cb)});
            };

            DaemonController controller(QString{}, runner);
            QCOMPARE(pending.size(), static_cast<size_t>(1));
            QCOMPARE(pending.front().args.at(1), QStringLiteral("is-enabled"));

            controller.startDaemon();
            QCOMPARE(pending.size(), static_cast<size_t>(2));
            QCOMPARE(pending.back().args.at(1), QStringLiteral("unmask"));

            // Initial is-enabled lands with "masked" while startDaemon's unmask is in flight.
            PendingSystemctlCall refresh = std::move(pending.front());
            pending.erase(pending.begin());
            refresh.callback(false, QStringLiteral("masked"));

            // Must NOT enqueue a parallel unmask.
            QCOMPARE(pending.size(), static_cast<size_t>(1));
            QCOMPARE(pending.front().args.at(1), QStringLiteral("unmask"));
        }

        // Case 3: stopDaemon() is in flight when an IPC-driven refresh returns "masked".
        {
            FakeIpcServer server;
            QVERIFY(server.start());

            std::vector<PendingSystemctlCall> pending;
            auto runner = [&](const QStringList& args, DaemonController::SystemctlCallback cb) {
                pending.push_back(PendingSystemctlCall{args, std::move(cb)});
            };

            DaemonController controller(server.socketPath, runner);
            QTRY_VERIFY(controller.isRunning());
            // Keep only the latest in-flight is-enabled call from ready().
            while (pending.size() > 1) {
                pending.erase(pending.begin());
            }
            QCOMPARE(pending.front().args.at(1), QStringLiteral("is-enabled"));

            controller.stopDaemon();
            QCOMPARE(pending.size(), static_cast<size_t>(2));
            QCOMPARE(pending.back().args.at(1), QStringLiteral("stop"));

            // Refresh lands with "masked" while stopDaemon is active; must not overlap unmask.
            PendingSystemctlCall refresh = std::move(pending.front());
            pending.erase(pending.begin());
            refresh.callback(false, QStringLiteral("masked"));
            QCOMPARE(pending.size(), static_cast<size_t>(1));
            QCOMPARE(pending.front().args.at(1), QStringLiteral("stop"));
        }
    }

    void daemonWatcher_ignoresForeignPlacementHostsAndTracksHostSwap()
    {
        // Case 1: In-process compositor host (Phosphor) serves placement.sock
        // without PlasmaZones daemon identity.
        {
            FakeIpcServer phosphorServer(QStringLiteral("phosphor"), /*inProcess=*/true,
                                         /*registerDaemonTarget=*/false);
            QVERIFY(phosphorServer.start());

            DaemonWatcher watcher(phosphorServer.socketPath);
            QSignalSpy runningSpy(&watcher, &DaemonWatcher::runningChanged);
            QSignalSpy otherHostSpy(&watcher, &DaemonWatcher::otherPlacementHostRunningChanged);

            QTRY_VERIFY(watcher.isOtherPlacementHostRunning());
            QVERIFY(!watcher.isRunning());
            QCOMPARE(runningSpy.count(), 0);
            QCOMPARE(otherHostSpy.count(), 1);
            QVERIFY(phosphorServer.placement.statusCalls >= 1);

            phosphorServer.stop();
            QTRY_VERIFY(!watcher.isOtherPlacementHostRunning());
            QVERIFY(!watcher.isRunning());
            QCOMPARE(runningSpy.count(), 0);
            QCOMPARE(otherHostSpy.count(), 2);

            // Now PlasmaZones daemon binds the same socket path.
            phosphorServer.placement.hostName = QStringLiteral("plasmazones");
            phosphorServer.placement.inProcess = false;
            QVERIFY(phosphorServer.start());
            QTRY_VERIFY(watcher.isRunning());
            QVERIFY(!watcher.isOtherPlacementHostRunning());
            QCOMPARE(runningSpy.count(), 1);
        }

        // Case 2: External non-PlasmaZones placement host is also not PlasmaZones,
        // and DaemonWatcher::requestQuit() refuses to call daemon.quit() on it even
        // when the foreign host exposes a daemon target.
        {
            FakeIpcServer externalForeign(QStringLiteral("other-host"), /*inProcess=*/false,
                                          /*registerDaemonTarget=*/true);
            QVERIFY(externalForeign.start());

            DaemonWatcher watcher(externalForeign.socketPath);
            QTRY_VERIFY(watcher.isOtherPlacementHostRunning());
            QVERIFY(!watcher.isRunning());

            bool quitCallbackRan = false;
            watcher.requestQuit([&quitCallbackRan](const PhosphorIpc::IpcReply&) {
                quitCallbackRan = true;
            });
            // Fence with a second IPC client so any spurious quit() call would have arrived.
            QVERIFY(externalForeign.fence());
            QVERIFY(!quitCallbackRan);
            QCOMPARE(externalForeign.daemon.quitCalls, 0);
        }

        // Case 3: An in-process host claiming hostName="plasmazones" is rejected as
        // a foreign host (the standalone daemon is never inProcess).
        {
            FakeIpcServer inProcessSelf(QStringLiteral("plasmazones"), /*inProcess=*/true,
                                        /*registerDaemonTarget=*/false);
            QVERIFY(inProcessSelf.start());

            DaemonWatcher watcher(inProcessSelf.socketPath);
            QTRY_VERIFY(inProcessSelf.placement.statusCalls >= 1);
            QTRY_VERIFY(watcher.isOtherPlacementHostRunning());
            QVERIFY(!watcher.isRunning());
        }

        // Case 4: Host reporting running=false fails closed (neither running nor other host).
        {
            FakeIpcServer notRunning(QStringLiteral("plasmazones"), /*inProcess=*/false,
                                     /*registerDaemonTarget=*/false);
            notRunning.placement.running = false;
            QVERIFY(notRunning.start());

            DaemonWatcher watcher(notRunning.socketPath);
            QSignalSpy runningSpy(&watcher, &DaemonWatcher::runningChanged);
            QSignalSpy otherSpy(&watcher, &DaemonWatcher::otherPlacementHostRunningChanged);
            QTRY_VERIFY(notRunning.placement.statusCalls >= 1);
            QVERIFY(notRunning.fence());
            QVERIFY(!watcher.isRunning());
            QVERIFY(!watcher.isOtherPlacementHostRunning());
            QCOMPARE(runningSpy.count(), 0);
            QCOMPARE(otherSpy.count(), 0);
        }

        // Case 5: Malformed placement.status() JSON fails closed.
        {
            FakeIpcServer malformed(QStringLiteral("plasmazones"), /*inProcess=*/false,
                                    /*registerDaemonTarget=*/false);
            malformed.placement.returnMalformed = true;
            QVERIFY(malformed.start());

            DaemonWatcher watcher(malformed.socketPath);
            QSignalSpy runningSpy(&watcher, &DaemonWatcher::runningChanged);
            QSignalSpy otherSpy(&watcher, &DaemonWatcher::otherPlacementHostRunningChanged);
            QTRY_VERIFY(malformed.placement.statusCalls >= 1);
            QVERIFY(malformed.fence());
            QVERIFY(!watcher.isRunning());
            QVERIFY(!watcher.isOtherPlacementHostRunning());
            QCOMPARE(runningSpy.count(), 0);
            QCOMPARE(otherSpy.count(), 0);
        }

        // Case 6: Server that exposes placement.statusChanged without placement.status()
        // fails closed and never reports PlasmaZones as running.
        {
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            const QString socketPath = dir.filePath(QStringLiteral("statusless.sock"));
            FakeStatuslessPlacementTarget placement;
            PhosphorIpc::IpcRouter router;
            QVERIFY(router.registerTarget(QString(PhosphorPlacementIpc::Target::Placement), &placement));
            QVERIFY(router.start(socketPath));

            DaemonWatcher watcher(socketPath);
            QSignalSpy runningSpy(&watcher, &DaemonWatcher::runningChanged);
            QSignalSpy otherSpy(&watcher, &DaemonWatcher::otherPlacementHostRunningChanged);
            // Wait until the watcher connects and the router handles an independent fence round-trip.
            QTRY_VERIFY(router.connectionCount() >= 1);
            PhosphorIpc::IpcClient fence;
            QVERIFY(fence.connectToServer(socketPath));
            bool fenced = false;
            fence.call(QString(PhosphorPlacementIpc::Target::Placement), QStringLiteral("ping"), QJsonArray{},
                       [&fenced](const PhosphorIpc::IpcReply&) {
                           fenced = true;
                       });
            QTRY_VERIFY(fenced);
            QVERIFY(placement.pingCalls >= 1);
            QVERIFY(!watcher.isRunning());
            QVERIFY(!watcher.isOtherPlacementHostRunning());
            QCOMPARE(runningSpy.count(), 0);
            QCOMPARE(otherSpy.count(), 0);
            router.stop();
        }
    }

    void daemonController_ignoresForeignPlacementHostAndRefusesStop()
    {
        FakeIpcServer phosphorServer(QStringLiteral("phosphor"), /*inProcess=*/true,
                                     /*registerDaemonTarget=*/false);
        QVERIFY(phosphorServer.start());

        QList<QStringList> calls;
        auto runner = [&](const QStringList& args, DaemonController::SystemctlCallback cb) {
            calls.append(args);
            if (cb) {
                cb(true, QStringLiteral("disabled"));
            }
        };

        DaemonController controller(phosphorServer.socketPath, runner);
        QSignalSpy runningSpy(&controller, &DaemonController::runningChanged);
        QTRY_VERIFY(controller.isOtherPlacementHostRunning());
        QVERIFY(!controller.isRunning());
        QCOMPARE(runningSpy.count(), 0);

        calls.clear();
        controller.stopDaemon();
        QVERIFY(calls.isEmpty());
        QCOMPARE(phosphorServer.daemon.quitCalls, 0);
    }
};

QTEST_MAIN(TestDaemonWatcherController)
#include "test_daemon_watcher_controller.moc"
