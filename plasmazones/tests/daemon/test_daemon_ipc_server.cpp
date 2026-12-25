// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/daemonipcserver.h"
#include "version.h"

#include "FakePhysicalScreenSource.h"

#include <PhosphorEngineRules/MatchFields.h>
#include <PhosphorEngineRules/Registration.h>
#include <PhosphorEngineRuntime/EngineRuntime.h>
#include <PhosphorLayer/ILayerShellTransport.h>
#include <PhosphorRules/FieldRegistry.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorWorkspaces/IActivityBackend.h>
#include <PhosphorWorkspaces/IVirtualDesktopBackend.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLatin1String>
#include <QList>
#include <QMetaObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRect>
#include <QScopeGuard>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <memory>
#include <optional>
#include <unistd.h>
#include <utility>

namespace {

using PhosphorEngineRuntime::EngineRuntime;
using PhosphorScreens::FakePhysicalScreenSource;
using PlasmaZones::DaemonIpcServer;

const QString kScreenName = QStringLiteral("DP-1");
const QString kScreenId = QStringLiteral("Acme:DisplayA:1001");

QStringList expectedTargets()
{
    return {
        QStringLiteral("assignments"), QStringLiteral("bridge"),  QStringLiteral("desktops"),
        QStringLiteral("layouts"),     QStringLiteral("overlay"), QStringLiteral("placement"),
        QStringLiteral("rules"),       QStringLiteral("screens"), QStringLiteral("settings"),
        QStringLiteral("strip"),
    };
}

// Minimal layer-shell transport that reports unsupported for headless tests.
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

// Minimal virtual desktop backend providing two static desktops.
class StubVirtualDesktopBackend final : public PhosphorWorkspaces::IVirtualDesktopBackend
{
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

// Minimal activity backend with one active activity.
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

struct ProcessResult
{
    bool started = false;
    bool finished = false;
    QProcess::ExitStatus exitStatus = QProcess::CrashExit;
    int exitCode = -1;
    QByteArray stdoutData;
    QByteArray stderrData;
};

QProcessEnvironment cleanSocketEnvironment()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("PLASMAZONES_SOCKET"));
    env.remove(QStringLiteral("PHOSPHOR_PLACEMENT_SOCKET"));
    return env;
}

// Run plasmazonesctl while spinning the local loop so the in-process router answers.
ProcessResult runCtl(const QStringList& args, int timeoutMs = 10000)
{
    ProcessResult result;
    QProcess process;
    process.setProgram(QStringLiteral(PLASMAZONESCTL_EXECUTABLE));
    process.setArguments(args);
    process.setProcessEnvironment(cleanSocketEnvironment());

    bool failedToStart = false;
    bool timedOut = false;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        loop.quit();
    });
    QObject::connect(&process, &QProcess::started, &loop, [&]() {
        result.started = true;
    });
    QObject::connect(&process, &QProcess::readyReadStandardOutput, &loop, [&]() {
        result.stdoutData.append(process.readAllStandardOutput());
    });
    QObject::connect(&process, &QProcess::readyReadStandardError, &loop, [&]() {
        result.stderrData.append(process.readAllStandardError());
    });
    const QMetaObject::Connection finishedConn =
        QObject::connect(&process, &QProcess::finished, &loop, [&](int exitCode, QProcess::ExitStatus exitStatus) {
            if (timedOut) {
                return;
            }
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

    const auto reapChild = qScopeGuard([&]() {
        QObject::disconnect(finishedConn);
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(2000);
        }
    });

    process.start();
    if (!failedToStart && !result.finished && process.state() != QProcess::NotRunning) {
        timer.start(timeoutMs);
        loop.exec();
    }
    if (timedOut && process.state() != QProcess::NotRunning) {
        QObject::disconnect(finishedConn);
        process.kill();
        process.waitForFinished(2000);
    }
    result.stdoutData.append(process.readAllStandardOutput());
    result.stderrData.append(process.readAllStandardError());
    return result;
}

QStringList parseTargetList(const QByteArray& output)
{
    QStringList targets = QString::fromUtf8(output).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    targets.sort();
    return targets;
}

bool createBlockingFile(const QString& path)
{
    QFile blocker(path);
    if (!blocker.open(QIODevice::WriteOnly)) {
        return false;
    }
    const qint64 written = blocker.write("not a socket");
    blocker.close();
    return written > 0;
}

} // namespace

class TestDaemonIpcServer : public QObject
{
    Q_OBJECT

private:
    struct SavedEnvVar
    {
        QByteArray name;
        std::optional<QByteArray> value;
    };

    QList<SavedEnvVar> m_savedXdgEnv;
    std::unique_ptr<QTemporaryDir> m_xdgDir;
    std::unique_ptr<QTemporaryDir> m_socketDir;
    std::unique_ptr<EngineRuntime> m_runtime;

    bool startTestRuntime()
    {
        EngineRuntime::Platform platform;
        platform.layerShell = std::make_unique<StubLayerShellTransport>();
        auto screens = std::make_unique<FakePhysicalScreenSource>();
        screens->addScreen(kScreenName, QRect(0, 0, 2560, 1440), kScreenId);
        platform.physicalScreens = std::move(screens);
        platform.desktops = std::make_unique<StubVirtualDesktopBackend>();
        platform.activities = std::make_unique<StubActivityBackend>();
        platform.useGeometrySensors = false;

        auto runtime = std::make_unique<EngineRuntime>(std::move(platform));
        if (!runtime->init()) {
            return false;
        }
        runtime->start();
        QCoreApplication::processEvents();
        m_runtime = std::move(runtime);
        return true;
    }

    void restoreXdgEnvironment()
    {
        for (const SavedEnvVar& saved : std::as_const(m_savedXdgEnv)) {
            if (saved.value.has_value()) {
                qputenv(saved.name.constData(), *saved.value);
            } else {
                qunsetenv(saved.name.constData());
            }
        }
        m_savedXdgEnv.clear();
    }

private Q_SLOTS:
    void initTestCase()
    {
        PhosphorEngineRules::registerAllActions(PhosphorRules::ActionRegistry::instance());
        PhosphorEngineRules::registerPlacementFields(PhosphorRules::FieldRegistry::instance());
    }

    void init()
    {
        if (m_runtime) {
            m_runtime->stop();
            m_runtime.reset();
        }
        restoreXdgEnvironment();

        m_xdgDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/pzd-xdg-XXXXXX"));
        QVERIFY(m_xdgDir->isValid());
        for (const char* const name : {"CONFIG", "DATA", "STATE", "CACHE"}) {
            const QString dirPath = QDir(m_xdgDir->path()).filePath(QString::fromLatin1(name));
            QVERIFY(QDir().mkpath(dirPath));
            const QByteArray envVar = QByteArray("XDG_") + name + "_HOME";
            const std::optional<QByteArray> previous = qEnvironmentVariableIsSet(envVar.constData())
                ? std::optional<QByteArray>(qgetenv(envVar.constData()))
                : std::nullopt;
            m_savedXdgEnv.append(SavedEnvVar{envVar, previous});
            qputenv(envVar.constData(), dirPath.toUtf8());
        }

        // Keep the socket directory short so Unix socket paths stay within sun_path limits.
        m_socketDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/pzd-ipc-XXXXXX"));
        QVERIFY(m_socketDir->isValid());
        QVERIFY(startTestRuntime());
    }

    void cleanup()
    {
        if (m_runtime) {
            m_runtime->stop();
        }
        m_runtime.reset();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        m_socketDir.reset();
        m_xdgDir.reset();
        restoreXdgEnvironment();
    }

    void dualSocketsListAllPlacementTargets()
    {
        DaemonIpcServer::Options options;
        options.roleSocketPath = m_socketDir->filePath(QStringLiteral("nested/role.sock"));
        options.appSocketPath = m_socketDir->filePath(QStringLiteral("app/pz.sock"));

        DaemonIpcServer server(options);
        QVERIFY(server.isSessionLocked());
        QVERIFY(server.start(m_runtime.get()));
        QVERIFY(server.isRoleListening());
        QVERIFY(server.isAppListening());
        QCOMPARE(server.roleSocketPath(), options.roleSocketPath);
        QCOMPARE(server.appSocketPath(), options.appSocketPath);

        const ProcessResult roleList =
            runCtl({QStringLiteral("--socket"), options.roleSocketPath, QStringLiteral("list")});
        QVERIFY(roleList.started);
        QVERIFY(roleList.finished);
        QCOMPARE(roleList.exitStatus, QProcess::NormalExit);
        QCOMPARE(roleList.exitCode, 0);
        QCOMPARE(parseTargetList(roleList.stdoutData), expectedTargets());

        const ProcessResult appList =
            runCtl({QStringLiteral("--socket"), options.appSocketPath, QStringLiteral("list")});
        QVERIFY(appList.started);
        QVERIFY(appList.finished);
        QCOMPARE(appList.exitStatus, QProcess::NormalExit);
        QCOMPARE(appList.exitCode, 0);
        QCOMPARE(parseTargetList(appList.stdoutData), expectedTargets());

        server.stop();
    }

    void placementStatusReportsPlasmaZonesHostMetadata()
    {
        DaemonIpcServer::Options options;
        options.roleSocketPath = m_socketDir->filePath(QStringLiteral("role.sock"));
        options.appSocketPath = m_socketDir->filePath(QStringLiteral("app.sock"));

        DaemonIpcServer server(options);
        QVERIFY(server.start(m_runtime.get()));

        const ProcessResult statusResult = runCtl({QStringLiteral("--socket"), options.roleSocketPath,
                                                   QStringLiteral("placement"), QStringLiteral("status")});
        QVERIFY(statusResult.started);
        QVERIFY(statusResult.finished);
        QCOMPARE(statusResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(statusResult.exitCode, 0);

        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(statusResult.stdoutData, &parseError);
        QCOMPARE(parseError.error, QJsonParseError::NoError);
        QVERIFY(doc.isObject());

        const QJsonObject status = doc.object();
        QCOMPARE(status.value(QLatin1String("running")).toBool(), true);
        QCOMPARE(status.value(QLatin1String("locked")).toBool(), true);
        QCOMPARE(status.value(QLatin1String("inProcess")).toBool(), false);

        const QJsonObject host = status.value(QLatin1String("host")).toObject();
        QCOMPARE(host.value(QLatin1String("name")).toString(), QStringLiteral("plasmazones"));
        QCOMPARE(host.value(QLatin1String("version")).toString(), PlasmaZones::VERSION_STRING);

        const QJsonObject api = status.value(QLatin1String("api")).toObject();
        QCOMPARE(api.value(QLatin1String("major")).toInt(), 1);

        server.stop();
    }

    void sessionLockEnforcesFailClosedAccessOnBothSockets()
    {
        DaemonIpcServer::Options options;
        options.roleSocketPath = m_socketDir->filePath(QStringLiteral("role.sock"));
        options.appSocketPath = m_socketDir->filePath(QStringLiteral("app.sock"));

        DaemonIpcServer server(options);
        QVERIFY(server.isSessionLocked());
        QVERIFY(server.start(m_runtime.get()));

        // While locked, screens.setVirtual (IpcLockClass::Refused) fails with SESSION_LOCKED.
        QStringList lockFailures;
        for (const QString& socketPath : {options.roleSocketPath, options.appSocketPath}) {
            const ProcessResult lockedCall = runCtl({QStringLiteral("--socket"), socketPath, QStringLiteral("screens"),
                                                     QStringLiteral("setVirtual"), kScreenId, QStringLiteral("[]")});
            if (!lockedCall.started) {
                lockFailures.append(socketPath + QStringLiteral(": process did not start"));
                continue;
            }
            if (!lockedCall.finished) {
                lockFailures.append(socketPath + QStringLiteral(": process timed out"));
                continue;
            }
            if (lockedCall.exitStatus != QProcess::NormalExit) {
                lockFailures.append(socketPath + QStringLiteral(": process crashed"));
                continue;
            }
            if (lockedCall.exitCode == 0) {
                lockFailures.append(socketPath + QStringLiteral(": expected non-zero exit while locked"));
            }
            const QString combined = QString::fromUtf8(lockedCall.stdoutData + lockedCall.stderrData);
            if (!combined.contains(QStringLiteral("SESSION_LOCKED"))) {
                lockFailures.append(socketPath + QStringLiteral(": missing SESSION_LOCKED in output: ") + combined);
            }
        }
        QVERIFY2(lockFailures.isEmpty(), qPrintable(lockFailures.join(QLatin1String("; "))));

        // Unlocking updates placement.status and permits screens.setVirtual.
        server.setSessionLocked(false);
        QVERIFY(!server.isSessionLocked());

        const ProcessResult unlockedStatus = runCtl({QStringLiteral("--socket"), options.roleSocketPath,
                                                     QStringLiteral("placement"), QStringLiteral("status")});
        QVERIFY(unlockedStatus.started);
        QVERIFY(unlockedStatus.finished);
        QCOMPARE(unlockedStatus.exitStatus, QProcess::NormalExit);
        QCOMPARE(unlockedStatus.exitCode, 0);
        const QJsonDocument statusDoc = QJsonDocument::fromJson(unlockedStatus.stdoutData);
        QVERIFY(statusDoc.isObject());
        QCOMPARE(statusDoc.object().value(QLatin1String("locked")).toBool(), false);

        const ProcessResult unlockedCall =
            runCtl({QStringLiteral("--socket"), options.roleSocketPath, QStringLiteral("screens"),
                    QStringLiteral("setVirtual"), kScreenId, QStringLiteral("[]")});
        QVERIFY(unlockedCall.started);
        QVERIFY(unlockedCall.finished);
        QCOMPARE(unlockedCall.exitStatus, QProcess::NormalExit);
        QCOMPARE(unlockedCall.exitCode, 0);

        QJsonParseError parseError;
        const QJsonDocument screenDoc = QJsonDocument::fromJson(unlockedCall.stdoutData, &parseError);
        QCOMPARE(parseError.error, QJsonParseError::NoError);
        QVERIFY(screenDoc.isObject());
        QCOMPARE(screenDoc.object().value(QLatin1String("screen")).toString(), kScreenId);
        QCOMPARE(screenDoc.object().value(QLatin1String("output")).toString(), kScreenName);

        // Locking again re-engages refusal immediately.
        server.setSessionLocked(true);
        QVERIFY(server.isSessionLocked());

        const ProcessResult relockedCall =
            runCtl({QStringLiteral("--socket"), options.appSocketPath, QStringLiteral("screens"),
                    QStringLiteral("setVirtual"), kScreenId, QStringLiteral("[]")});
        QVERIFY(relockedCall.started);
        QVERIFY(relockedCall.finished);
        QCOMPARE(relockedCall.exitStatus, QProcess::NormalExit);
        QVERIFY(relockedCall.exitCode != 0);
        const QString relockedText = QString::fromUtf8(relockedCall.stdoutData + relockedCall.stderrData);
        QVERIFY2(relockedText.contains(QStringLiteral("SESSION_LOCKED")), qPrintable(relockedText));

        server.stop();
    }

    void duplicateSocketPathsBindSingleRouter()
    {
        const QString sharedPath = m_socketDir->filePath(QStringLiteral("shared.sock"));
        DaemonIpcServer::Options exactOptions;
        exactOptions.roleSocketPath = sharedPath;
        exactOptions.appSocketPath = sharedPath;

        DaemonIpcServer exactServer(exactOptions);
        QVERIFY(exactServer.start(m_runtime.get()));
        QVERIFY(exactServer.isRoleListening());
        QVERIFY(!exactServer.isAppListening());
        QCOMPARE(exactServer.roleSocketPath(), sharedPath);
        QVERIFY(exactServer.appSocketPath().isEmpty());

        const ProcessResult exactList = runCtl({QStringLiteral("--socket"), sharedPath, QStringLiteral("list")});
        QVERIFY(exactList.started);
        QVERIFY(exactList.finished);
        QCOMPARE(exactList.exitStatus, QProcess::NormalExit);
        QCOMPARE(exactList.exitCode, 0);
        QCOMPARE(parseTargetList(exactList.stdoutData), expectedTargets());
        exactServer.stop();

        // Also deduplicate when the parent directory matches through a symlink.
        const QString realDir = m_socketDir->filePath(QStringLiteral("real"));
        QVERIFY(QDir().mkpath(realDir));
        const QString linkDir = m_socketDir->filePath(QStringLiteral("link"));
        QCOMPARE(::symlink(QFile::encodeName(realDir).constData(), QFile::encodeName(linkDir).constData()), 0);

        DaemonIpcServer::Options aliasOptions;
        aliasOptions.roleSocketPath = QDir(realDir).filePath(QStringLiteral("same.sock"));
        aliasOptions.appSocketPath = linkDir + QStringLiteral("/./same.sock");

        DaemonIpcServer aliasServer(aliasOptions);
        QVERIFY(aliasServer.start(m_runtime.get()));
        QVERIFY(aliasServer.isRoleListening());
        QVERIFY(!aliasServer.isAppListening());

        const ProcessResult aliasList =
            runCtl({QStringLiteral("--socket"), aliasOptions.appSocketPath, QStringLiteral("list")});
        QVERIFY(aliasList.started);
        QVERIFY(aliasList.finished);
        QCOMPARE(aliasList.exitStatus, QProcess::NormalExit);
        QCOMPARE(aliasList.exitCode, 0);
        QCOMPARE(parseTargetList(aliasList.stdoutData), expectedTargets());
        aliasServer.stop();
    }

    void stopUnlinksSocketsAndRejectsClients()
    {
        DaemonIpcServer::Options options;
        options.roleSocketPath = m_socketDir->filePath(QStringLiteral("role.sock"));
        options.appSocketPath = m_socketDir->filePath(QStringLiteral("app.sock"));

        DaemonIpcServer server(options);
        QVERIFY(server.start(m_runtime.get()));
        QVERIFY(QFileInfo::exists(options.roleSocketPath));
        QVERIFY(QFileInfo::exists(options.appSocketPath));

        server.stop();
        QVERIFY(!server.isRoleListening());
        QVERIFY(!server.isAppListening());
        QVERIFY(server.roleSocketPath().isEmpty());
        QVERIFY(server.appSocketPath().isEmpty());
        QVERIFY(!QFileInfo::exists(options.roleSocketPath));
        QVERIFY(!QFileInfo::exists(options.appSocketPath));

        // Repeat stop() to confirm idempotency.
        server.stop();

        QStringList disconnectFailures;
        for (const QString& socketPath : {options.roleSocketPath, options.appSocketPath}) {
            const ProcessResult disconnected = runCtl({QStringLiteral("--socket"), socketPath, QStringLiteral("list")});
            if (!disconnected.started) {
                disconnectFailures.append(socketPath + QStringLiteral(": process did not start"));
                continue;
            }
            if (!disconnected.finished) {
                disconnectFailures.append(socketPath + QStringLiteral(": process timed out"));
                continue;
            }
            if (disconnected.exitStatus != QProcess::NormalExit) {
                disconnectFailures.append(socketPath + QStringLiteral(": process crashed"));
                continue;
            }
            if (disconnected.exitCode != 3) {
                disconnectFailures.append(
                    QStringLiteral("%1: expected exit code 3, got %2").arg(socketPath).arg(disconnected.exitCode));
            }
        }
        QVERIFY2(disconnectFailures.isEmpty(), qPrintable(disconnectFailures.join(QLatin1String("; "))));
    }

    void servicesClosingTearsDownServerCleanly()
    {
        DaemonIpcServer::Options options;
        options.roleSocketPath = m_socketDir->filePath(QStringLiteral("role.sock"));
        options.appSocketPath = m_socketDir->filePath(QStringLiteral("app.sock"));

        DaemonIpcServer server(options);
        QVERIFY(server.start(m_runtime.get()));
        QVERIFY(server.isRoleListening());
        QVERIFY(server.isAppListening());

        // EngineRuntime::stop() emits servicesClosing before resetting services.
        m_runtime->stop();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

        QVERIFY(!server.isRoleListening());
        QVERIFY(!server.isAppListening());
        QVERIFY(!QFileInfo::exists(options.roleSocketPath));
        QVERIFY(!QFileInfo::exists(options.appSocketPath));

        // Calls after teardown remain safe and report no listening socket.
        server.setSessionLocked(false);
        QVERIFY(!server.isSessionLocked());
        server.stop();

        const ProcessResult afterStop =
            runCtl({QStringLiteral("--socket"), options.roleSocketPath, QStringLiteral("list")});
        QVERIFY(afterStop.started);
        QVERIFY(afterStop.finished);
        QCOMPARE(afterStop.exitStatus, QProcess::NormalExit);
        QCOMPARE(afterStop.exitCode, 3);
    }

    void singleSocketBindFailureKeepsOtherSocketListening()
    {
        const QString blockedPath = m_socketDir->filePath(QStringLiteral("occupied.sock"));
        QVERIFY(createBlockingFile(blockedPath));

        DaemonIpcServer::Options options;
        options.roleSocketPath = blockedPath;
        options.appSocketPath = m_socketDir->filePath(QStringLiteral("fallback.sock"));

        DaemonIpcServer server(options);
        QVERIFY(server.start(m_runtime.get()));
        QVERIFY(!server.isRoleListening());
        QVERIFY(server.isAppListening());
        QCOMPARE(server.appSocketPath(), options.appSocketPath);

        const ProcessResult listResult =
            runCtl({QStringLiteral("--socket"), options.appSocketPath, QStringLiteral("list")});
        QVERIFY(listResult.started);
        QVERIFY(listResult.finished);
        QCOMPARE(listResult.exitStatus, QProcess::NormalExit);
        QCOMPARE(listResult.exitCode, 0);
        QCOMPARE(parseTargetList(listResult.stdoutData), expectedTargets());

        server.stop();
        QVERIFY(!QFileInfo::exists(options.appSocketPath));
        QVERIFY(QFileInfo::exists(blockedPath));
    }

    void bothSocketsFailToBindReturnsFalseAndCleansUp()
    {
        const QString blockedRole = m_socketDir->filePath(QStringLiteral("blocked-role.sock"));
        const QString blockedApp = m_socketDir->filePath(QStringLiteral("blocked-app.sock"));
        QVERIFY(createBlockingFile(blockedRole));
        QVERIFY(createBlockingFile(blockedApp));

        DaemonIpcServer::Options options;
        options.roleSocketPath = blockedRole;
        options.appSocketPath = blockedApp;

        DaemonIpcServer server(options);
        QVERIFY(!server.start(m_runtime.get()));
        QVERIFY(!server.isRoleListening());
        QVERIFY(!server.isAppListening());
        QVERIFY(server.roleSocketPath().isEmpty());
        QVERIFY(server.appSocketPath().isEmpty());

        // Stopping the runtime after a failed start stays clean.
        m_runtime->stop();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(QFileInfo::exists(blockedRole));
        QVERIFY(QFileInfo::exists(blockedApp));
    }

    void restartPreservesLockStateAndRebindsBothSockets()
    {
        DaemonIpcServer::Options options;
        options.roleSocketPath = m_socketDir->filePath(QStringLiteral("role.sock"));
        options.appSocketPath = m_socketDir->filePath(QStringLiteral("app.sock"));

        DaemonIpcServer server(options);
        QVERIFY(server.start(m_runtime.get()));
        server.setSessionLocked(false);
        QVERIFY(!server.isSessionLocked());

        server.stop();
        QVERIFY(!server.isRoleListening());
        QVERIFY(!server.isAppListening());
        QVERIFY(!QFileInfo::exists(options.roleSocketPath));
        QVERIFY(!QFileInfo::exists(options.appSocketPath));

        // Restart the same instance and confirm lock state and sockets return.
        QVERIFY(server.start(m_runtime.get()));
        QVERIFY(server.isRoleListening());
        QVERIFY(server.isAppListening());
        QVERIFY(!server.isSessionLocked());

        const ProcessResult roleStatus = runCtl({QStringLiteral("--socket"), options.roleSocketPath,
                                                 QStringLiteral("placement"), QStringLiteral("status")});
        QVERIFY(roleStatus.started);
        QVERIFY(roleStatus.finished);
        QCOMPARE(roleStatus.exitStatus, QProcess::NormalExit);
        QCOMPARE(roleStatus.exitCode, 0);
        const QJsonDocument statusDoc = QJsonDocument::fromJson(roleStatus.stdoutData);
        QVERIFY(statusDoc.isObject());
        QCOMPARE(statusDoc.object().value(QLatin1String("locked")).toBool(), false);

        const ProcessResult appList =
            runCtl({QStringLiteral("--socket"), options.appSocketPath, QStringLiteral("list")});
        QVERIFY(appList.started);
        QVERIFY(appList.finished);
        QCOMPARE(appList.exitStatus, QProcess::NormalExit);
        QCOMPARE(appList.exitCode, 0);
        QCOMPARE(parseTargetList(appList.stdoutData), expectedTargets());

        server.stop();
    }

    void relativeRolePathDoesNotBlockMatchingAbsoluteAppPath()
    {
        const QString savedWorkingDir = QDir::currentPath();
        QVERIFY(QDir::setCurrent(m_socketDir->path()));
        const auto restoreWorkingDir = qScopeGuard([savedWorkingDir]() {
            QDir::setCurrent(savedWorkingDir);
        });

        DaemonIpcServer::Options options;
        options.roleSocketPath = QStringLiteral("rel.sock");
        options.appSocketPath = m_socketDir->filePath(QStringLiteral("rel.sock"));

        DaemonIpcServer server(options);
        QVERIFY(server.start(m_runtime.get()));
        QVERIFY(!server.isRoleListening());
        QVERIFY(server.isAppListening());
        QCOMPARE(server.appSocketPath(), options.appSocketPath);

        const ProcessResult appList =
            runCtl({QStringLiteral("--socket"), options.appSocketPath, QStringLiteral("list")});
        QVERIFY(appList.started);
        QVERIFY(appList.finished);
        QCOMPARE(appList.exitStatus, QProcess::NormalExit);
        QCOMPARE(appList.exitCode, 0);
        QCOMPARE(parseTargetList(appList.stdoutData), expectedTargets());

        server.stop();
        QVERIFY(!QFileInfo::exists(options.appSocketPath));
    }
};

QTEST_MAIN(TestDaemonIpcServer)
#include "test_daemon_ipc_server.moc"
