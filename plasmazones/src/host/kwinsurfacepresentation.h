// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/engineruntimenamespace.h"
#include <PhosphorEngineRuntime/ISurfacePresentationHost.h>

#include <QList>
#include <QMetaObject>
#include <QObject>
#include <QPointer>

#include <atomic>
#include <memory>

namespace PlasmaZones {

class DmabufFenceWaiter;
class DmabufTextureProvider;

/**
 * ISurfacePresentationHost for plasmazonesd: overlays through Qt's Wayland
 * platform plugin on the Vulkan instance main() made
 * (daemon/rendering/vulkansupport.h), and the KWin effect's window thumbnails
 * imported from dma-bufs on the GPU (PHOSPHOR_DMABUF_THUMBNAILS, on unless
 * set to 0).
 */
class KWinSurfacePresentation : public QObject, public ISurfacePresentationHost
{
    Q_OBJECT

public:
    KWinSurfacePresentation();
    ~KWinSurfacePresentation() override;

    RenderBackend renderBackend() const override;
    void configureQmlEngine(QQmlEngine& engine) override;
    bool thumbnailImportReady() override;
    bool importThumbnail(const QString& compositorHandle, const DmabufThumbnailDesc& desc,
                         RevealThumbnail reveal) override;
    QString thumbnailUrlFor(const QString& compositorHandle) const override;
    void clearThumbnails() override;
    void onSharedGraphicsDeviceAboutToReset() override;
    void onSharedGraphicsDeviceRecreated() override;
    void onSharedGraphicsDeviceRecoveryFailed() override;

    /// Borrowed pointer to the active dma-buf texture provider, or nullptr
    /// after the owning QML engine destroys the provider.
    DmabufTextureProvider* textureProvider() const;

private:
    enum class DeviceRecoveryState : quint8 {
        Ready,
        Recovering,
        Failed,
    };

    /// Let @p provider find the devices of the overlay windows again.
    static void updateImportDevice(DmabufTextureProvider& provider);
    void cancelActiveWaiters();

    // The provider is built eagerly so the borrowed pointer is non-null from
    // construction on; configureQmlEngine hands ownership to the QML engine
    // (QQmlEngine::addImageProvider takes it) and the provider's destroyed
    // signal nulls the borrowed pointer synchronously when the engine deletes
    // it, so no late import reaches a dead provider.
    std::unique_ptr<DmabufTextureProvider> m_providerOwned;
    std::atomic<DmabufTextureProvider*> m_provider{nullptr};
    QMetaObject::Connection m_providerDestroyConnection;
    DeviceRecoveryState m_deviceRecoveryState = DeviceRecoveryState::Ready;
    quint64 m_deviceResetEpoch = 0;
    QList<QPointer<DmabufFenceWaiter>> m_activeWaiters;
};

} // namespace PlasmaZones
