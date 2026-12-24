// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_daemon_instance.cpp
 * @brief DaemonInstance single-instance locking and --replace coordination over
 *        SingleInstanceSocket in isolated temporary directories.
 */

#include "daemoninstance.h"

#include <PhosphorIpc/SingleInstanceSocket.h>

#include <QByteArray>
#include <QByteArrayView>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <memory>
#include <optional>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

using namespace PlasmaZones;

namespace {

/// Atomically writes @p data to @p path so another process never sees a partial file.
bool writeFileAtomic(const QString& path, const QByteArray& data)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

/// Reads trimmed bytes from @p path, or empty when the file does not exist.
QByteArray readTrimmedFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll().trimmed();
}

/// Runs a secondary DaemonInstance::acquire() on a worker thread while the main
/// thread pumps events for an in-process primary socket.
DaemonInstance::Outcome runSecondaryAcquire(const QString& socketPath, bool replace, int replaceWaitMs)
{
    struct State
    {
        std::atomic<bool> done{false};
        DaemonInstance::Outcome outcome = DaemonInstance::Outcome::Error;
    };
    auto state = std::make_shared<State>();
    const std::unique_ptr<QThread> worker(QThread::create([state, socketPath, replace, replaceWaitMs]() {
        DaemonInstance secondary(socketPath);
        state->outcome = secondary.acquire(replace, replaceWaitMs);
        state->done.store(true);
    }));
    worker->start();
    const auto joinWorker = qScopeGuard([&worker]() {
        worker->wait();
    });
    const bool finished = QTest::qWaitFor(
        [state]() {
            return state->done.load();
        },
        5000);
    return finished ? state->outcome : DaemonInstance::Outcome::Error;
}

/// Calls SingleInstanceSocket::activate() on a worker thread while the main
/// thread pumps events so an in-process primary accepts and answers the call.
bool runActivate(const QString& socketPath, const QStringList& arguments)
{
    struct State
    {
        std::atomic<bool> done{false};
        bool ok = false;
    };
    auto state = std::make_shared<State>();
    const std::unique_ptr<QThread> worker(QThread::create([state, socketPath, arguments]() {
        PhosphorIpc::SingleInstanceSocket client(socketPath);
        state->ok = client.activate(arguments, QString());
        state->done.store(true);
    }));
    worker->start();
    const auto joinWorker = qScopeGuard([&worker]() {
        worker->wait();
    });
    const bool finished = QTest::qWaitFor(
        [state]() {
            return state->done.load();
        },
        5000);
    return finished && state->ok;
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

/// Saves and restores one environment variable on scope exit.
struct EnvVarGuard
{
    explicit EnvVarGuard(const char* name)
        : varName(name)
        , original(qEnvironmentVariableIsSet(name) ? std::optional<QByteArray>(qgetenv(name)) : std::nullopt)
    {
    }

    ~EnvVarGuard()
    {
        if (original) {
            qputenv(varName, *original);
        } else {
            qunsetenv(varName);
        }
    }

    const char* varName;
    std::optional<QByteArray> original;
};

/// Child-process primary mode used to test real kernel flock release on exit.
int runHelperPrimary(int argc, char* argv[])
{
    if (argc < 5) {
        return 2;
    }
    QCoreApplication app(argc, argv);
    const QString socketPath = QString::fromLocal8Bit(argv[2]);
    const QString readyFile = QString::fromLocal8Bit(argv[3]);
    const QString eventsFile = QString::fromLocal8Bit(argv[4]);
    const bool ignoreReplace = (argc >= 6 && QByteArrayView(argv[5]) == "--ignore-replace");

    int replaceCount = 0;
    DaemonInstance primary(socketPath);
    QObject::connect(&primary, &DaemonInstance::replaceRequested, &app, [&replaceCount, eventsFile, ignoreReplace]() {
        ++replaceCount;
        writeFileAtomic(eventsFile, QByteArray::number(replaceCount));
        if (!ignoreReplace) {
            QCoreApplication::quit();
        }
    });

    if (primary.acquire(false) != DaemonInstance::Outcome::Primary) {
        return 3;
    }
    if (!writeFileAtomic(readyFile, QByteArrayLiteral("ready\n"))) {
        return 4;
    }

    // Safety timer prevents an orphaned helper from outliving a crashed test.
    QTimer::singleShot(30000, &app, &QCoreApplication::quit);
    return app.exec();
}

} // namespace

class TestDaemonInstance : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void primaryCreatesMissingParentDirAndAcquires()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("missing/nested/daemon.sock"));

        DaemonInstance primary(socketPath);
        QCOMPARE(primary.socketPath(), socketPath);
        QCOMPARE(primary.acquire(false), DaemonInstance::Outcome::Primary);
        QVERIFY(QFileInfo(socketPath).dir().exists());
        QVERIFY(!primary.isReplaceRequested());

        // Calling acquire() again on the same primary keeps Primary ownership.
        QCOMPARE(primary.acquire(false), DaemonInstance::Outcome::Primary);
    }

    void secondaryWithoutReplaceReturnsAlreadyRunningWithoutEmitting()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("daemon.sock"));

        DaemonInstance primary(socketPath);
        QSignalSpy replaceSpy(&primary, &DaemonInstance::replaceRequested);
        QCOMPARE(primary.acquire(false), DaemonInstance::Outcome::Primary);

        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Already running \\(instance lock held\\)")));
        QCOMPARE(runSecondaryAcquire(socketPath, false, 100), DaemonInstance::Outcome::AlreadyRunning);

        // Send an unrelated activation as a FIFO sentinel to flush the socket queue.
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Ignoring unexpected single-instance activation")));
        QVERIFY(runActivate(socketPath, {QStringLiteral("--sentinel")}));
        QCoreApplication::processEvents();
        QCOMPARE(replaceSpy.count(), 0);
        QVERIFY(!primary.isReplaceRequested());
    }

    void secondaryWithReplaceSignalsPrimaryAndTakesOverOnExit()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("replace.sock"));
        const QString readyFile = dir.filePath(QStringLiteral("ready"));
        const QString eventsFile = dir.filePath(QStringLiteral("events"));

        QProcess child;
        child.start(QCoreApplication::applicationFilePath(),
                    {QStringLiteral("--helper-primary"), socketPath, readyFile, eventsFile});
        const auto stopChild = qScopeGuard([&child]() {
            if (child.state() != QProcess::NotRunning) {
                child.kill();
                child.waitForFinished(3000);
            }
        });
        QVERIFY(child.waitForStarted(5000));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(readyFile), 5000);

        DaemonInstance replacement(socketPath);
        QCOMPARE(replacement.acquire(true, 5000), DaemonInstance::Outcome::Primary);

        QTRY_COMPARE_WITH_TIMEOUT(child.state(), QProcess::NotRunning, 5000);
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), 0);
        QCOMPARE(readTrimmedFile(eventsFile), QByteArrayLiteral("1"));

        // Confirm the replacement now holds the single-instance lock.
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Already running \\(instance lock held\\)")));
        QCOMPARE(runSecondaryAcquire(socketPath, false, 100), DaemonInstance::Outcome::AlreadyRunning);
    }

    void secondaryWithReplaceTimesOutWhenPrimaryRefusesToExit()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("stuck.sock"));
        const QString readyFile = dir.filePath(QStringLiteral("ready"));
        const QString eventsFile = dir.filePath(QStringLiteral("events"));

        QProcess child;
        child.start(QCoreApplication::applicationFilePath(),
                    {QStringLiteral("--helper-primary"), socketPath, readyFile, eventsFile,
                     QStringLiteral("--ignore-replace")});
        const auto stopChild = qScopeGuard([&child]() {
            if (child.state() != QProcess::NotRunning) {
                child.kill();
                child.waitForFinished(3000);
            }
        });
        QVERIFY(child.waitForStarted(5000));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(readyFile), 5000);

        DaemonInstance replacement(socketPath);
        QTest::ignoreMessage(
            QtCriticalMsg,
            QRegularExpression(QStringLiteral("--replace: timed out waiting for the running instance to exit")));
        QCOMPARE(replacement.acquire(true, 200), DaemonInstance::Outcome::Error);
        QTRY_COMPARE_WITH_TIMEOUT(readTrimmedFile(eventsFile), QByteArrayLiteral("1"), 2000);
    }

    void nonReplaceArgsIgnoredAndReplaceLatchesOnce()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("args.sock"));

        DaemonInstance primary(socketPath);
        QSignalSpy replaceSpy(&primary, &DaemonInstance::replaceRequested);
        QCOMPARE(primary.acquire(false), DaemonInstance::Outcome::Primary);

        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Ignoring unexpected single-instance activation")));
        QVERIFY(runActivate(socketPath, {QStringLiteral("--help")}));

        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Ignoring unexpected single-instance activation")));
        QVERIFY(runActivate(socketPath, {}));

        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Ignoring unexpected single-instance activation")));
        QVERIFY(runActivate(socketPath, {QStringLiteral("plasmazonesd"), QStringLiteral("--debug")}));

        // First --replace acts as a FIFO sentinel proving earlier calls were ignored.
        QVERIFY(runActivate(socketPath, {QStringLiteral("--replace")}));
        QTRY_COMPARE(replaceSpy.count(), 1);
        QVERIFY(primary.isReplaceRequested());

        // Second --replace must not re-emit once shutdown is latched.
        QVERIFY(runActivate(socketPath, {QStringLiteral("--replace")}));

        // Final sentinel ensures the duplicate --replace has already been dispatched.
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Ignoring unexpected single-instance activation")));
        QVERIFY(runActivate(socketPath, {QStringLiteral("--after-duplicate")}));
        QCoreApplication::processEvents();
        QCOMPARE(replaceSpy.count(), 1);
    }

    void emptyAndRelativeSocketPathsReturnError()
    {
        const QStringList invalidPaths = {
            QString(),
            QStringLiteral("relative/daemon.sock"),
            QStringLiteral("daemon.sock"),
        };
        for (const QString& path : invalidPaths) {
            DaemonInstance instance(path);
            QTest::ignoreMessage(
                QtCriticalMsg, QRegularExpression(QStringLiteral("Single-instance socket path is empty or relative")));
            QCOMPARE(instance.acquire(false, 50), DaemonInstance::Outcome::Error);
            QTest::ignoreMessage(
                QtCriticalMsg, QRegularExpression(QStringLiteral("Single-instance socket path is empty or relative")));
            QCOMPARE(instance.acquire(true, 50), DaemonInstance::Outcome::Error);
        }
    }

    void secondaryWithReplaceRecoversWhenLockReleasesWithoutSocket()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("exiting.sock"));

        const int lockFd = holdLockFile(socketPath + QStringLiteral(".lock"));
        QVERIFY(lockFd >= 0);

        DaemonInstance recovered(socketPath);
        const std::unique_ptr<QThread> releaser(QThread::create([lockFd]() {
            QThread::msleep(2200);
            ::close(lockFd);
        }));
        releaser->start();
        const auto joinReleaser = qScopeGuard([&releaser]() {
            releaser->wait();
        });

        QCOMPARE(recovered.acquire(true, 4000), DaemonInstance::Outcome::Primary);
    }

    void defaultSocketPathUsesEnvAndRuntimeDir()
    {
        const EnvVarGuard socketGuard("PLASMAZONESD_SOCKET");
        const EnvVarGuard runtimeGuard("XDG_RUNTIME_DIR");
        const EnvVarGuard waylandGuard("WAYLAND_DISPLAY");

        qputenv("PLASMAZONESD_SOCKET", "/tmp/custom-plasmazonesd.sock");
        QCOMPARE(defaultDaemonInstanceSocketPath(), QStringLiteral("/tmp/custom-plasmazonesd.sock"));

        qunsetenv("PLASMAZONESD_SOCKET");
        qputenv("XDG_RUNTIME_DIR", "/run/user/1000");
        qputenv("WAYLAND_DISPLAY", "wayland-7");
        QCOMPARE(defaultDaemonInstanceSocketPath(), QStringLiteral("/run/user/1000/plasmazonesd-wayland-7.sock"));

        qunsetenv("XDG_RUNTIME_DIR");
        QVERIFY(defaultDaemonInstanceSocketPath().isEmpty());
    }
};

int main(int argc, char* argv[])
{
    if (argc >= 2 && QByteArrayView(argv[1]) == "--helper-primary") {
        return runHelperPrimary(argc, argv);
    }
    QCoreApplication app(argc, argv);
    TestDaemonInstance testCase;
    return QTest::qExec(&testCase, argc, argv);
}

#include "test_daemon_instance.moc"
