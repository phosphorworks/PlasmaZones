// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/kwinsurfacepresentation.h"
#include "rendering/dmabuffencewaiter.h"
#include "rendering/dmabuftextureprovider.h"

#include <PhosphorAnimation/PhosphorProfileRegistry.h>
#include <PhosphorEngineRuntime/DmabufThumbnail.h>
#include <PhosphorEngineRuntime/OverlayService.h>
#include <PhosphorEngineRuntime/ShaderRegistry.h>
#include <PhosphorEngineRuntime/SnapAssistThumbnailProvider.h>
#include <PhosphorLayer/ILayerShellTransport.h>
#include <PhosphorProtocol/ZoneTypes.h>
#include <PhosphorScreens/IPhysicalScreenSource.h>
#include <PhosphorScreens/Manager.h>
#include <PhosphorSurfaces/SurfaceManager.h>

#include <rhi/qrhi.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QEventLoop>
#include <QGuiApplication>
#include <QMargins>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRect>
#include <QSGRendererInterface>
#include <QScreen>
#include <QSignalSpy>
#include <QSize>
#include <QString>
#include <QTest>
#include <QVariantMap>
#include <QVector>

#include <fcntl.h>
#include <memory>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <utility>

using namespace PlasmaZones;
using PhosphorLayer::Anchors;
using PhosphorLayer::ILayerShellTransport;
using PhosphorLayer::ITransportHandle;
using PhosphorLayer::KeyboardInteractivity;
using PhosphorLayer::Layer;
using PhosphorLayer::TransportAttachArgs;
using PhosphorLayer::WindowCreateArgs;
using PhosphorScreens::IPhysicalScreenSource;
using PhosphorScreens::PhysicalScreen;
using PhosphorScreens::ScreenManager;
using PhosphorSurfaces::SurfaceManager;

namespace {

constexpr uint32_t fourcc(char a, char b, char c, char d)
{
    return static_cast<uint32_t>(a) | (static_cast<uint32_t>(b) << 8) | (static_cast<uint32_t>(c) << 16)
        | (static_cast<uint32_t>(d) << 24);
}

constexpr uint32_t Ar24 = fourcc('A', 'R', '2', '4');
constexpr uint64_t ModLinear = 0;

DmabufThumbnailDesc validDescriptor(int fd, int fenceFd = -1)
{
    DmabufThumbnailDesc desc;
    desc.fd = fd;
    desc.fenceFd = fenceFd;
    desc.width = 64;
    desc.height = 64;
    desc.fourcc = Ar24;
    desc.modifier = ModLinear;
    desc.stride = 64 * 4;
    desc.offset = 0;
    return desc;
}

bool pipeReadEndClosed(int writeFd)
{
    struct pollfd pfd{};
    pfd.fd = writeFd;
    pfd.events = POLLOUT;
    if (::poll(&pfd, 1, 0) < 0) {
        return false;
    }
    return (pfd.revents & POLLERR) != 0;
}

void pumpEvents()
{
    for (int i = 0; i < 4; ++i) {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }
}

class NullTransportHandle final : public ITransportHandle
{
public:
    explicit NullTransportHandle(QQuickWindow* win)
        : m_window(win)
    {
    }

    QQuickWindow* window() const override
    {
        return m_window;
    }

    bool isConfigured() const override
    {
        return true;
    }

    void setMargins(QMargins m) override
    {
        m_margins = m;
    }

    void setLayer(Layer l) override
    {
        m_layer = l;
    }

    void setExclusiveZone(int z) override
    {
        m_exclusiveZone = z;
    }

    void setKeyboardInteractivity(KeyboardInteractivity k) override
    {
        m_keyboard = k;
    }

    void setAnchors(Anchors a) override
    {
        m_anchors = a;
    }

    void setDesiredSize(QSize size) override
    {
        m_desiredSize = size;
    }

    QSize configuredSize() const override
    {
        return m_window ? m_window->size() : QSize();
    }

private:
    QQuickWindow* m_window = nullptr;
    QMargins m_margins;
    Layer m_layer = Layer::Overlay;
    int m_exclusiveZone = 0;
    KeyboardInteractivity m_keyboard = KeyboardInteractivity::None;
    Anchors m_anchors;
    QSize m_desiredSize;
};

class NullLayerShellTransport final : public ILayerShellTransport
{
public:
    bool isSupported() const override
    {
        return true;
    }

    bool providesWindows() const override
    {
        return false;
    }

    QQuickWindow* createWindow(const WindowCreateArgs& /*args*/) override
    {
        return nullptr;
    }

    std::unique_ptr<ITransportHandle> attach(QQuickWindow* win, const TransportAttachArgs& /*args*/) override
    {
        return std::make_unique<NullTransportHandle>(win);
    }

    CompositorLostCookie addCompositorLostCallback(CompositorLostCallback /*cb*/) override
    {
        return ++nextCookie;
    }

    void removeCompositorLostCallback(CompositorLostCookie /*cookie*/) override
    {
    }

    CompositorLostCookie nextCookie = 0;
};

class SingleScreenSource final : public IPhysicalScreenSource
{
    Q_OBJECT

public:
    explicit SingleScreenSource(PhysicalScreen screen, QObject* parent = nullptr)
        : IPhysicalScreenSource(parent)
        , m_screen(std::move(screen))
    {
    }

    QVector<PhysicalScreen> screens() const override
    {
        return {m_screen};
    }

    PhysicalScreen primaryScreen() const override
    {
        return m_screen;
    }

private:
    PhysicalScreen m_screen;
};

QQuickItem* findSnapAssistSlot(QQuickItem* item)
{
    if (!item) {
        return nullptr;
    }
    if (item->metaObject()->indexOfProperty("thumbnails") >= 0
        && item->metaObject()->indexOfProperty("emptyZones") >= 0) {
        return item;
    }
    const auto children = item->childItems();
    for (QQuickItem* child : children) {
        if (QQuickItem* found = findSnapAssistSlot(child)) {
            return found;
        }
    }
    return nullptr;
}

struct OverlayFixture
{
    QString screenId = QStringLiteral("DP-1");
    QRect screenGeom = QRect(0, 0, 1280, 720);
    std::unique_ptr<SingleScreenSource> screenSource;
    std::unique_ptr<ScreenManager> screenManager;
    ShaderRegistry shaderRegistry;
    PhosphorAnimation::PhosphorProfileRegistry profileRegistry;
    KWinSurfacePresentation* presentation = nullptr;
    std::unique_ptr<OverlayService> service;

    bool init()
    {
        QScreen* qscreen = QGuiApplication::primaryScreen();
        if (!qscreen) {
            return false;
        }
        screenSource = std::make_unique<SingleScreenSource>(PhysicalScreen{
            .name = screenId,
            .identifier = screenId,
            .geometry = screenGeom,
            .qscreen = qscreen,
        });
        screenManager = std::make_unique<ScreenManager>(ScreenManager::Config{
            .physicalScreenSource = screenSource.get(),
            .useGeometrySensors = false,
        });
        screenManager->start();

        auto ownedTransport = std::make_unique<NullLayerShellTransport>();
        auto ownedPresentation = std::make_unique<KWinSurfacePresentation>();
        presentation = ownedPresentation.get();
        service = std::make_unique<OverlayService>(screenManager.get(), &shaderRegistry, &profileRegistry,
                                                   std::move(ownedTransport), std::move(ownedPresentation));
        return service->surfaceManager() != nullptr;
    }
};

} // namespace

class TestKWinSurfacePresentation : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        DmabufTextureProvider::clearVulkanCaches();
        m_dmabufFd = ::memfd_create("thumbnail", MFD_CLOEXEC);
        QVERIFY(m_dmabufFd >= 0);
    }

    void cleanup()
    {
        if (m_dmabufFd >= 0) {
            ::close(m_dmabufFd);
            m_dmabufFd = -1;
        }
        DmabufTextureProvider::clearVulkanCaches();
        pumpEvents();
    }

    void fenceWaiterEmitsReadyWhenReadable()
    {
        int fds[2] = {-1, -1};
        QCOMPARE(::pipe2(fds, O_CLOEXEC), 0);

        QPointer<DmabufFenceWaiter> waiter = new DmabufFenceWaiter(fds[0], /*timeoutMs=*/1000);
        QSignalSpy readySpy(waiter, &DmabufFenceWaiter::ready);

        const char byte = 1;
        QCOMPARE(::write(fds[1], &byte, 1), ssize_t(1));
        QTRY_COMPARE(readySpy.count(), 1);
        QTRY_VERIFY(waiter.isNull());
        QVERIFY(pipeReadEndClosed(fds[1]));

        ::close(fds[1]);
    }

    void fenceWaiterTimeoutDoesNotEmitReady()
    {
        int fds[2] = {-1, -1};
        QCOMPARE(::pipe2(fds, O_CLOEXEC), 0);

        QPointer<DmabufFenceWaiter> waiter = new DmabufFenceWaiter(fds[0], /*timeoutMs=*/30);
        QSignalSpy readySpy(waiter, &DmabufFenceWaiter::ready);

        QTRY_VERIFY_WITH_TIMEOUT(waiter.isNull(), 1000);
        QCOMPARE(readySpy.count(), 0);
        QVERIFY(pipeReadEndClosed(fds[1]));

        ::close(fds[1]);
    }

    void fenceWaiterCancelPreventsReadyOnReadableAndTimeout()
    {
        int fds[2] = {-1, -1};
        QCOMPARE(::pipe2(fds, O_CLOEXEC), 0);

        QPointer<DmabufFenceWaiter> waiter = new DmabufFenceWaiter(fds[0], /*timeoutMs=*/30);
        QSignalSpy readySpy(waiter, &DmabufFenceWaiter::ready);

        waiter->cancel();
        // Read end closes immediately when cancel() runs.
        QVERIFY(pipeReadEndClosed(fds[1]));

        // Wait past the original timeout to ensure neither notifier nor timer fires.
        QTest::qWait(80);
        QCOMPARE(readySpy.count(), 0);
        QVERIFY(waiter.isNull());

        ::close(fds[1]);
    }

    void fenceWaiterCancelOnAlreadyReadableFdPreventsReady()
    {
        int fds[2] = {-1, -1};
        QCOMPARE(::pipe2(fds, O_CLOEXEC), 0);
        const char byte = 1;
        QCOMPARE(::write(fds[1], &byte, 1), ssize_t(1));

        QPointer<DmabufFenceWaiter> waiter = new DmabufFenceWaiter(fds[0], /*timeoutMs=*/50);
        QSignalSpy readySpy(waiter, &DmabufFenceWaiter::ready);

        waiter->cancel();
        QVERIFY(pipeReadEndClosed(fds[1]));
        QTest::qWait(80);
        QCOMPARE(readySpy.count(), 0);
        QVERIFY(waiter.isNull());

        ::close(fds[1]);
    }

    void presentationResetCancelsWaiterAndRecoversCleanly()
    {
        KWinSurfacePresentation presentation;
        DmabufTextureProvider* provider = presentation.textureProvider();
        QVERIFY(provider != nullptr);

        const auto gpu = reinterpret_cast<VkPhysicalDevice>(quintptr(0x2000));
        provider->updateImportDevice({gpu}, [](VkPhysicalDevice) {
            return true;
        });
        QVERIFY(presentation.thumbnailImportReady());

        const QString revealedHandle = QStringLiteral("{11111111-1111-1111-1111-111111111111}");
        const QString pendingHandle = QStringLiteral("{22222222-2222-2222-2222-222222222222}");

        QString revealedUrl;
        QVERIFY(presentation.importThumbnail(revealedHandle, validDescriptor(m_dmabufFd),
                                             [&revealedUrl](const QString& url) {
                                                 revealedUrl = url;
                                             }));
        QVERIFY(!revealedUrl.isEmpty());
        QCOMPARE(presentation.thumbnailUrlFor(revealedHandle), revealedUrl);

        int fencePipe[2] = {-1, -1};
        QCOMPARE(::pipe2(fencePipe, O_CLOEXEC), 0);
        int staleRevealCount = 0;
        QVERIFY(presentation.importThumbnail(pendingHandle, validDescriptor(m_dmabufFd, fencePipe[0]),
                                             [&staleRevealCount](const QString&) {
                                                 ++staleRevealCount;
                                             }));
        // Close our copy of the read end; only the waiter holds its dup now.
        ::close(fencePipe[0]);
        QVERIFY(!pipeReadEndClosed(fencePipe[1]));
        QCOMPARE(staleRevealCount, 0);

        // Device loss begins: pending waiter is cancelled, state is Recovering.
        presentation.onSharedGraphicsDeviceAboutToReset();
        QVERIFY(pipeReadEndClosed(fencePipe[1]));
        ::close(fencePipe[1]);

        QVERIFY(!presentation.thumbnailImportReady());
        QVERIFY(presentation.thumbnailUrlFor(revealedHandle).isEmpty());
        QVERIFY(presentation.thumbnailUrlFor(pendingHandle).isEmpty());
        QVERIFY(!presentation.importThumbnail(revealedHandle, validDescriptor(m_dmabufFd), [](const QString&) { }));

        QTest::qWait(50);
        QCOMPARE(staleRevealCount, 0);

        // Device recreated: Ready again, but device capabilities must be re-probed.
        presentation.onSharedGraphicsDeviceRecreated();
        QCOMPARE(provider->graphicsDeviceState(), DmabufTextureProvider::GraphicsDeviceState::Ready);
        QVERIFY(!presentation.thumbnailImportReady());

        provider->updateImportDevice({gpu}, [](VkPhysicalDevice) {
            return true;
        });
        QVERIFY(presentation.thumbnailImportReady());

        int freshPipe[2] = {-1, -1};
        QCOMPARE(::pipe2(freshPipe, O_CLOEXEC), 0);
        QString freshUrl;
        QVERIFY(presentation.importThumbnail(pendingHandle, validDescriptor(m_dmabufFd, freshPipe[0]),
                                             [&freshUrl](const QString& url) {
                                                 freshUrl = url;
                                             }));
        ::close(freshPipe[0]);
        QVERIFY(freshUrl.isEmpty());

        const char signalByte = 1;
        QCOMPARE(::write(freshPipe[1], &signalByte, 1), ssize_t(1));
        QTRY_VERIFY(!freshUrl.isEmpty());
        QCOMPARE(presentation.thumbnailUrlFor(pendingHandle), freshUrl);
        QCOMPARE(staleRevealCount, 0);
        ::close(freshPipe[1]);
    }

    void presentationRecoveryFailedTransitionsToPermanentFallback()
    {
        KWinSurfacePresentation presentation;
        DmabufTextureProvider* provider = presentation.textureProvider();
        QVERIFY(provider != nullptr);

        const auto gpu = reinterpret_cast<VkPhysicalDevice>(quintptr(0x2100));
        provider->updateImportDevice({gpu}, [](VkPhysicalDevice) {
            return true;
        });
        QVERIFY(presentation.thumbnailImportReady());

        const QString handle = QStringLiteral("{33333333-3333-3333-3333-333333333333}");
        int fencePipe[2] = {-1, -1};
        QCOMPARE(::pipe2(fencePipe, O_CLOEXEC), 0);
        int revealCount = 0;
        QVERIFY(presentation.importThumbnail(handle, validDescriptor(m_dmabufFd, fencePipe[0]),
                                             [&revealCount](const QString&) {
                                                 ++revealCount;
                                             }));
        ::close(fencePipe[0]);
        QVERIFY(!pipeReadEndClosed(fencePipe[1]));

        presentation.onSharedGraphicsDeviceAboutToReset();
        QVERIFY(!presentation.thumbnailImportReady());
        QVERIFY(pipeReadEndClosed(fencePipe[1]));
        ::close(fencePipe[1]);

        presentation.onSharedGraphicsDeviceRecoveryFailed();
        QCOMPARE(provider->graphicsDeviceState(), DmabufTextureProvider::GraphicsDeviceState::Failed);
        // thumbnailImportReady() returns true in Failed so callers proceed to
        // importThumbnail() and receive Refused (permanent raw-pixel fallback).
        QVERIFY(presentation.thumbnailImportReady());
        QVERIFY(!presentation.importThumbnail(handle, validDescriptor(m_dmabufFd), [](const QString&) { }));
        QVERIFY(presentation.thumbnailUrlFor(handle).isEmpty());

        // Permanent failure ignores any later Recreated notification.
        presentation.onSharedGraphicsDeviceRecreated();
        QCOMPARE(provider->graphicsDeviceState(), DmabufTextureProvider::GraphicsDeviceState::Failed);
        QVERIFY(presentation.thumbnailImportReady());
        QVERIFY(!presentation.importThumbnail(handle, validDescriptor(m_dmabufFd), [](const QString&) { }));

        QTest::qWait(50);
        QCOMPARE(revealCount, 0);
    }

    void endToEndOverlayServiceRecoversSharedDevice()
    {
        OverlayFixture f;
        QVERIFY(f.init());

        SurfaceManager* sm = f.service->surfaceManager();
        QVERIFY(sm != nullptr);
        QTRY_VERIFY(sm->sharedRhi() != nullptr);
        QCOMPARE(sm->sharedGraphicsDeviceState(), SurfaceManager::SharedGraphicsDeviceState::Ready);
        QCOMPARE(sm->sharedGraphicsDeviceGeneration(), 1u);

        DmabufTextureProvider* provider = f.presentation->textureProvider();
        QVERIFY(provider != nullptr);
        const auto gpu = reinterpret_cast<VkPhysicalDevice>(quintptr(0x2200));
        provider->updateImportDevice({gpu}, [](VkPhysicalDevice) {
            return true;
        });

        PhosphorProtocol::EmptyZoneEntry emptyZone;
        emptyZone.zoneId = QStringLiteral("{aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa}");
        emptyZone.x = 0;
        emptyZone.y = 0;
        emptyZone.width = 640;
        emptyZone.height = 720;

        const QString rawHandle = QStringLiteral("{bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb}");
        const QString revealedGpuHandle = QStringLiteral("{cccccccc-cccc-cccc-cccc-cccccccccccc}");
        const QString pendingGpuHandle = QStringLiteral("{dddddddd-dddd-dddd-dddd-dddddddddddd}");

        PhosphorProtocol::SnapAssistCandidate rawCand;
        rawCand.windowId = QStringLiteral("raw-app");
        rawCand.compositorHandle = rawHandle;
        rawCand.caption = QStringLiteral("Raw Window");

        PhosphorProtocol::SnapAssistCandidate revealedGpuCand;
        revealedGpuCand.windowId = QStringLiteral("gpu-revealed-app");
        revealedGpuCand.compositorHandle = revealedGpuHandle;
        revealedGpuCand.caption = QStringLiteral("GPU Revealed");

        PhosphorProtocol::SnapAssistCandidate pendingGpuCand;
        pendingGpuCand.windowId = QStringLiteral("gpu-pending-app");
        pendingGpuCand.compositorHandle = pendingGpuHandle;
        pendingGpuCand.caption = QStringLiteral("GPU Pending");

        f.service->showSnapAssist(f.screenId, {emptyZone}, {rawCand, revealedGpuCand, pendingGpuCand});
        QVERIFY(f.service->isSnapAssistVisible());

        const QByteArray rawPixels(4 * 4 * 4, char(0x7f));
        QVERIFY(f.service->setSnapAssistThumbnail(rawHandle, 4, 4, rawPixels));

        QCOMPARE(f.service->setWindowThumbnailDmabuf(revealedGpuHandle, validDescriptor(m_dmabufFd)),
                 DmabufThumbnailResult::Accepted);

        int pendingPipe[2] = {-1, -1};
        QCOMPARE(::pipe2(pendingPipe, O_CLOEXEC), 0);
        QCOMPARE(f.service->setWindowThumbnailDmabuf(pendingGpuHandle, validDescriptor(m_dmabufFd, pendingPipe[0])),
                 DmabufThumbnailResult::Accepted);
        ::close(pendingPipe[0]);
        QVERIFY(!pipeReadEndClosed(pendingPipe[1]));

        QVERIFY(!f.presentation->thumbnailUrlFor(revealedGpuHandle).isEmpty());

        // Fail the first recreate attempt so Recovering is observable during
        // backoff, then recreate a fresh Null QRhi on the second attempt.
        int factoryCalls = 0;
        sm->setSharedRhiFactory([&factoryCalls]() -> QRhi* {
            ++factoryCalls;
            if (factoryCalls == 1) {
                return nullptr;
            }
            QRhiNullInitParams params;
            return QRhi::create(QRhi::Null, &params);
        });

        QSignalSpy trimSpy(f.service.get(), &OverlayService::snapAssistThumbnailCacheTrimmed);
        sm->notifyGraphicsDeviceLost();

        QTRY_COMPARE(sm->sharedGraphicsDeviceState(), SurfaceManager::SharedGraphicsDeviceState::Recovering);
        QCOMPARE(provider->graphicsDeviceState(), DmabufTextureProvider::GraphicsDeviceState::Recovering);
        QVERIFY(pipeReadEndClosed(pendingPipe[1]));
        ::close(pendingPipe[1]);
        QVERIFY(trimSpy.count() >= 1);
        QVERIFY(f.presentation->thumbnailUrlFor(revealedGpuHandle).isEmpty());
        QCOMPARE(f.service->setWindowThumbnailDmabuf(revealedGpuHandle, validDescriptor(m_dmabufFd)),
                 DmabufThumbnailResult::NotReady);

        // Wait for the second attempt to recreate the shared QRhi.
        QTRY_COMPARE_WITH_TIMEOUT(sm->sharedGraphicsDeviceState(), SurfaceManager::SharedGraphicsDeviceState::Ready,
                                  3000);
        QCOMPARE(sm->sharedGraphicsDeviceGeneration(), 2u);
        QCOMPARE(provider->graphicsDeviceState(), DmabufTextureProvider::GraphicsDeviceState::Ready);

        // Before re-probing the new device, dma-buf returns NotReady.
        QCOMPARE(f.service->setWindowThumbnailDmabuf(revealedGpuHandle, validDescriptor(m_dmabufFd)),
                 DmabufThumbnailResult::NotReady);

        // Re-probe the recreated device and confirm fresh dma-buf import works.
        provider->updateImportDevice({gpu}, [](VkPhysicalDevice) {
            return true;
        });
        QCOMPARE(f.service->setWindowThumbnailDmabuf(revealedGpuHandle, validDescriptor(m_dmabufFd)),
                 DmabufThumbnailResult::Accepted);
        QVERIFY(!f.presentation->thumbnailUrlFor(revealedGpuHandle).isEmpty());

        // Verify raw-pixel thumbnail survived the reset in the Snap Assist slot.
        QQuickWindow* snapWindow = nullptr;
        for (QWindow* w : QGuiApplication::topLevelWindows()) {
            if (auto* qw = qobject_cast<QQuickWindow*>(w); qw && findSnapAssistSlot(qw->contentItem())) {
                snapWindow = qw;
                break;
            }
        }
        QVERIFY(snapWindow != nullptr);
        QQuickItem* slot = findSnapAssistSlot(snapWindow->contentItem());
        QVERIFY(slot != nullptr);
        const QVariantMap thumbs = slot->property("thumbnails").toMap();
        QVERIFY(thumbs.value(rawHandle).toString().startsWith(
            QStringLiteral("image://%1/").arg(QLatin1String(SnapAssistThumbnailProvider::ProviderId))));
        QVERIFY(thumbs.value(revealedGpuHandle)
                    .toString()
                    .startsWith(QStringLiteral("image://%1/").arg(QLatin1String(DmabufTextureProvider::ProviderId))));
        QVERIFY(!thumbs.contains(pendingGpuHandle));
    }

    void endToEndOverlayServiceRecoveryFailureFallsBackPermanently()
    {
        OverlayFixture f;
        QVERIFY(f.init());

        SurfaceManager* sm = f.service->surfaceManager();
        QVERIFY(sm != nullptr);
        QTRY_VERIFY(sm->sharedRhi() != nullptr);

        DmabufTextureProvider* provider = f.presentation->textureProvider();
        QVERIFY(provider != nullptr);
        const auto gpu = reinterpret_cast<VkPhysicalDevice>(quintptr(0x2300));
        provider->updateImportDevice({gpu}, [](VkPhysicalDevice) {
            return true;
        });

        const QString handle = QStringLiteral("{eeeeeeee-eeee-eeee-eeee-eeeeeeeeeeee}");
        int pendingPipe[2] = {-1, -1};
        QCOMPARE(::pipe2(pendingPipe, O_CLOEXEC), 0);
        QCOMPARE(f.service->setWindowThumbnailDmabuf(handle, validDescriptor(m_dmabufFd, pendingPipe[0])),
                 DmabufThumbnailResult::Accepted);
        ::close(pendingPipe[0]);
        QVERIFY(!pipeReadEndClosed(pendingPipe[1]));

        sm->setSharedRhiFactory([]() -> QRhi* {
            return nullptr;
        });
        sm->notifyGraphicsDeviceLost();

        QTRY_COMPARE_WITH_TIMEOUT(sm->sharedGraphicsDeviceState(), SurfaceManager::SharedGraphicsDeviceState::Failed,
                                  5000);
        QVERIFY(pipeReadEndClosed(pendingPipe[1]));
        ::close(pendingPipe[1]);

        QCOMPARE(provider->graphicsDeviceState(), DmabufTextureProvider::GraphicsDeviceState::Failed);
        QVERIFY(f.presentation->thumbnailImportReady());
        QCOMPARE(f.service->setWindowThumbnailDmabuf(handle, validDescriptor(m_dmabufFd)),
                 DmabufThumbnailResult::Refused);

        // Raw-pixel fallback remains operational after permanent GPU failure.
        const QByteArray rawPixels(4 * 4 * 4, char(0x33));
        QVERIFY(f.service->setSnapAssistThumbnail(handle, 4, 4, rawPixels));
    }

private:
    int m_dmabufFd = -1;
};

int main(int argc, char** argv)
{
    // Shared QRhi recovery requires the basic render loop and the Null RHI
    // backend so tests run deterministically on CPU with no GPU.
    qunsetenv("PHOSPHOR_DMABUF_THUMBNAILS");
    qputenv("QSG_RENDER_LOOP", "basic");
    qputenv("QT_QUICK_BACKEND", "rhi");
    qputenv("QSG_RHI_BACKEND", "null");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Null);
    QGuiApplication app(argc, argv);
    TestKWinSurfacePresentation test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_kwin_surface_presentation.moc"
