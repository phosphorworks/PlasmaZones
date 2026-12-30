// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/engineruntimenamespace.h"

#include <PhosphorEngineRuntime/DmabufThumbnail.h>

#include <PhosphorProtocol/ServiceConstants.h>

#include <QByteArray>
#include <QCache>
#include <QList>
#include <QMutex>
#include <QQuickImageProvider>
#include <QSet>
#include <QString>

#include <QVulkanInstance>

#include <functional>
#include <memory>
#include <optional>

class QQuickWindow;

namespace PlasmaZones {

/**
 * @brief Texture-type QML image provider that imports DMA-BUF window thumbnails
 *        as GPU textures — the zero-copy counterpart to the QImage-based
 *        SnapAssistThumbnailProvider.
 *
 * General window-thumbnail transport: not tied to any one feature. Snap-assist
 * is the current (only) consumer, but the import path is reusable by future
 * preview features (e.g. a window-scroll/overview strip).
 *
 * A producer (the kwin-effect today) exports each rendered thumbnail as a
 * dma-buf and hands the fd to the daemon via @c setWindowThumbnailDmabuf.
 * @ref insert stores the descriptor (taking ownership of a @c dup of the fd)
 * keyed by compositor handle and returns a QML URL under
 * @c image://plasmazones-dmabuf-thumbnail/. When QML loads that URL,
 * @ref requestTexture hands back a QQuickTextureFactory whose @c createTexture
 * (on the render thread) imports the dma-buf into a Vulkan image and exposes
 * that image itself as a QSGTexture. There is no copy, no read-back and no
 * re-upload.
 *
 * RHI backend: Vulkan, the daemon's only one. The import needs
 * VK_KHR_external_memory_fd, VK_EXT_external_memory_dma_buf and
 * VK_EXT_image_drm_format_modifier on the device (@ref deviceCanImport).
 * @ref insert refuses a buffer that @ref canImport rejects (an unsupported
 * fourcc, or an implicit modifier, whose layout is private to the producer's
 * driver), so the producer gets accepted=false. The producer tries dma-buf
 * once more, and a second refusal in a row switches it to raw pixels. It
 * also refuses every buffer when the devices that the overlay windows render
 * on cannot run the import, and until those devices are known
 * (@ref updateImportDevice). While those devices are not known, the reply
 * also says notReady=true (@ref importDeviceKnown), so the producer sends raw
 * pixels for that buffer only and does not count the refusal. Any later
 * import failure yields no texture. NOTE that later failure is
 * NOT communicated back to the producer: the D-Bus reply (accepted=true) was
 * sent when the descriptor was STORED, long before the render-thread import
 * runs, so the producer will not re-capture. The QML consumer must therefore
 * degrade a failed load to its icon fallback (the snap-assist card gates on
 * Image.status for exactly this).
 *
 * Thread-safety: @ref insert, @ref updateImportDevice, @ref markRevealed and
 * @ref clear run on the GUI thread, where the D-Bus slots run.
 * @ref requestTexture runs on Qt's image-loader thread.
 * @ref urlFor is read from the GUI thread. All access to the pending store
 * goes through @ref m_mutex. The actual GPU import happens later, on the
 * scene-graph render thread, inside the returned factory.
 */
class DmabufTextureProvider : public QQuickImageProvider
{
public:
    /// Shared graphics device recovery state.
    enum class GraphicsDeviceState : quint8 {
        Ready,
        Recovering,
        Failed,
    };

    /// QML provider id — the host segment of @c image://<id>/...
    static constexpr const char* ProviderId = "plasmazones-dmabuf-thumbnail";

    DmabufTextureProvider();
    ~DmabufTextureProvider() override;

    /// Drop pending descriptors, clear cached Vulkan device capabilities and
    /// proc addresses, and reject imports while the shared graphics device
    /// resets. GUI thread only.
    void onGraphicsDeviceAboutToReset();

    /// Re-enable capability probing and imports after the shared graphics
    /// device is recreated. A provider in @ref GraphicsDeviceState::Failed
    /// stays failed. GUI thread only.
    void onGraphicsDeviceRecreated();

    /// Permanently disable dma-buf imports and clear all Vulkan caches after
    /// shared graphics device recovery fails. GUI thread only.
    void onGraphicsDeviceRecoveryFailed();

    /// Current shared graphics device recovery state. Thread-safe.
    GraphicsDeviceState graphicsDeviceState() const;

    /// Monotonic reset epoch incremented on each device reset or recovery
    /// transition. Thread-safe.
    quint64 graphicsDeviceEpoch() const;

    /**
     * @brief Store the dma-buf descriptor for @p compositorHandle and return its
     *        QML URL.
     *
     * The URL embeds a monotonic generation counter purely as a cache-buster so
     * QML's QQuickPixmap cache re-fetches when a fresh buffer arrives; it is NOT
     * a version selector. The store is keyed by handle, so @ref requestTexture
     * always serves the latest buffer for a handle regardless of the generation
     * in the requested URL (latest-wins — matching SnapAssistThumbnailProvider).
     *
     * Takes ownership of a @c dup of @c desc.fd; any previous descriptor for the
     * same handle is closed and replaced. Returns an empty string when the fd is
     * invalid, the handle is empty/unusable as a key, @ref canImport rejects the
     * buffer, or the store refuses the entry.
     */
    QString insert(const QString& compositorHandle, const DmabufThumbnailDesc& desc);

    /**
     * @brief Whether the render-thread import can read @p desc at all: a
     *        supported 32-bit RGB fourcc and an explicit DRM modifier.
     *
     * An implicit modifier (DRM_FORMAT_MOD_INVALID) means a layout private to
     * the producer's driver, often tiled, that the Vulkan import cannot learn.
     * Importing it as LINEAR draws a tiled buffer as stripes. @ref insert
     * refuses such a buffer, so the D-Bus reply says accepted=false and the
     * producer falls back to raw pixels, instead of the late import failing
     * where the producer never hears of it.
     */
    static bool canImport(const DmabufThumbnailDesc& desc);

    /**
     * @brief Whether a device with @p deviceExtensions can run the import.
     *
     * The device needs VK_KHR_external_memory_fd, VK_EXT_external_memory_dma_buf
     * and VK_EXT_image_drm_format_modifier. The import creates its image with
     * VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT, which is valid only with the
     * modifier extension enabled. Qt enables the requested extensions that the
     * device supports, so a supported extension is an enabled one.
     */
    static bool deviceCanImport(const QList<QByteArray>& deviceExtensions);

    /// Whether one physical device can run the import (@ref deviceCanImport
    /// over its extensions).
    using DeviceCheck = std::function<bool(VkPhysicalDevice)>;

    /// Resolves vkGetMemoryFdPropertiesKHR for one logical Vulkan device.
    using MemoryFdPropertiesResolver = std::function<PFN_vkGetMemoryFdPropertiesKHR(VkDevice)>;

    /// Cached wrapper around @p check per physical device. Cleared by
    /// @ref clearVulkanCaches on device reset. Thread-safe.
    static bool cachedDeviceCanImportFor(VkPhysicalDevice physDev, const DeviceCheck& check);

    /// Cached wrapper around @p resolve per logical VkDevice. Cleared by
    /// @ref clearVulkanCaches on device reset so a recreated VkDevice at the
    /// same handle address never inherits a stale function pointer. Thread-safe.
    static PFN_vkGetMemoryFdPropertiesKHR cachedMemoryFdPropertiesFn(VkDevice device,
                                                                     const MemoryFdPropertiesResolver& resolve);

    /// Clear process-wide Vulkan capability and device proc-address caches.
    /// Thread-safe.
    static void clearVulkanCaches();

    /**
     * @brief Whether the devices that the overlay windows render on can run
     *        the import.
     *
     * @p renderDevices are the physical devices of the windows, and
     * @p canImport answers for each. Only those devices count.
     * Another device of the instance, such as a software rasterizer that no
     * window uses, does not. Returns std::nullopt when no window has a device
     * yet, because then the answer is not known.
     */
    static std::optional<bool> renderDevicesCanImport(const QList<VkPhysicalDevice>& renderDevices,
                                                      const DeviceCheck& canImport);

    /**
     * @brief Find the devices that the overlay windows render on, and let
     *        @ref insert store buffers when they can import.
     *
     * Each Vulkan QQuickWindow of the process records its physical device on
     * the thread that renders it, when its scene graph starts
     * (@ref eventFilter). This call reads those records, so the GUI thread
     * never reads the render state of a window. With the shared graphics
     * device, all of them are one device. The overload below decides. GUI
     * thread only.
     */
    void updateImportDevice(QVulkanInstance* instance);

    /**
     * @brief Decide the import from the devices of the windows.
     *
     * @p renderDevices are the devices that the windows render on, and
     * @p canImport answers for each (@ref renderDevicesCanImport). The answer
     * is found again only when the set of devices changes. An empty set keeps
     * the last answer, because a window whose scene graph stopped no longer
     * names a device. Until the first set, @ref importDeviceKnown is false and
     * @ref insert refuses every buffer. GUI thread only.
     */
    void updateImportDevice(const QList<VkPhysicalDevice>& renderDevices, const DeviceCheck& canImport);

    /// Whether @ref updateImportDevice has found the devices of the windows.
    /// Until then a refusal of @ref insert says nothing about the buffer. GUI
    /// thread only.
    bool importDeviceKnown() const;

    /// Let @ref insert store buffers, or refuse every buffer when @p available
    /// is false. @ref updateImportDevice sets it. Until then every buffer is
    /// refused.
    void setModifierImportAvailable(bool available);

    /**
     * @brief Mark @p compositorHandle's stored descriptor as revealed.
     *
     * Called by the consumer once the producer's render-completion fence has
     * signaled (or on the fence-less defensive paths, immediately). Until
     * then @ref urlFor and @ref requestTexture withhold the entry, so a
     * warm-cache re-attach can never hand QML a buffer whose render may
     * still be in flight.
     *
     * @p url must be the URL @ref insert returned for the generation whose
     * fence signaled: the store is latest-wins per handle, and a reveal is
     * applied only when the stored entry still IS that generation —
     * otherwise an older generation's late fence would reveal a newer,
     * still-rendering buffer.
     */
    void markRevealed(const QString& compositorHandle, const QString& url);

    /**
     * @brief Look up the current QML URL for @p compositorHandle without
     *        inserting. Returns an empty string when the handle has no stored
     *        descriptor, or its reveal fence has not signaled yet. Used by
     *        showSnapAssist's warm-cache pass so a dma-buf thumbnail survives
     *        a re-show exactly like a raw-pixel one — without this, the
     *        producer's recently-posted dedup skip plus the missing warm URL
     *        stranded every dma-buf candidate on its icon from the second
     *        show onward.
     */
    QString urlFor(const QString& compositorHandle) const;

    QQuickTextureFactory* requestTexture(const QString& id, QSize* size, const QSize& requestedSize) override;

    /// Drop every stored descriptor, closing their dup'd fds. Mirrors
    /// SnapAssistThumbnailProvider::clear so the idle-grace trim reclaims both
    /// providers together.
    void clear();

    /// Watches each QQuickWindow that the process creates, so that the window
    /// records its physical device when its scene graph starts.
    bool eventFilter(QObject* watched, QEvent* event) override;

    /// True when the provider watches @p window for its device: a window
    /// that had its surface before the provider existed, or one created
    /// after it. For tests.
    bool watchesWindow(const QQuickWindow* window) const;

private:
    struct DeviceState;
    struct WindowDevices;
    class TextureFactory;

    void watchWindow(QQuickWindow* window);

    /// Store entry: the owned descriptor plus its last-issued URL. Owns the
    /// dup'd fd (closed in the destructor, which QCache invokes on
    /// replacement, LRU eviction and clear()). The reveal latch lives in the
    /// separate @ref m_revealed set, NOT here: QCache::object() promotes the
    /// entry to MRU as a side effect, and gating the reveal test on an
    /// object() lookup let a permanently-unrevealed entry (fence timeout) be
    /// re-promoted by every warm-cache miss — pinning its fd and its LRU
    /// slot until the idle-grace clear.
    struct PendingEntry
    {
        DmabufThumbnailDesc desc;
        QString url;
        PendingEntry() = default;
        PendingEntry(const PendingEntry&) = delete;
        PendingEntry& operator=(const PendingEntry&) = delete;
        ~PendingEntry();
    };

    mutable QMutex m_mutex;
    /// Keyed by normalized (unbraced) handle. Bounded by the same shared
    /// entry budget as the pixel provider's cache: each entry pins a dup'd
    /// dma-buf fd AND (transitively) the producer's GPU buffer, so an
    /// unbounded map would accumulate one of each per distinct handle
    /// between idle-grace trims — in an active session the trim timer is
    /// restarted on every re-show, so "between trims" can be the whole
    /// session. LRU eviction (QCache promotes on requestTexture/urlFor
    /// access) reclaims the oldest entries; the idle-grace clear() remains
    /// the end-of-use reclaim for the remainder.
    QCache<QString, PendingEntry> m_pending{PhosphorProtocol::Service::SnapAssistThumbnailCacheCapacity};
    /// Handles whose render-completion fence has signaled (or whose reveal
    /// was forced by a fence-less defensive path). Checked WITHOUT touching
    /// the cache so an un-revealed handle never promotes its entry; pruned
    /// on re-insert (new generation = un-revealed again) and on clear().
    /// May transiently name evicted entries; urlFor/requestTexture also
    /// require the entry itself, so a stale set member is inert.
    QSet<QString> m_revealed;
    quint32 m_generation = 0;
    /// See @ref setModifierImportAvailable. GUI thread only, as @ref insert.
    bool m_modifierImportAvailable = false;
    /// The devices that @ref updateImportDevice last decided on, sorted and
    /// each once. Empty until the first decision. GUI thread only.
    QList<VkPhysicalDevice> m_decidedDevices;
    /// Shared graphics device recovery state and reset epoch. Held by
    /// TextureFactory instances and scene-graph signal connections so in-flight
    /// imports observe resets without dereferencing a destroyed provider.
    std::shared_ptr<DeviceState> m_deviceState;
    /// The physical device of each watched window, written on the thread
    /// that renders it. The connection lambdas hold a reference, so an
    /// emission already running when the provider is destroyed still writes
    /// to live memory. The provider is the context of each connection, so no
    /// later emission reaches the records.
    std::shared_ptr<WindowDevices> m_windowDevices;
    /// The windows that @ref watchWindow connected. GUI thread only.
    QSet<QQuickWindow*> m_watchedWindows;
};

} // namespace PlasmaZones
