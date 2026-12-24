// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "socketdiscovery.h"

#include <PhosphorIpc/IpcRouter.h>

#include <QByteArray>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLatin1String>
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopeGuard>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QVariantMap>

#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

using PlasmaZones::Ctl::isSocketStaleOnDisk;
using PlasmaZones::Ctl::resolveDefaultSocket;
using PlasmaZones::Ctl::SocketDiscoveryCallbacks;
using PlasmaZones::Ctl::socketExistsOnDisk;

// Minimal IPC target used by subprocess tests to verify list and call flows.
class TestPlacementTarget : public QObject
{
    Q_OBJECT
public:
    explicit TestPlacementTarget(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    Q_INVOKABLE QVariantMap status(const QString& label) const
    {
        return QVariantMap{
            {QStringLiteral("ok"), true},
            {QStringLiteral("label"), label},
            {QStringLiteral("count"), 3},
        };
    }
};

struct ProcessResult
{
    bool started = false;
    bool finished = false;
    QProcess::ExitStatus exitStatus = QProcess::CrashExit;
    int exitCode = -1;
    QByteArray stdoutData;
    QByteArray stderrData;
};

// Returns a copy of the environment with socket override variables removed.
QProcessEnvironment cleanSocketEnvironment()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("PLASMAZONES_SOCKET"));
    env.remove(QStringLiteral("PHOSPHOR_PLACEMENT_SOCKET"));
    return env;
}

// Creates a bound Unix domain socket file and closes it so it refuses connections.
bool createStaleUnixSocket(const QString& path)
{
    const QByteArray encoded = QFile::encodeName(path);
    if (encoded.isEmpty() || static_cast<size_t>(encoded.size()) >= sizeof(sockaddr_un::sun_path)) {
        return false;
    }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return false;
    }
    const auto closeGuard = qScopeGuard([fd]() {
        ::close(fd);
    });
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, encoded.constData(), static_cast<size_t>(encoded.size()) + 1);
    return ::bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0;
}

// Runs plasmazonesctl while spinning the local event loop so an in-process
// IpcRouter can accept and answer requests without deadlocking.
ProcessResult runCtl(const QStringList& args, const QProcessEnvironment& env = cleanSocketEnvironment(),
                     int timeoutMs = 10000)
{
    ProcessResult result;
    QProcess process;
    process.setProgram(QStringLiteral(PLASMAZONESCTL_EXECUTABLE));
    process.setArguments(args);
    process.setProcessEnvironment(env);

    bool failedToStart = false;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&process, &QProcess::started, &loop, [&]() {
        result.started = true;
    });
    QObject::connect(&process, &QProcess::readyReadStandardOutput, &loop, [&]() {
        result.stdoutData.append(process.readAllStandardOutput());
    });
    QObject::connect(&process, &QProcess::readyReadStandardError, &loop, [&]() {
        result.stderrData.append(process.readAllStandardError());
    });
    QObject::connect(&process, &QProcess::finished, &loop, [&](int exitCode, QProcess::ExitStatus exitStatus) {
        result.finished = true;
        result.exitCode = exitCode;
        result.exitStatus = exitStatus;
        loop.quit();
    });
    QObject::connect(&process, &QProcess::errorOccurred, &loop, [&](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            failedToStart = true;
            loop.quit();
        }
    });

    process.start();
    if (!failedToStart && !result.finished && process.state() != QProcess::NotRunning) {
        timer.start(timeoutMs);
        loop.exec();
    }
    if (!result.finished && process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(2000);
    }
    result.stdoutData.append(process.readAllStandardOutput());
    result.stderrData.append(process.readAllStandardError());
    return result;
}

SocketDiscoveryCallbacks makeCallbacks(const QHash<QString, QString>& envVars,
                                       const QHash<QString, QString>& displayPaths,
                                       const QSet<QString>& existingSockets, const QSet<QString>& staleSockets = {})
{
    SocketDiscoveryCallbacks callbacks;
    callbacks.readEnv = [envVars](const char* name) {
        return envVars.value(QString::fromLatin1(name));
    };
    callbacks.displaySocketPath = [displayPaths](const QString& appName) {
        return displayPaths.value(appName);
    };
    callbacks.socketExists = [existingSockets](const QString& path) {
        return existingSockets.contains(path);
    };
    callbacks.isSocketStale = [staleSockets](const QString& path) {
        return staleSockets.contains(path);
    };
    return callbacks;
}

} // namespace

class TestPlasmaZonesCtl : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void resolvePrefersPlasmaZonesEnvOverAll()
    {
        const QString pzEnv = QStringLiteral("/run/user/1000/custom-pz.sock");
        const QString placementEnv = QStringLiteral("/run/user/1000/custom-placement.sock");
        const QString pzDisplay = QStringLiteral("/run/user/1000/plasmazones-wayland-0.sock");
        const QString placementDisplay = QStringLiteral("/run/user/1000/phosphor-placement-wayland-0.sock");

        const auto callbacks = makeCallbacks(
            {
                {QStringLiteral("PLASMAZONES_SOCKET"), pzEnv},
                {QStringLiteral("PHOSPHOR_PLACEMENT_SOCKET"), placementEnv},
            },
            {
                {QStringLiteral("plasmazones"), pzDisplay},
                {QStringLiteral("phosphor-placement"), placementDisplay},
            },
            {pzDisplay, placementDisplay});

        QCOMPARE(resolveDefaultSocket(callbacks), pzEnv);
    }

    void resolveUsesPlacementEnvWhenPlasmaZonesEnvEmpty()
    {
        const QString placementEnv = QStringLiteral("/run/user/1000/custom-placement.sock");
        const QString pzDisplay = QStringLiteral("/run/user/1000/plasmazones-wayland-0.sock");
        const QString placementDisplay = QStringLiteral("/run/user/1000/phosphor-placement-wayland-0.sock");

        const auto absentCallbacks = makeCallbacks(
            {
                {QStringLiteral("PHOSPHOR_PLACEMENT_SOCKET"), placementEnv},
            },
            {
                {QStringLiteral("plasmazones"), pzDisplay},
                {QStringLiteral("phosphor-placement"), placementDisplay},
            },
            {pzDisplay, placementDisplay});

        QCOMPARE(resolveDefaultSocket(absentCallbacks), placementEnv);

        const auto emptyCallbacks = makeCallbacks(
            {
                {QStringLiteral("PLASMAZONES_SOCKET"), QString()},
                {QStringLiteral("PHOSPHOR_PLACEMENT_SOCKET"), placementEnv},
            },
            {
                {QStringLiteral("plasmazones"), pzDisplay},
                {QStringLiteral("phosphor-placement"), placementDisplay},
            },
            {pzDisplay, placementDisplay});

        QCOMPARE(resolveDefaultSocket(emptyCallbacks), placementEnv);
    }

    void resolvePrefersExistingPlasmaZonesDisplaySocket()
    {
        const QString pzDisplay = QStringLiteral("/run/user/1000/plasmazones-wayland-0.sock");
        const QString placementDisplay = QStringLiteral("/run/user/1000/phosphor-placement-wayland-0.sock");

        const auto bothLive = makeCallbacks({},
                                            {
                                                {QStringLiteral("plasmazones"), pzDisplay},
                                                {QStringLiteral("phosphor-placement"), placementDisplay},
                                            },
                                            {pzDisplay, placementDisplay});

        QCOMPARE(resolveDefaultSocket(bothLive), pzDisplay);

        // Skips staleness probe when only one display socket exists.
        int probeCount = 0;
        auto onlyPrimary = makeCallbacks({},
                                         {
                                             {QStringLiteral("plasmazones"), pzDisplay},
                                             {QStringLiteral("phosphor-placement"), placementDisplay},
                                         },
                                         {pzDisplay});
        onlyPrimary.isSocketStale = [&probeCount](const QString&) {
            ++probeCount;
            return true;
        };

        QCOMPARE(resolveDefaultSocket(onlyPrimary), pzDisplay);
        QCOMPARE(probeCount, 0);
    }

    void resolveSkipsStalePlasmaZonesWhenPlacementExists()
    {
        const QString pzDisplay = QStringLiteral("/run/user/1000/plasmazones-wayland-0.sock");
        const QString placementDisplay = QStringLiteral("/run/user/1000/phosphor-placement-wayland-0.sock");

        const auto callbacks = makeCallbacks({},
                                             {
                                                 {QStringLiteral("plasmazones"), pzDisplay},
                                                 {QStringLiteral("phosphor-placement"), placementDisplay},
                                             },
                                             {pzDisplay, placementDisplay}, {pzDisplay});

        QCOMPARE(resolveDefaultSocket(callbacks), placementDisplay);
    }

    void resolveFallsBackToExistingPlacementDisplaySocket()
    {
        const QString pzDisplay = QStringLiteral("/run/user/1000/plasmazones-wayland-0.sock");
        const QString placementDisplay = QStringLiteral("/run/user/1000/phosphor-placement-wayland-0.sock");

        const auto callbacks = makeCallbacks({},
                                             {
                                                 {QStringLiteral("plasmazones"), pzDisplay},
                                                 {QStringLiteral("phosphor-placement"), placementDisplay},
                                             },
                                             {placementDisplay});

        QCOMPARE(resolveDefaultSocket(callbacks), placementDisplay);
    }

    void resolveFallsBackToPlasmaZonesPathWhenNeitherExists()
    {
        const QString pzDisplay = QStringLiteral("/run/user/1000/plasmazones-wayland-0.sock");
        const QString placementDisplay = QStringLiteral("/run/user/1000/phosphor-placement-wayland-0.sock");

        const auto callbacks = makeCallbacks({},
                                             {
                                                 {QStringLiteral("plasmazones"), pzDisplay},
                                                 {QStringLiteral("phosphor-placement"), placementDisplay},
                                             },
                                             {});

        QCOMPARE(resolveDefaultSocket(callbacks), pzDisplay);
    }

    void resolveReturnsEmptyWhenDisplayUnavailable()
    {
        const auto callbacks = makeCallbacks({}, {}, {});
        QVERIFY(resolveDefaultSocket(callbacks).isEmpty());
    }

    void socketExistsOnDiskDetectsOnlyUnixSockets()
    {
        QTemporaryDir tempDir(QDir::tempPath() + QStringLiteral("/pzctl-XXXXXX"));
        QVERIFY(tempDir.isValid());

        QVERIFY(!socketExistsOnDisk(QString()));
        QVERIFY(!socketExistsOnDisk(tempDir.filePath(QStringLiteral("missing.sock"))));
        QVERIFY(!socketExistsOnDisk(tempDir.path()));

        const QString regularPath = tempDir.filePath(QStringLiteral("regular.sock"));
        QFile regularFile(regularPath);
        QVERIFY(regularFile.open(QIODevice::WriteOnly));
        regularFile.close();
        QVERIFY(!socketExistsOnDisk(regularPath));

        const QString regularLink = tempDir.filePath(QStringLiteral("regular-link.sock"));
        QCOMPARE(::symlink(QFile::encodeName(regularPath).constData(), QFile::encodeName(regularLink).constData()), 0);
        QVERIFY(!socketExistsOnDisk(regularLink));

        const QString danglingLink = tempDir.filePath(QStringLiteral("dangling.sock"));
        QCOMPARE(::symlink("/nonexistent/target.sock", QFile::encodeName(danglingLink).constData()), 0);
        QVERIFY(!socketExistsOnDisk(danglingLink));

        const QString socketPath = tempDir.filePath(QStringLiteral("live.sock"));
        PhosphorIpc::IpcRouter router;
        QVERIFY(router.start(socketPath));
        QVERIFY(socketExistsOnDisk(socketPath));
        QVERIFY(!isSocketStaleOnDisk(socketPath));

        const QString liveLink = tempDir.filePath(QStringLiteral("live-link.sock"));
        QCOMPARE(::symlink(QFile::encodeName(socketPath).constData(), QFile::encodeName(liveLink).constData()), 0);
        QVERIFY(socketExistsOnDisk(liveLink));

        router.stop();
        QVERIFY(!socketExistsOnDisk(socketPath));
        QVERIFY(!socketExistsOnDisk(liveLink));

        const QString stalePath = tempDir.filePath(QStringLiteral("stale.sock"));
        QVERIFY(createStaleUnixSocket(stalePath));
        QVERIFY(socketExistsOnDisk(stalePath));
        QVERIFY(isSocketStaleOnDisk(stalePath));
        QVERIFY(!isSocketStaleOnDisk(QString()));
    }

    void helpAndVersionOutput()
    {
        const ProcessResult helpResult = runCtl({QStringLiteral("--help")});
        QVERIFY(helpResult.started);
        QVERIFY(helpResult.finished);
        QCOMPARE(helpResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(helpResult.exitCode, 0);
        const QString helpText = QString::fromUtf8(helpResult.stdoutData);
        QVERIFY(helpText.contains(QStringLiteral("plasmazonesctl")));
        QVERIFY(helpText.contains(QStringLiteral("$PLASMAZONES_SOCKET")));
        QVERIFY(helpText.contains(QStringLiteral("$PHOSPHOR_PLACEMENT_SOCKET")));
        QVERIFY(helpText.contains(QStringLiteral("$XDG_RUNTIME_DIR/plasmazones-$WAYLAND_DISPLAY.sock")));
        QVERIFY(helpText.contains(QStringLiteral("$XDG_RUNTIME_DIR/phosphor-placement-$WAYLAND_DISPLAY.sock")));

        const ProcessResult versionResult = runCtl({QStringLiteral("--version")});
        QVERIFY(versionResult.started);
        QVERIFY(versionResult.finished);
        QCOMPARE(versionResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(versionResult.exitCode, 0);
        const QString versionText = QString::fromUtf8(versionResult.stdoutData).trimmed();
        QCOMPARE(versionText, QStringLiteral("plasmazonesctl ") + QStringLiteral(PLASMAZONES_VERSION));
    }

    void explicitSocketListAndShortCall()
    {
        QTemporaryDir tempDir(QDir::tempPath() + QStringLiteral("/pzctl-XXXXXX"));
        QVERIFY(tempDir.isValid());
        const QString socketPath = tempDir.filePath(QStringLiteral("ipc.sock"));

        PhosphorIpc::IpcRouter router;
        TestPlacementTarget target;
        QVERIFY(router.registerTarget(QStringLiteral("placement"), &target));
        QVERIFY(router.start(socketPath));

        const ProcessResult listResult = runCtl({QStringLiteral("--socket"), socketPath, QStringLiteral("list")});
        QVERIFY(listResult.started);
        QVERIFY(listResult.finished);
        QCOMPARE(listResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(listResult.exitCode, 0);
        const QStringList targets =
            QString::fromUtf8(listResult.stdoutData).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QCOMPARE(targets, QStringList{QStringLiteral("placement")});

        const ProcessResult callResult = runCtl({QStringLiteral("-s"), socketPath, QStringLiteral("placement"),
                                                 QStringLiteral("status"), QStringLiteral("alpha")});
        QVERIFY(callResult.started);
        QVERIFY(callResult.finished);
        QCOMPARE(callResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(callResult.exitCode, 0);

        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(callResult.stdoutData, &parseError);
        QCOMPARE(parseError.error, QJsonParseError::NoError);
        QVERIFY(doc.isObject());
        const QJsonObject obj = doc.object();
        QCOMPARE(obj.value(QLatin1String("ok")).toBool(), true);
        QCOMPARE(obj.value(QLatin1String("label")).toString(), QStringLiteral("alpha"));
        QCOMPARE(obj.value(QLatin1String("count")).toInt(), 3);

        router.stop();
    }

    void envSocketDiscoveryEndToEnd()
    {
        QTemporaryDir tempDir(QDir::tempPath() + QStringLiteral("/pzctl-XXXXXX"));
        QVERIFY(tempDir.isValid());
        const QString pzSocket = tempDir.filePath(QStringLiteral("pz.sock"));
        const QString placementSocket = tempDir.filePath(QStringLiteral("placement.sock"));

        PhosphorIpc::IpcRouter pzRouter;
        TestPlacementTarget pzTarget;
        QVERIFY(pzRouter.registerTarget(QStringLiteral("pztarget"), &pzTarget));
        QVERIFY(pzRouter.start(pzSocket));

        PhosphorIpc::IpcRouter placementRouter;
        TestPlacementTarget placementTarget;
        QVERIFY(placementRouter.registerTarget(QStringLiteral("placetarget"), &placementTarget));
        QVERIFY(placementRouter.start(placementSocket));

        // $PLASMAZONES_SOCKET overrides $PHOSPHOR_PLACEMENT_SOCKET.
        QProcessEnvironment pzEnv = cleanSocketEnvironment();
        pzEnv.insert(QStringLiteral("PLASMAZONES_SOCKET"), pzSocket);
        pzEnv.insert(QStringLiteral("PHOSPHOR_PLACEMENT_SOCKET"), placementSocket);
        const ProcessResult pzResult = runCtl({QStringLiteral("list")}, pzEnv);
        QVERIFY(pzResult.started);
        QVERIFY(pzResult.finished);
        QCOMPARE(pzResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(pzResult.exitCode, 0);
        QCOMPARE(QString::fromUtf8(pzResult.stdoutData).trimmed(), QStringLiteral("pztarget"));

        // $PHOSPHOR_PLACEMENT_SOCKET works when $PLASMAZONES_SOCKET is unset.
        QProcessEnvironment placementEnv = cleanSocketEnvironment();
        placementEnv.insert(QStringLiteral("PHOSPHOR_PLACEMENT_SOCKET"), placementSocket);
        const ProcessResult placementResult = runCtl({QStringLiteral("list")}, placementEnv);
        QVERIFY(placementResult.started);
        QVERIFY(placementResult.finished);
        QCOMPARE(placementResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(placementResult.exitCode, 0);
        QCOMPARE(QString::fromUtf8(placementResult.stdoutData).trimmed(), QStringLiteral("placetarget"));

        // Explicit empty $PLASMAZONES_SOCKET falls through to $PHOSPHOR_PLACEMENT_SOCKET.
        QProcessEnvironment emptyPzEnv = cleanSocketEnvironment();
        emptyPzEnv.insert(QStringLiteral("PLASMAZONES_SOCKET"), QString());
        emptyPzEnv.insert(QStringLiteral("PHOSPHOR_PLACEMENT_SOCKET"), placementSocket);
        const ProcessResult emptyPzResult = runCtl({QStringLiteral("list")}, emptyPzEnv);
        QVERIFY(emptyPzResult.started);
        QVERIFY(emptyPzResult.finished);
        QCOMPARE(emptyPzResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(emptyPzResult.exitCode, 0);
        QCOMPARE(QString::fromUtf8(emptyPzResult.stdoutData).trimmed(), QStringLiteral("placetarget"));

        pzRouter.stop();
        placementRouter.stop();
    }

    void displaySocketDiscoveryEndToEnd()
    {
        QTemporaryDir tempDir(QDir::tempPath() + QStringLiteral("/pzctl-XXXXXX"));
        QVERIFY(tempDir.isValid());

        const QString display = QStringLiteral("wayland-pztest");
        const QString pzSocket = tempDir.filePath(QStringLiteral("plasmazones-") + display + QStringLiteral(".sock"));
        const QString placementSocket =
            tempDir.filePath(QStringLiteral("phosphor-placement-") + display + QStringLiteral(".sock"));

        QProcessEnvironment env = cleanSocketEnvironment();
        env.insert(QStringLiteral("XDG_RUNTIME_DIR"), tempDir.path());
        env.insert(QStringLiteral("WAYLAND_DISPLAY"), display);

        PhosphorIpc::IpcRouter placementRouter;
        TestPlacementTarget placementTarget;
        QVERIFY(placementRouter.registerTarget(QStringLiteral("fallbacktarget"), &placementTarget));
        QVERIFY(placementRouter.start(placementSocket));

        // Falls back to phosphor-placement display socket when plasmazones socket is absent.
        const ProcessResult fallbackResult = runCtl({QStringLiteral("list")}, env);
        QVERIFY(fallbackResult.started);
        QVERIFY(fallbackResult.finished);
        QCOMPARE(fallbackResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(fallbackResult.exitCode, 0);
        QCOMPARE(QString::fromUtf8(fallbackResult.stdoutData).trimmed(), QStringLiteral("fallbacktarget"));

        // Ignores a stale plasmazones socket when a live phosphor-placement socket exists.
        QVERIFY(createStaleUnixSocket(pzSocket));
        const ProcessResult staleResult = runCtl({QStringLiteral("list")}, env);
        QVERIFY(staleResult.started);
        QVERIFY(staleResult.finished);
        QCOMPARE(staleResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(staleResult.exitCode, 0);
        QCOMPARE(QString::fromUtf8(staleResult.stdoutData).trimmed(), QStringLiteral("fallbacktarget"));

        // Prefers plasmazones display socket once a live router binds it.
        PhosphorIpc::IpcRouter pzRouter;
        TestPlacementTarget pzTarget;
        QVERIFY(pzRouter.registerTarget(QStringLiteral("primarytarget"), &pzTarget));
        QVERIFY(pzRouter.start(pzSocket));

        const ProcessResult primaryResult = runCtl({QStringLiteral("list")}, env);
        QVERIFY(primaryResult.started);
        QVERIFY(primaryResult.finished);
        QCOMPARE(primaryResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(primaryResult.exitCode, 0);
        QCOMPARE(QString::fromUtf8(primaryResult.stdoutData).trimmed(), QStringLiteral("primarytarget"));

        pzRouter.stop();
        placementRouter.stop();
    }

    void missingSocketExitsWithCodeThree()
    {
        QTemporaryDir tempDir(QDir::tempPath() + QStringLiteral("/pzctl-XXXXXX"));
        QVERIFY(tempDir.isValid());
        const QString missingSocket = tempDir.filePath(QStringLiteral("absent.sock"));

        const ProcessResult explicitResult =
            runCtl({QStringLiteral("--socket"), missingSocket, QStringLiteral("list")});
        QVERIFY(explicitResult.started);
        QVERIFY(explicitResult.finished);
        QCOMPARE(explicitResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(explicitResult.exitCode, 3);

        QProcessEnvironment emptyEnv = cleanSocketEnvironment();
        emptyEnv.remove(QStringLiteral("XDG_RUNTIME_DIR"));
        emptyEnv.remove(QStringLiteral("WAYLAND_DISPLAY"));
        const ProcessResult noRuntimeResult = runCtl({QStringLiteral("list")}, emptyEnv);
        QVERIFY(noRuntimeResult.started);
        QVERIFY(noRuntimeResult.finished);
        QCOMPARE(noRuntimeResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(noRuntimeResult.exitCode, 3);
    }
};

QTEST_GUILESS_MAIN(TestPlasmaZonesCtl)
#include "test_plasmazonesctl.moc"
