// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_editor_launch_controller.cpp
 * @brief EditorCommandLine parsing and EditorLaunchController single-instance
 *        coordination over SingleInstanceSocket in isolated temporary dirs.
 */

#include "EditorCommandLine.h"
#include "EditorController.h"
#include "EditorLaunchController.h"
#include "common/appidentity.h"
#include "helpers/IsolatedConfigGuard.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QFile>
#include <QList>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <atomic>
#include <memory>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace {

/// Runs a secondary EditorLaunchController::acquireOrForward() on a worker
/// thread while the main thread pumps events for the primary socket.
EditorLaunchController::AcquireResult runSecondaryForward(const QString& socketPath, const QStringList& arguments,
                                                          const QString& activationToken)
{
    std::atomic<bool> done{false};
    EditorLaunchController::AcquireResult result = EditorLaunchController::AcquireResult::Failed;
    const std::unique_ptr<QThread> worker(QThread::create([&]() {
        EditorLaunchController secondary(socketPath);
        result = secondary.acquireOrForward(arguments, activationToken, 100);
        done.store(true);
    }));
    worker->start();
    const bool finished = QTest::qWaitFor(
        [&done]() {
            return done.load();
        },
        5000);
    worker->wait();
    return finished ? result : EditorLaunchController::AcquireResult::Failed;
}

/// Acquires an exclusive flock on @p path without listening on a socket.
int holdLockFile(const QString& path)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) {
        return -1;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

} // namespace

class TestEditorLaunchController : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void commandLineParsesFlagsAndNormalizesConflicts()
    {
        // Standard layout preview launch with short flags.
        {
            EditorCommandLine cli;
            QVERIFY(cli.parse({QStringLiteral("plasmazones-editor"), QStringLiteral("-s"), QStringLiteral("DP-2"),
                               QStringLiteral("-l"), QStringLiteral("layout-1"), QStringLiteral("--preview")}));
            const EditorLaunchOptions opts = cli.options();
            QCOMPARE(opts.screenId, QStringLiteral("DP-2"));
            QCOMPARE(opts.layoutId, QStringLiteral("layout-1"));
            QVERIFY(!opts.createNew);
            QVERIFY(opts.preview);
            QVERIFY(opts.templateId.isEmpty());
            QVERIFY(!opts.newTemplate);
        }

        // Empty arguments produce default empty options.
        {
            EditorCommandLine cli;
            QVERIFY(cli.parse({}));
            const EditorLaunchOptions opts = cli.options();
            QCOMPARE(opts, EditorLaunchOptions{});
        }

        // Unknown option fails parse() without exiting.
        {
            EditorCommandLine cli;
            QVERIFY(!cli.parse({QStringLiteral("plasmazones-editor"), QStringLiteral("--not-a-flag")}));
            QVERIFY(!cli.errorText().isEmpty());
        }

        // --new + --layout + --preview: --new wins and drops both --layout and --preview.
        {
            EditorCommandLine cli;
            QVERIFY(cli.parse({QStringLiteral("plasmazones-editor"), QStringLiteral("--new"),
                               QStringLiteral("--layout"), QStringLiteral("layout-1"), QStringLiteral("--preview")}));
            QTest::ignoreMessage(QtWarningMsg,
                                 QRegularExpression(QStringLiteral("--preview and --new are mutually exclusive")));
            QTest::ignoreMessage(QtWarningMsg,
                                 QRegularExpression(QStringLiteral("--new and --layout are mutually exclusive")));
            const EditorLaunchOptions opts = cli.options();
            QVERIFY(opts.createNew);
            QVERIFY(opts.layoutId.isEmpty());
            QVERIFY(!opts.preview);
        }

        // --new-scrolling-template overrides --scrolling-template, --layout, --new, and --preview.
        {
            EditorCommandLine cli;
            QVERIFY(cli.parse({QStringLiteral("plasmazones-editor"), QStringLiteral("--new-scrolling-template"),
                               QStringLiteral("-t"), QStringLiteral("tpl-1"), QStringLiteral("--layout"),
                               QStringLiteral("layout-1"), QStringLiteral("--preview")}));
            QTest::ignoreMessage(
                QtWarningMsg,
                QRegularExpression(QStringLiteral("--preview does not apply to scrolling-template launches")));
            QTest::ignoreMessage(QtWarningMsg,
                                 QRegularExpression(QStringLiteral("scrolling-template flags are mutually exclusive")));
            QTest::ignoreMessage(QtWarningMsg,
                                 QRegularExpression(QStringLiteral(
                                     "--new-scrolling-template and --scrolling-template are mutually exclusive")));
            const EditorLaunchOptions opts = cli.options();
            QVERIFY(opts.newTemplate);
            QVERIFY(opts.templateId.isEmpty());
            QVERIFY(!opts.createNew);
            QVERIFY(opts.layoutId.isEmpty());
            QVERIFY(!opts.preview);
        }
    }

    void primaryCreatesDirForwardsArgsAndTokenWithoutDBus()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("nested/dir/editor.sock"));

        QList<EditorLaunchOptions> received;
        QStringList tokens;
        EditorLaunchController primary(socketPath);
        primary.setLaunchHandler([&received](const EditorLaunchOptions& opts) {
            received.append(opts);
        });
        primary.setActivationHandler([&tokens](const QString& token) {
            tokens.append(token);
        });
        primary.setScreenResolver([]() {
            return QStringLiteral("FALLBACK-SCREEN");
        });

        QCOMPARE(primary.acquireOrForward({QStringLiteral("plasmazones-editor")}),
                 EditorLaunchController::AcquireResult::Primary);

        if (QDBusConnection::sessionBus().isConnected() && QDBusConnection::sessionBus().interface()) {
            QVERIFY(!QDBusConnection::sessionBus().interface()->isServiceRegistered(
                QString(PlasmaZones::AppIdentity::EditorAppId)));
        }

        const auto secondaryResult = runSecondaryForward(
            socketPath,
            {QStringLiteral("plasmazones-editor"), QStringLiteral("--screen"), QStringLiteral("DP-2"),
             QStringLiteral("--layout"), QStringLiteral("layout-1"), QStringLiteral("--preview")},
            QStringLiteral("xdg-editor-token-1"));
        QCOMPARE(secondaryResult, EditorLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(received.size(), 1);
        QCOMPARE(received.first().screenId, QStringLiteral("DP-2"));
        QCOMPARE(received.first().layoutId, QStringLiteral("layout-1"));
        QVERIFY(received.first().preview);
        QVERIFY(!received.first().createNew);
        QVERIFY(!received.first().newTemplate);
        QCOMPARE(tokens, QStringList{QStringLiteral("xdg-editor-token-1")});
    }

    void forwardedLaunchesResolveScreenAndHandleConflictsAndMalformedArgs()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("editor-args.sock"));

        QList<EditorLaunchOptions> received;
        QStringList tokens;
        EditorLaunchController primary(socketPath);
        primary.setLaunchHandler([&received](const EditorLaunchOptions& opts) {
            received.append(opts);
        });
        primary.setActivationHandler([&tokens](const QString& token) {
            tokens.append(token);
        });
        primary.setScreenResolver([]() {
            return QStringLiteral("HDMI-A-1");
        });

        QCOMPARE(primary.acquireOrForward({QStringLiteral("plasmazones-editor")}),
                 EditorLaunchController::AcquireResult::Primary);

        // Omitting --screen populates screenId via ScreenResolver.
        QCOMPARE(runSecondaryForward(socketPath, {QStringLiteral("plasmazones-editor"), QStringLiteral("--new")},
                                     QStringLiteral("tok-new")),
                 EditorLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(received.size(), 1);
        QCOMPARE(received.last().screenId, QStringLiteral("HDMI-A-1"));
        QVERIFY(received.last().createNew);
        QVERIFY(!received.last().preview);

        // Scrolling template launch preserves explicit --screen and template ID.
        QCOMPARE(runSecondaryForward(socketPath,
                                     {QStringLiteral("plasmazones-editor"), QStringLiteral("-s"),
                                      QStringLiteral("DP-3"), QStringLiteral("-t"), QStringLiteral("tpl-42")},
                                     QStringLiteral("tok-tpl")),
                 EditorLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(received.size(), 2);
        QCOMPARE(received.last().screenId, QStringLiteral("DP-3"));
        QCOMPARE(received.last().templateId, QStringLiteral("tpl-42"));
        QVERIFY(!received.last().newTemplate);

        // Conflicting flags resolve with CLI precedence and log warnings.
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("--preview and --new are mutually exclusive")));
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("--new and --layout are mutually exclusive")));
        QCOMPARE(
            runSecondaryForward(socketPath,
                                {QStringLiteral("plasmazones-editor"), QStringLiteral("--new"),
                                 QStringLiteral("--layout"), QStringLiteral("ignored-id"), QStringLiteral("--preview")},
                                QStringLiteral("tok-conflict")),
            EditorLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(received.size(), 3);
        QCOMPARE(received.last().screenId, QStringLiteral("HDMI-A-1"));
        QVERIFY(received.last().createNew);
        QVERIFY(received.last().layoutId.isEmpty());
        QVERIFY(!received.last().preview);

        // Forwarded --help, -h, --version, and -v log warnings without acting.
        for (const QString& flag :
             {QStringLiteral("--help"), QStringLiteral("-h"), QStringLiteral("--version"), QStringLiteral("-v")}) {
            QTest::ignoreMessage(QtWarningMsg,
                                 QRegularExpression(QStringLiteral("Ignoring forwarded --help or --version request")));
            QCOMPARE(runSecondaryForward(socketPath, {QStringLiteral("plasmazones-editor"), flag},
                                         QStringLiteral("tok-meta")),
                     EditorLaunchController::AcquireResult::Forwarded);
        }

        // Malformed flags log a warning and do not dispatch or activate.
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Ignoring invalid forwarded editor arguments")));
        QCOMPARE(runSecondaryForward(socketPath, {QStringLiteral("plasmazones-editor"), QStringLiteral("--bogus-flag")},
                                     QStringLiteral("tok-bad")),
                 EditorLaunchController::AcquireResult::Forwarded);

        // Deterministic FIFO sentinel confirms earlier bad requests ran and
        // produced neither launch dispatch nor window activation.
        QCOMPARE(
            runSecondaryForward(socketPath, {QStringLiteral("plasmazones-editor")}, QStringLiteral("tok-after-bad")),
            EditorLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(tokens,
                     (QStringList{QStringLiteral("tok-new"), QStringLiteral("tok-tpl"), QStringLiteral("tok-conflict"),
                                  QStringLiteral("tok-after-bad")}));
        QCOMPARE(received.size(), 4);
        QCOMPARE(received.last().screenId, QStringLiteral("HDMI-A-1"));
        QVERIFY(received.last().layoutId.isEmpty());
        QVERIFY(!received.last().createNew);
        QVERIFY(!received.last().newTemplate);
    }

    void deliversParkedActivationWhenHandlerAttaches()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("parked.sock"));

        QList<EditorLaunchOptions> received;
        QStringList tokens;
        EditorLaunchController primary(socketPath);
        primary.setActivationHandler([&tokens](const QString& token) {
            tokens.append(token);
        });
        primary.setScreenResolver([]() {
            return QStringLiteral("DP-9");
        });
        QCOMPARE(primary.acquireOrForward({QStringLiteral("plasmazones-editor")}),
                 EditorLaunchController::AcquireResult::Primary);

        QCOMPARE(runSecondaryForward(socketPath,
                                     {QStringLiteral("plasmazones-editor"), QStringLiteral("--screen"),
                                      QStringLiteral("DP-2"), QStringLiteral("--layout"), QStringLiteral("layout-9"),
                                      QStringLiteral("--preview")},
                                     QStringLiteral("tok-parked")),
                 EditorLaunchController::AcquireResult::Forwarded);
        QCoreApplication::processEvents();
        QVERIFY(received.isEmpty());
        QVERIFY(tokens.isEmpty());

        primary.setLaunchHandler([&received](const EditorLaunchOptions& opts) {
            received.append(opts);
        });
        QCOMPARE(received.size(), 1);
        QCOMPARE(received.first().screenId, QStringLiteral("DP-2"));
        QCOMPARE(received.first().layoutId, QStringLiteral("layout-9"));
        QVERIFY(received.first().preview);
        QCOMPARE(tokens, QStringList{QStringLiteral("tok-parked")});
    }

    void retriesWhenLockReleasesAndFailsWhenHeld()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString retrySocket = dir.filePath(QStringLiteral("retry.sock"));
        const int retryFd = holdLockFile(retrySocket + QStringLiteral(".lock"));
        QVERIFY(retryFd >= 0);
        const std::unique_ptr<QThread> releaser(QThread::create([retryFd]() {
            QThread::msleep(200);
            ::close(retryFd);
        }));
        releaser->start();
        const auto joinReleaser = qScopeGuard([&releaser]() {
            releaser->wait();
        });
        EditorLaunchController recovered(retrySocket);
        QCOMPARE(recovered.acquireOrForward({QStringLiteral("plasmazones-editor")}, QString(), 2000),
                 EditorLaunchController::AcquireResult::Primary);

        const QString heldSocket = dir.filePath(QStringLiteral("held.sock"));
        const int heldFd = holdLockFile(heldSocket + QStringLiteral(".lock"));
        QVERIFY(heldFd >= 0);
        const auto closeHeld = qScopeGuard([heldFd]() {
            ::close(heldFd);
        });
        EditorLaunchController blocked(heldSocket);
        QCOMPARE(blocked.acquireOrForward({QStringLiteral("plasmazones-editor")}, QString(), 50),
                 EditorLaunchController::AcquireResult::Failed);
    }

    void wiredToRealEditorControllerAppliesForwardedLaunches()
    {
        IsolatedConfigGuard configGuard;

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("real-controller.sock"));

        QStringList tokens;
        EditorController controller;
        EditorLaunchController primary(socketPath, &controller);
        primary.setActivationHandler([&tokens](const QString& token) {
            tokens.append(token);
        });
        primary.setScreenResolver([]() {
            return QStringLiteral("DP-1");
        });

        QCOMPARE(primary.acquireOrForward({QStringLiteral("plasmazones-editor")}),
                 EditorLaunchController::AcquireResult::Primary);

        QCOMPARE(runSecondaryForward(socketPath,
                                     {QStringLiteral("plasmazones-editor"), QStringLiteral("--screen"),
                                      QStringLiteral("DP-1"), QStringLiteral("--new")},
                                     QStringLiteral("tok-real-1")),
                 EditorLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(tokens.size(), 1);
        QCOMPARE(controller.targetScreen(), QStringLiteral("DP-1"));
        QCOMPARE(controller.editorMode(), EditorController::ModeLayout);
        QVERIFY(!controller.previewMode());
        QVERIFY(!controller.layoutId().isEmpty());
        QVERIFY(controller.hasUnsavedChanges());

        // A new layout has unsaved changes, so a forwarded template launch
        // parks for confirmation and applies once confirmed.
        QSignalSpy confirmSpy(&controller, &EditorController::launchRequestRequiresConfirmation);
        QCOMPARE(runSecondaryForward(socketPath,
                                     {QStringLiteral("plasmazones-editor"), QStringLiteral("--new-scrolling-template")},
                                     QStringLiteral("tok-real-2")),
                 EditorLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(tokens.size(), 2);
        QCOMPARE(confirmSpy.count(), 1);
        QCOMPARE(controller.editorMode(), EditorController::ModeLayout);

        controller.confirmPendingLaunch();
        QCOMPARE(controller.editorMode(), EditorController::ModeScrollingTemplate);
        QVERIFY(!controller.previewMode());
        QCOMPARE(tokens, (QStringList{QStringLiteral("tok-real-1"), QStringLiteral("tok-real-2")}));
    }
};

QTEST_MAIN(TestEditorLaunchController)
#include "test_editor_launch_controller.moc"
