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

#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorPlacementIpc/Names.h>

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

    FakeIpcServer()
    {
        if (!dir.isValid()) {
            return;
        }
        socketPath = dir.filePath(QStringLiteral("placement.sock"));
        (void)router.registerTarget(QString(PhosphorPlacementIpc::Target::Placement), &placement);
        (void)router.registerTarget(QString(PhosphorPlacementIpc::Target::Daemon), &daemon);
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
};

QTEST_MAIN(TestDaemonWatcherController)
#include "test_daemon_watcher_controller.moc"
