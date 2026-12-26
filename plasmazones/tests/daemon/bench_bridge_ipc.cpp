// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file bench_bridge_ipc.cpp
 * @brief Main-thread JSON and round-trip latency benchmarks for the KWin effect
 *        hot paths over IpcPlacementTransport -> IpcRouter -> BridgeTarget.
 *
 * Measures exact p50 / p95 / p99 latencies in microseconds for:
 *   1. Hot drag move (WindowDrag.updateDragCursor, one-way enqueue and async round-trip)
 *   2. Window frame geometry update (WindowTracking.setFrameGeometry, one-way and round-trip)
 *   3. Snap-assist thumbnail DMA-BUF FD pass (Overlay.setWindowThumbnailDmabuf with memfd)
 *
 * Run exclusively in RelWithDebInfo via run-slot --exclusive:
 *   QT_QPA_PLATFORM=offscreen ./build-relwithdebinfo/bin/bench_bridge_ipc
 */

#include "host/daemonipcserver.h"

#include "FakePhysicalScreenSource.h"

#include <PhosphorEngineRules/MatchFields.h>
#include <PhosphorEngineRules/Registration.h>
#include <PhosphorEngineRuntime/DmabufThumbnail.h>
#include <PhosphorEngineRuntime/EngineRuntime.h>
#include <PhosphorEngineRuntime/ISurfacePresentationHost.h>
#include <PhosphorIpc/UniqueFd.h>
#include <PhosphorLayer/ILayerShellTransport.h>
#include <PhosphorPlacementIpc/IpcPlacementTransport.h>
#include <PhosphorProtocol/BridgeMarshalling.h>
#include <PhosphorProtocol/BridgeTypes.h>
#include <PhosphorProtocol/ServiceConstants.h>
#include <PhosphorRules/FieldRegistry.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorWorkspaces/IActivityBackend.h>
#include <PhosphorWorkspaces/IVirtualDesktopBackend.h>

#include <QCoreApplication>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QEvent>
#include <QEventLoop>
#include <QList>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QVariant>
#include <QVariantList>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <numeric>
#include <optional>
#include <sys/mman.h>
#include <utility>
#include <vector>

namespace {

using PhosphorCompositor::TransportReply;
using PhosphorEngineRuntime::EngineRuntime;
using PhosphorIpc::UniqueFd;
using PhosphorPlacementIpc::IpcPlacementTransport;
using PhosphorScreens::FakePhysicalScreenSource;
using PlasmaZones::DaemonIpcServer;
namespace Interface = PhosphorProtocol::Service::Interface;

const QString kScreenName = QStringLiteral("DP-1");
const QString kScreenId = QStringLiteral("Acme:DisplayA:1001");
constexpr int kWarmupIterations = 50;
constexpr int kBenchIterations = 1000;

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
public:
    explicit StubVirtualDesktopBackend(QObject* parent = nullptr)
        : PhosphorWorkspaces::IVirtualDesktopBackend(parent)
    {
        m_snapshot.desktops = {
            PhosphorWorkspaces::DesktopEntry{.position = 0,
                                             .id = QStringLiteral("desktop-1"),
                                             .name = QStringLiteral("Desktop 1")},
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

} // namespace

namespace BenchBridgeIpcDetail {

class NoopPresentationHost final : public PhosphorEngineRuntime::ISurfacePresentationHost
{
public:
    RenderBackend renderBackend() const override
    {
        return {};
    }

    void configureQmlEngine(QQmlEngine&) override
    {
    }

    bool thumbnailImportReady() override
    {
        return true;
    }

    bool importThumbnail(const QString&, const PhosphorEngineRuntime::DmabufThumbnailDesc&, RevealThumbnail) override
    {
        ++importCount;
        return true;
    }

    QString thumbnailUrlFor(const QString&) const override
    {
        return {};
    }

    void clearThumbnails() override
    {
    }

    int importCount = 0;
};

} // namespace BenchBridgeIpcDetail

namespace {

struct LatencyStats
{
    double p50Us = 0.0;
    double p95Us = 0.0;
    double p99Us = 0.0;
    double meanUs = 0.0;
    double maxUs = 0.0;
};

LatencyStats summarizeNs(std::vector<int64_t> samplesNs)
{
    if (samplesNs.empty()) {
        return {};
    }
    std::sort(samplesNs.begin(), samplesNs.end());
    const auto atPercentile = [&samplesNs](double p) -> double {
        const double rawIndex = p * static_cast<double>(samplesNs.size() - 1);
        const auto idx = static_cast<std::size_t>(rawIndex);
        return static_cast<double>(samplesNs[idx]) / 1000.0;
    };
    const double sum = std::accumulate(samplesNs.begin(), samplesNs.end(), 0.0);
    return {
        .p50Us = atPercentile(0.50),
        .p95Us = atPercentile(0.95),
        .p99Us = atPercentile(0.99),
        .meanUs = (sum / static_cast<double>(samplesNs.size())) / 1000.0,
        .maxUs = static_cast<double>(samplesNs.back()) / 1000.0,
    };
}

void logStats(const char* label, const LatencyStats& stats)
{
    qInfo().nospace() << "[BENCH] " << label << " (n=" << kBenchIterations << "): p50=" << stats.p50Us
                      << "us p95=" << stats.p95Us << "us p99=" << stats.p99Us << "us mean=" << stats.meanUs
                      << "us max=" << stats.maxUs << "us";
}

} // namespace

class BenchBridgeIpc : public QObject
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
    std::unique_ptr<EngineRuntime> m_runtime;
    std::unique_ptr<DaemonIpcServer> m_server;
    std::unique_ptr<IpcPlacementTransport> m_transport;
    BenchBridgeIpcDetail::NoopPresentationHost* m_presentation = nullptr;

    void setIsolatedEnv(const QByteArray& name, const QByteArray& value)
    {
        const std::optional<QByteArray> previous = qEnvironmentVariableIsSet(name.constData())
            ? std::optional<QByteArray>(qgetenv(name.constData()))
            : std::nullopt;
        m_savedEnv.append(SavedEnvVar{name, previous});
        qputenv(name.constData(), value);
    }

    void restoreIsolatedEnv()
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

    std::optional<TransportReply> callSync(const QString& iface, const QString& method, const QVariantList& args)
    {
        std::optional<TransportReply> result;
        QObject guard;
        m_transport->callAsync(&guard, iface, method, args, [&result](const TransportReply& reply) {
            result = reply;
        });
        if (!QTest::qWaitFor([&result]() {
                return result.has_value();
            })) {
            return std::nullopt;
        }
        return result;
    }

private Q_SLOTS:
    void initTestCase()
    {
        PhosphorEngineRules::registerAllActions(PhosphorRules::ActionRegistry::instance());
        PhosphorEngineRules::registerPlacementFields(PhosphorRules::FieldRegistry::instance());

        m_xdgDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/pz-bench-xdg-XXXXXX"));
        QVERIFY(m_xdgDir->isValid());
        for (const char* const name : {"CONFIG", "DATA", "STATE", "CACHE"}) {
            const QString dirPath = QDir(m_xdgDir->path()).filePath(QString::fromLatin1(name));
            QVERIFY(QDir().mkpath(dirPath));
            setIsolatedEnv(QByteArray("XDG_") + name + "_HOME", dirPath.toUtf8());
        }

        m_socketDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/pz-b-XXXXXX"));
        QVERIFY(m_socketDir->isValid());
        setIsolatedEnv(QByteArrayLiteral("XDG_RUNTIME_DIR"), m_socketDir->path().toUtf8());

        EngineRuntime::Platform platform;
        platform.layerShell = std::make_unique<StubLayerShellTransport>();
        auto presentation = std::make_unique<BenchBridgeIpcDetail::NoopPresentationHost>();
        m_presentation = presentation.get();
        platform.presentation = std::move(presentation);
        auto screens = std::make_unique<FakePhysicalScreenSource>();
        screens->addScreen(kScreenName, QRect(0, 0, 2560, 1440), kScreenId);
        platform.physicalScreens = std::move(screens);
        platform.desktops = std::make_unique<StubVirtualDesktopBackend>();
        platform.activities = std::make_unique<StubActivityBackend>();
        platform.useGeometrySensors = false;

        m_runtime = std::make_unique<EngineRuntime>(std::move(platform));
        QVERIFY(m_runtime->init());
        m_runtime->start();
        QCoreApplication::processEvents();

        const qint64 selfPid = QCoreApplication::applicationPid();
        DaemonIpcServer::Options options;
        options.roleSocketPath = m_socketDir->filePath(QStringLiteral("role.sock"));
        options.appSocketPath = m_socketDir->filePath(QStringLiteral("app.sock"));
        options.descriptorSocketPath = m_socketDir->filePath(QStringLiteral("fd.sock"));
        options.initialLocked = false;
        options.isCompositor = [selfPid](qint64 pid) {
            return pid == selfPid;
        };

        m_server = std::make_unique<DaemonIpcServer>(options);
        QVERIFY(m_server->start(m_runtime.get()));

        m_transport = std::make_unique<IpcPlacementTransport>(options.roleSocketPath);
        m_transport->start();
        QTRY_VERIFY(m_transport->isConnected());

        const auto regReply = callSync(QString(Interface::CompositorBridge), QStringLiteral("registerBridge"),
                                       {QStringLiteral("kwin"), QString::number(PhosphorProtocol::Service::ApiVersion),
                                        QStringList{QStringLiteral("borderless"), QStringLiteral("animation")}});
        QVERIFY(regReply.has_value());
        QVERIFY2(regReply->ok, qPrintable(regReply->errorMessage));
        const auto regResult = regReply->argAt<PhosphorProtocol::BridgeRegistrationResult>(0);
        QVERIFY(regResult.sessionId != QLatin1String("REJECTED"));
    }

    void cleanupTestCase()
    {
        if (m_transport) {
            m_transport->stop();
            m_transport.reset();
        }
        if (m_server) {
            m_server->stop();
            m_server.reset();
        }
        if (m_runtime) {
            m_runtime->stop();
            m_runtime.reset();
        }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        m_socketDir.reset();
        m_xdgDir.reset();
        restoreIsolatedEnv();
    }

    void benchHotDragMove()
    {
        const QString windowId = QStringLiteral("org.kde.konsole|11111111-2222-3333-4444-555555555555");
        const auto beginReply = callSync(QString(Interface::WindowDrag), QStringLiteral("beginDrag"),
                                         {windowId, 100, 100, 1200, 800, kScreenId, 1});
        QVERIFY(beginReply.has_value());
        QVERIFY2(beginReply->ok, qPrintable(beginReply->errorMessage));

        // 1a. One-way main-thread encode + socket write (compositor frame budget cost).
        std::vector<int64_t> oneWaySamples;
        oneWaySamples.reserve(kBenchIterations);
        for (int i = -kWarmupIterations; i < kBenchIterations; ++i) {
            const int x = 200 + (i % 800);
            const int y = 200 + (i % 600);
            const auto t0 = std::chrono::steady_clock::now();
            m_transport->sendOneWay(QString(Interface::WindowDrag), QStringLiteral("updateDragCursor"),
                                    {windowId, x, y, 0x02000000, 1});
            const auto t1 = std::chrono::steady_clock::now();
            if (i >= 0) {
                oneWaySamples.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
            }
            if ((i & 31) == 0) {
                QCoreApplication::processEvents();
            }
        }
        QCoreApplication::processEvents();
        logStats("WindowDrag.updateDragCursor [one-way main-thread]", summarizeNs(std::move(oneWaySamples)));

        // 1b. Async round-trip (JSON encode -> Unix socket -> BridgeTarget -> DragResolver -> reply -> JSON decode).
        std::vector<int64_t> enqueueSamples;
        std::vector<int64_t> roundTripSamples;
        enqueueSamples.reserve(kBenchIterations);
        roundTripSamples.reserve(kBenchIterations);
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        for (int i = -kWarmupIterations; i < kBenchIterations; ++i) {
            const int x = 200 + (i % 800);
            const int y = 200 + (i % 600);
            std::optional<TransportReply> reply;
            QObject guard;
            timeout.start(5000);
            const auto t0 = std::chrono::steady_clock::now();
            m_transport->callAsync(&guard, QString(Interface::WindowDrag), QStringLiteral("updateDragCursor"),
                                   {windowId, x, y, 0x02000000, 1}, [&reply, &loop](const TransportReply& r) {
                                       reply = r;
                                       loop.quit();
                                   });
            const auto tEnqueue = std::chrono::steady_clock::now();
            if (!reply.has_value()) {
                loop.exec();
            }
            const auto tDone = std::chrono::steady_clock::now();
            timeout.stop();
            QVERIFY(reply.has_value());
            QVERIFY2(reply->ok, qPrintable(reply->errorMessage));
            if (i >= 0) {
                enqueueSamples.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(tEnqueue - t0).count());
                roundTripSamples.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(tDone - t0).count());
            }
        }
        logStats("WindowDrag.updateDragCursor [callAsync enqueue]", summarizeNs(std::move(enqueueSamples)));
        logStats("WindowDrag.updateDragCursor [callAsync round-trip]", summarizeNs(std::move(roundTripSamples)));

        const auto endReply =
            callSync(QString(Interface::WindowDrag), QStringLiteral("endDrag"), {windowId, 400, 400, 0, 0, true});
        QVERIFY(endReply.has_value());
        QVERIFY2(endReply->ok, qPrintable(endReply->errorMessage));
    }

    void benchWindowGeometryUpdate()
    {
        const QString windowId = QStringLiteral("org.kde.konsole|11111111-2222-3333-4444-555555555555");

        std::vector<int64_t> oneWaySamples;
        oneWaySamples.reserve(kBenchIterations);
        for (int i = -kWarmupIterations; i < kBenchIterations; ++i) {
            const int x = 100 + (i % 500);
            const int y = 100 + (i % 400);
            const auto t0 = std::chrono::steady_clock::now();
            m_transport->sendOneWay(QString(Interface::WindowTracking), QStringLiteral("setFrameGeometry"),
                                    {windowId, x, y, 1280, 720});
            const auto t1 = std::chrono::steady_clock::now();
            if (i >= 0) {
                oneWaySamples.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
            }
            if ((i & 31) == 0) {
                QCoreApplication::processEvents();
            }
        }
        QCoreApplication::processEvents();
        logStats("WindowTracking.setFrameGeometry [one-way main-thread]", summarizeNs(std::move(oneWaySamples)));

        std::vector<int64_t> enqueueSamples;
        std::vector<int64_t> roundTripSamples;
        enqueueSamples.reserve(kBenchIterations);
        roundTripSamples.reserve(kBenchIterations);
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        for (int i = -kWarmupIterations; i < kBenchIterations; ++i) {
            const int x = 100 + (i % 500);
            const int y = 100 + (i % 400);
            std::optional<TransportReply> reply;
            QObject guard;
            timeout.start(5000);
            const auto t0 = std::chrono::steady_clock::now();
            m_transport->callAsync(&guard, QString(Interface::WindowTracking), QStringLiteral("setFrameGeometry"),
                                   {windowId, x, y, 1280, 720}, [&reply, &loop](const TransportReply& r) {
                                       reply = r;
                                       loop.quit();
                                   });
            const auto tEnqueue = std::chrono::steady_clock::now();
            if (!reply.has_value()) {
                loop.exec();
            }
            const auto tDone = std::chrono::steady_clock::now();
            timeout.stop();
            QVERIFY(reply.has_value());
            QVERIFY2(reply->ok, qPrintable(reply->errorMessage));
            if (i >= 0) {
                enqueueSamples.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(tEnqueue - t0).count());
                roundTripSamples.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(tDone - t0).count());
            }
        }
        logStats("WindowTracking.setFrameGeometry [callAsync enqueue]", summarizeNs(std::move(enqueueSamples)));
        logStats("WindowTracking.setFrameGeometry [callAsync round-trip]", summarizeNs(std::move(roundTripSamples)));
    }

    void benchSnapAssistDmabufPass()
    {
        const UniqueFd pictureFd(::memfd_create("pz-bench-dmabuf", MFD_CLOEXEC));
        const UniqueFd fenceFd(::memfd_create("pz-bench-fence", MFD_CLOEXEC));
        QVERIFY(pictureFd.isValid());
        QVERIFY(fenceFd.isValid());

        const QString handle = QStringLiteral("{33333333-3333-3333-3333-333333333333}");
        constexpr qulonglong kModifier = 0x0300000000606015ULL;
        const int importsBefore = m_presentation->importCount;

        std::vector<int64_t> enqueueSamples;
        std::vector<int64_t> roundTripSamples;
        enqueueSamples.reserve(kBenchIterations);
        roundTripSamples.reserve(kBenchIterations);
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        for (int i = -kWarmupIterations; i < kBenchIterations; ++i) {
            const QVariantList args{
                handle,
                320,
                180,
                uint{0x34325241},
                kModifier,
                uint{1280},
                uint{0},
                QVariant::fromValue(QDBusUnixFileDescriptor(pictureFd.get())),
                QVariant::fromValue(QDBusUnixFileDescriptor(fenceFd.get())),
            };
            std::optional<TransportReply> reply;
            QObject guard;
            timeout.start(5000);
            const auto t0 = std::chrono::steady_clock::now();
            m_transport->callAsync(&guard, QString(Interface::Overlay), QStringLiteral("setWindowThumbnailDmabuf"),
                                   args, [&reply, &loop](const TransportReply& r) {
                                       reply = r;
                                       loop.quit();
                                   });
            const auto tEnqueue = std::chrono::steady_clock::now();
            if (!reply.has_value()) {
                loop.exec();
            }
            const auto tDone = std::chrono::steady_clock::now();
            timeout.stop();
            QVERIFY(reply.has_value());
            QVERIFY2(reply->ok, qPrintable(reply->errorMessage));
            QCOMPARE(reply->values, (QVariantList{true, false}));
            if (i >= 0) {
                enqueueSamples.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(tEnqueue - t0).count());
                roundTripSamples.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(tDone - t0).count());
            }
        }
        QCOMPARE(m_presentation->importCount - importsBefore, kWarmupIterations + kBenchIterations);
        logStats("Overlay.setWindowThumbnailDmabuf [callAsync+SCM_RIGHTS enqueue]",
                 summarizeNs(std::move(enqueueSamples)));
        logStats("Overlay.setWindowThumbnailDmabuf [callAsync+SCM_RIGHTS round-trip]",
                 summarizeNs(std::move(roundTripSamples)));
    }
};

QTEST_MAIN(BenchBridgeIpc)
#include "bench_bridge_ipc.moc"
