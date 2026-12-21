// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dmabuftextureprovider.h"

#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorEngineRuntime/ThumbnailUrl.h>
#include <PhosphorProtocol/ServiceConstants.h>

#include <rhi/qrhi.h>

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QHash>
#include <QPlatformSurfaceEvent>
#include <QQuickWindow>
#include <QWindow>
#include <QSGRendererInterface>
#include <QSGTexture>
#include <QVulkanDeviceFunctions>
#include <QVulkanFunctions>
#include <QVulkanInstance>

#include <vulkan/vulkan.h>

#include <algorithm>
#include <functional>
#include <unistd.h>

// The dma-buf import's per-thumbnail timings (PHOSPHOR_THUMBNAIL_TRACE).
// Its cost is the lazy import below, not a cache insert. The raw-pixel cache
// is the engine runtime's and traces under phosphor.engineruntime.snapassist.trace.
Q_LOGGING_CATEGORY(lcDmabufThumbnailTrace, "plasmazones.daemon.dmabufthumbnail.trace", QtInfoMsg)

namespace PlasmaZones {

namespace {

// ── DRM FourCC + modifier constants ─────────────────────────────────────────
// Defined locally to avoid a libdrm build dependency for four format codes.
constexpr uint32_t drmFourcc(char a, char b, char c, char d)
{
    return static_cast<uint32_t>(a) | (static_cast<uint32_t>(b) << 8) | (static_cast<uint32_t>(c) << 16)
        | (static_cast<uint32_t>(d) << 24);
}
constexpr uint32_t DrmFormatARGB8888 = drmFourcc('A', 'R', '2', '4');
constexpr uint32_t DrmFormatABGR8888 = drmFourcc('A', 'B', '2', '4');
constexpr uint32_t DrmFormatXRGB8888 = drmFourcc('X', 'R', '2', '4');
constexpr uint32_t DrmFormatXBGR8888 = drmFourcc('X', 'B', '2', '4');
// DrmFormatModInvalid comes from the runtime's <PhosphorEngineRuntime/DmabufThumbnail.h>.

struct FormatMapping
{
    VkFormat vkFormat = VK_FORMAT_UNDEFINED;
    QRhiTexture::Format rhiFormat = QRhiTexture::RGBA8;
    bool hasAlpha = true;
    bool ok = false;
};

// For the X-variants the fourth byte is UNDEFINED producer memory: the
// import samples the buffer as-is, and only the hasAlphaChannel()==false
// report (which makes the scene graph pick an opaque material) keeps it
// invisible. Any future consumer that BLENDS these textures (Image with
// opacity < 1, a ShaderEffect sampling the provider) would read that byte as
// alpha and get arbitrary transparency — such a consumer must force alpha
// to 1 itself, or the import must grow a fix-up pass that does so.
FormatMapping mapDrmFormat(uint32_t fourcc)
{
    switch (fourcc) {
    case DrmFormatABGR8888:
        return {VK_FORMAT_R8G8B8A8_UNORM, QRhiTexture::RGBA8, true, true};
    case DrmFormatXBGR8888:
        return {VK_FORMAT_R8G8B8A8_UNORM, QRhiTexture::RGBA8, false, true};
    case DrmFormatARGB8888:
        return {VK_FORMAT_B8G8R8A8_UNORM, QRhiTexture::BGRA8, true, true};
    case DrmFormatXRGB8888:
        return {VK_FORMAT_B8G8R8A8_UNORM, QRhiTexture::BGRA8, false, true};
    default:
        return {};
    }
}

// ── Imported Vulkan resources, owned by the QSGTexture below ─────────────────
struct ImportedImage
{
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    QVulkanDeviceFunctions* df = nullptr;
    bool valid() const
    {
        return image != VK_NULL_HANDLE && memory != VK_NULL_HANDLE;
    }
};

/// The extension names that @p physDev supports.
QList<QByteArray> deviceExtensionNames(QVulkanInstance* inst, VkPhysicalDevice physDev)
{
    QList<QByteArray> names;
    if (!inst || physDev == VK_NULL_HANDLE) {
        return names;
    }
    QVulkanFunctions* f = inst->functions();
    uint32_t count = 0;
    if (f->vkEnumerateDeviceExtensionProperties(physDev, nullptr, &count, nullptr) != VK_SUCCESS || count == 0) {
        return names;
    }
    QList<VkExtensionProperties> properties(count);
    if (f->vkEnumerateDeviceExtensionProperties(physDev, nullptr, &count, properties.data()) != VK_SUCCESS) {
        return names;
    }
    names.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        names.append(QByteArray(properties.at(i).extensionName));
    }
    return names;
}

/// Whether @p physDev can run the import, asked once per physical device.
/// The GUI thread asks it for the device of the overlay windows before the
/// D-Bus reply admits a buffer (DmabufTextureProvider::updateImportDevice).
/// The render thread asks it again before each import, the last guard before
/// a vkCreateImage that would be invalid without the modifier extension. Both
/// read the one cached answer. The cache key is the device only, because the
/// process has one Vulkan instance (the one that main() makes).
bool cachedDeviceCanImport(QVulkanInstance* inst, VkPhysicalDevice physDev)
{
    if (!inst || physDev == VK_NULL_HANDLE) {
        return false;
    }
    static QMutex mutex;
    static QHash<VkPhysicalDevice, bool> cache;
    QMutexLocker lock(&mutex);
    auto it = cache.constFind(physDev);
    if (it == cache.constEnd()) {
        it = cache.insert(physDev, DmabufTextureProvider::deviceCanImport(deviceExtensionNames(inst, physDev)));
    }
    return it.value();
}

/// The physical device that @p window renders on, or VK_NULL_HANDLE. Render
/// thread of @p window only, where its scene graph state is stable.
VkPhysicalDevice renderThreadPhysicalDevice(QQuickWindow* window)
{
    QSGRendererInterface* rif = window->rendererInterface();
    if (!rif || rif->graphicsApi() != QSGRendererInterface::Vulkan) {
        return VK_NULL_HANDLE;
    }
    auto* physDevPtr =
        static_cast<VkPhysicalDevice*>(rif->getResource(window, QSGRendererInterface::PhysicalDeviceResource));
    return physDevPtr ? *physDevPtr : VK_NULL_HANDLE;
}

/// Resolve vkGetMemoryFdPropertiesKHR once per VkDevice. requestTexture can
/// run on a different render thread per QQuickWindow, so the tiny cache is
/// mutex-guarded; the device outlives every import made against it.
PFN_vkGetMemoryFdPropertiesKHR memoryFdPropertiesFn(VkDevice device, QVulkanInstance* inst)
{
    static QMutex mutex;
    static QHash<VkDevice, PFN_vkGetMemoryFdPropertiesKHR> cache;
    QMutexLocker lock(&mutex);
    auto it = cache.constFind(device);
    if (it != cache.constEnd()) {
        return it.value();
    }
    auto getDeviceProcAddr =
        reinterpret_cast<PFN_vkGetDeviceProcAddr>(inst->getInstanceProcAddr("vkGetDeviceProcAddr"));
    if (!getDeviceProcAddr) {
        qCWarning(lcOverlay) << "dmabuf import: vkGetDeviceProcAddr unavailable from the Vulkan instance";
        return nullptr;
    }
    auto fn = reinterpret_cast<PFN_vkGetMemoryFdPropertiesKHR>(getDeviceProcAddr(device, "vkGetMemoryFdPropertiesKHR"));
    if (!fn) {
        qCWarning(lcOverlay) << "dmabuf import: vkGetMemoryFdPropertiesKHR unavailable (no VK_KHR_external_memory_fd)";
        return nullptr;
    }
    cache.insert(device, fn);
    return fn;
}

/// Import a single-plane dma-buf into a VkImage + bound (imported) device
/// memory. @p desc.fd is BORROWED for the call on every path: an internal
/// @c dup is made under the hood — vkAllocateMemory consumes the dup on
/// success, the failure paths close (or vkFreeMemory-release) it — and
/// @c desc.fd itself is never taken, so the caller retains ownership and
/// must close its own fd regardless of the outcome (DmabufTextureFactory's
/// destructor does exactly that). The returned ImportedImage is owned by the
/// caller (destroy via destroyImported).
ImportedImage importDmabuf(VkDevice device, VkPhysicalDevice physDev, QVulkanInstance* inst,
                           const DmabufThumbnailDesc& desc, VkFormat format)
{
    ImportedImage out;
    if (device == VK_NULL_HANDLE || !inst) {
        qCWarning(lcOverlay) << "dmabuf import: no Vulkan device/instance available";
        return out;
    }
    QVulkanDeviceFunctions* df = inst->deviceFunctions(device);
    if (!df) {
        qCWarning(lcOverlay) << "dmabuf import: QVulkanInstance::deviceFunctions returned null";
        return out;
    }
    // vkGetMemoryFdPropertiesKHR is a VK_KHR_external_memory_fd device function
    // not surfaced by QVulkanDeviceFunctions — resolved (and cached per device)
    // manually.
    auto pGetMemoryFdProperties = memoryFdPropertiesFn(device, inst);
    if (!pGetMemoryFdProperties) {
        return out;
    }

    // The layout always comes from the explicit modifier and the plane
    // layout below. insert() admits only buffers with an explicit modifier
    // (canImport): an implicit one (DRM_FORMAT_MOD_INVALID) means a
    // driver-private layout that no import API can learn. radeonsi exports
    // its tiled GL textures that way, and an import as LINEAR draws them as
    // stripes. Such a buffer is refused at the D-Bus reply, so the producer
    // sends raw pixels instead.
    VkSubresourceLayout planeLayout{};
    planeLayout.offset = desc.offset;
    planeLayout.rowPitch = desc.stride;

    VkImageDrmFormatModifierExplicitCreateInfoEXT modifierInfo{};
    modifierInfo.sType = VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT;
    modifierInfo.drmFormatModifier = desc.modifier;
    modifierInfo.drmFormatModifierPlaneCount = 1;
    modifierInfo.pPlaneLayouts = &planeLayout;

    VkExternalMemoryImageCreateInfo externalInfo{};
    externalInfo.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
    externalInfo.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
    externalInfo.pNext = &modifierInfo;

    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.pNext = &externalInfo;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = format;
    imageInfo.extent = {static_cast<uint32_t>(desc.width), static_cast<uint32_t>(desc.height), 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
    // SAMPLED is what the scene graph needs: the imported image IS the
    // displayed texture (DmabufQsgTexture samples it directly; the producer
    // never writes the buffer again once exported). TRANSFER_SRC is kept so
    // a CPU-side consumer added later (grabToImage, a debugging readback)
    // can copy out of it without recreating the import with new usage.
    imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    // initialLayout is UNDEFINED, yet createFrom() (below) declares the image's
    // current layout to the RHI as SHADER_READ_ONLY_OPTIMAL — deliberately, not
    // UNDEFINED. QRhi issues a layout transition before sampling, and a
    // transition *from* UNDEFINED may discard contents, which would lose the
    // imported thumbnail; declaring a defined source layout keeps that
    // transition content-preserving. Strict cross-driver correctness would
    // additionally acquire the image from VK_QUEUE_FAMILY_FOREIGN_EXT (the
    // producer's queue) with an ownership + layout barrier. That foreign-queue
    // acquire is omitted here as a documented portability constraint: it is
    // validated against the NVIDIA proprietary stack, which samples correctly
    // without it.
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkImage image = VK_NULL_HANDLE;
    if (df->vkCreateImage(device, &imageInfo, nullptr, &image) != VK_SUCCESS) {
        // No support probe (vkGetPhysicalDeviceImageFormatProperties2 with
        // VkPhysicalDeviceImageDrmFormatModifierInfoEXT) precedes this call:
        // the create failure IS the intended support probe for an unsupported
        // (format, modifier, usage) triple — log enough to diagnose which one.
        qCWarning(lcOverlay) << "dmabuf import: vkCreateImage failed (format" << int(format) << "modifier 0x"
                             << QString::number(desc.modifier, 16) << ")";
        return out;
    }

    VkMemoryFdPropertiesKHR fdProps{};
    fdProps.sType = VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR;
    if (pGetMemoryFdProperties(device, VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, desc.fd, &fdProps)
        != VK_SUCCESS) {
        qCWarning(lcOverlay) << "dmabuf import: vkGetMemoryFdPropertiesKHR failed";
        df->vkDestroyImage(device, image, nullptr);
        return out;
    }

    VkMemoryRequirements memReq{};
    df->vkGetImageMemoryRequirements(device, image, &memReq);
    const uint32_t typeBits = memReq.memoryTypeBits & fdProps.memoryTypeBits;
    if (typeBits == 0) {
        qCWarning(lcOverlay) << "dmabuf import: no compatible memory type";
        df->vkDestroyImage(device, image, nullptr);
        return out;
    }
    // Prefer a DEVICE_LOCAL memory type; a host-visible/uncached type is
    // still functionally correct but makes every sample of the thumbnail
    // crawl on some drivers. Fall back to the lowest set bit when no
    // device-local type is importable. The caller checked physDev, so it is
    // never null here.
    uint32_t memoryTypeIndex = UINT32_MAX;
    {
        VkPhysicalDeviceMemoryProperties memProps{};
        inst->functions()->vkGetPhysicalDeviceMemoryProperties(physDev, &memProps);
        for (uint32_t i = 0; i < memProps.memoryTypeCount && i < 32; ++i) {
            if ((typeBits & (1u << i))
                && (memProps.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
                memoryTypeIndex = i;
                break;
            }
        }
    }
    if (memoryTypeIndex == UINT32_MAX) {
        for (uint32_t i = 0; i < 32; ++i) {
            if (typeBits & (1u << i)) {
                memoryTypeIndex = i;
                break;
            }
        }
    }

    // vkAllocateMemory consumes the fd on success; dup so our caller's fd
    // lifetime is independent of the allocation outcome.
    const int importFd = ::dup(desc.fd);
    if (importFd < 0) {
        // The likeliest cause is fd exhaustion — exactly the condition an
        // operator needs to see, since its user-visible face is a silent
        // icon fallback.
        qCWarning(lcOverlay) << "dmabuf import: dup() of the dma-buf fd failed (fd exhaustion?)";
        df->vkDestroyImage(device, image, nullptr);
        return out;
    }

    VkImportMemoryFdInfoKHR importInfo{};
    importInfo.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR;
    importInfo.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
    importInfo.fd = importFd;

    VkMemoryDedicatedAllocateInfo dedicatedInfo{};
    dedicatedInfo.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
    dedicatedInfo.image = image;
    dedicatedInfo.pNext = &importInfo;

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.pNext = &dedicatedInfo;
    allocInfo.allocationSize = memReq.size;
    allocInfo.memoryTypeIndex = memoryTypeIndex;

    VkDeviceMemory memory = VK_NULL_HANDLE;
    if (df->vkAllocateMemory(device, &allocInfo, nullptr, &memory) != VK_SUCCESS) {
        qCWarning(lcOverlay) << "dmabuf import: vkAllocateMemory failed";
        ::close(importFd); // allocation failed → Vulkan did not take the fd
        df->vkDestroyImage(device, image, nullptr);
        return out;
    }
    if (df->vkBindImageMemory(device, image, memory, 0) != VK_SUCCESS) {
        qCWarning(lcOverlay) << "dmabuf import: vkBindImageMemory failed";
        df->vkFreeMemory(device, memory, nullptr); // also releases the consumed fd
        df->vkDestroyImage(device, image, nullptr);
        return out;
    }

    out.image = image;
    out.memory = memory;
    out.device = device;
    out.df = df;
    return out;
}

// ── Custom QSGTexture owning the imported Vulkan image + RHI wrapper ─────────
// Owning the resources here (rather than via createTextureFromRhiTexture) gives
// deterministic lifetime: Qt destroys the QSGTexture on the render thread when
// the scene no longer references it, and our dtor frees the QRhiTexture, VkImage
// and imported memory on that same (correct) thread.
class DmabufQsgTexture : public QSGTexture
{
public:
    // @p texture wraps the imported dma-buf and is sampled directly. The
    // producer renders each thumbnail into its own buffer and drops its
    // handle right after the export, so this import is the buffer's only
    // owner and nothing ever writes it again: there is no producer reuse to
    // decouple from, hence no owned copy and no copy-in-flight window. The
    // fence gate upstream (OverlayService + DmabufFenceWaiter) guarantees
    // the render had completed before QML could load the URL that created
    // this texture.
    DmabufQsgTexture(QRhiTexture* texture, std::function<void()> releaseImport, QSize size, bool hasAlpha)
        : m_texture(texture)
        , m_releaseImport(std::move(releaseImport))
        , m_size(size)
        , m_hasAlpha(hasAlpha)
    {
    }

    ~DmabufQsgTexture() override
    {
        delete m_texture; // wrapper over the imported native texture (does not own it)
        if (m_releaseImport) {
            // Frees the import resources on the render thread: the Vulkan
            // VkImage/VkDeviceMemory.
            // With the producer's handle already gone this is what frees the
            // buffer itself.
            m_releaseImport();
        }
    }

    qint64 comparisonKey() const override
    {
        return static_cast<qint64>(reinterpret_cast<quintptr>(m_texture));
    }
    QRhiTexture* rhiTexture() const override
    {
        return m_texture;
    }
    QSize textureSize() const override
    {
        return m_size;
    }
    bool hasAlphaChannel() const override
    {
        return m_hasAlpha;
    }
    bool hasMipmaps() const override
    {
        return false;
    }

private:
    QRhiTexture* m_texture = nullptr;
    std::function<void()> m_releaseImport;
    QSize m_size;
    bool m_hasAlpha = true;
};

// ── Texture factory: owns the dup'd fd; imports on the render thread ─────────
class DmabufTextureFactory : public QQuickTextureFactory
{
public:
    // Takes OWNERSHIP of desc.fd (already an independent dup made by the
    // provider under its lock — see requestTexture). The fence is NOT needed
    // here: the consumer (OverlayService, via DmabufFenceWaiter) reveals the
    // thumbnail URL only after the producer's render has completed — except
    // on the defensive fence-less branches (no fence supplied by a direct
    // C++ caller, or a dup() failure under fd exhaustion), which reveal
    // immediately and accept the theoretical mid-render sample rather than
    // dropping the thumbnail. By the time QML loads a gated URL and this
    // import runs, the buffer is finished.
    explicit DmabufTextureFactory(const DmabufThumbnailDesc& desc)
        : m_desc(desc)
    {
        m_desc.fenceFd = -1;
    }

    ~DmabufTextureFactory() override
    {
        if (m_desc.fd >= 0) {
            ::close(m_desc.fd);
        }
    }

    QSize textureSize() const override
    {
        return QSize(m_desc.width, m_desc.height);
    }
    int textureByteCount() const override
    {
        // qsizetype intermediate so the 4 bpp multiply can't overflow int even
        // if the dimension ceiling is ever raised; both the D-Bus adaptor and
        // OverlayService::setWindowThumbnailDmabuf enforce the shared
        // SnapAssistThumbnailMaxDimension (1024) ceiling before a descriptor
        // can reach this factory.
        return static_cast<int>(static_cast<qsizetype>(m_desc.width) * m_desc.height * 4);
    }

    // QQuickTextureFactory::image() is deliberately NOT overridden: this is a
    // GPU-only transport, and the base implementation's null QImage is the
    // honest answer for CPU-side consumers (grabToImage of an item showing
    // the thumbnail yields an empty region rather than a readback).

    QSGTexture* createTexture(QQuickWindow* window) const override
    {
        if (!window || m_desc.fd < 0) {
            qCWarning(lcOverlay) << "dmabuf import: createTexture with no window or invalid fd";
            return nullptr;
        }
        QSGRendererInterface* rif = window->rendererInterface();
        QRhi* rhi = window->rhi();
        if (!rif || !rhi) {
            qCWarning(lcOverlay) << "dmabuf import: window has no renderer interface / RHI yet";
            return nullptr;
        }
        static const bool traceEnabled = PhosphorProtocol::Service::snapAssistThumbnailTraceEnabled();
        QElapsedTimer importTimer;
        if (traceEnabled) {
            importTimer.start();
        }
        const FormatMapping fmt = mapDrmFormat(m_desc.fourcc);
        if (!fmt.ok) {
            qCWarning(lcOverlay) << "dmabuf import: unsupported DRM format 0x" << QString::number(m_desc.fourcc, 16);
            return nullptr;
        }

        // Import the dma-buf into a Vulkan image, capturing its release into
        // the QSGTexture. The daemon renders through Vulkan only, so any other
        // backend is a window this import cannot serve.
        const QSGRendererInterface::GraphicsApi api = rif->graphicsApi();
        if (api != QSGRendererInterface::Vulkan) {
            qCWarning(lcOverlay) << "dmabuf import: unsupported RHI backend" << int(api)
                                 << "(candidate falls back to its icon; the producer is NOT re-engaged — see the"
                                 << "class comment on DmabufTextureProvider)";
            return nullptr;
        }
        QVulkanInstance* inst = window->vulkanInstance();
        auto* devicePtr = static_cast<VkDevice*>(rif->getResource(window, QSGRendererInterface::DeviceResource));
        if (!inst || !devicePtr || *devicePtr == VK_NULL_HANDLE) {
            qCWarning(lcOverlay) << "dmabuf import: Vulkan instance/device unavailable from the window";
            return nullptr;
        }
        // The physical device tells whether the import can run at all, and
        // the import prefers its DEVICE_LOCAL memory. With no physical device
        // there is no way to know, so nothing is imported.
        auto* physDevPtr =
            static_cast<VkPhysicalDevice*>(rif->getResource(window, QSGRendererInterface::PhysicalDeviceResource));
        const VkPhysicalDevice physDev = physDevPtr ? *physDevPtr : VK_NULL_HANDLE;
        if (!cachedDeviceCanImport(inst, physDev)) {
            qCWarning(lcOverlay) << "dmabuf import: the Vulkan device cannot import with a DRM format modifier";
            return nullptr;
        }
        const ImportedImage imported = importDmabuf(*devicePtr, physDev, inst, m_desc, fmt.vkFormat);
        if (!imported.valid()) {
            return nullptr;
        }
        const auto nativeObject = reinterpret_cast<quint64>(imported.image);
        const int nativeLayout = static_cast<int>(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        const std::function<void()> release = [imported]() {
            destroyImported(imported);
        };

        const QSize size(m_desc.width, m_desc.height);
        // Wrap the imported native texture for sampling. It aliases the
        // producer's buffer, which the producer has already released its own
        // handle to, so sampling it directly is safe for the texture's whole
        // lifetime and there is no second, owned texture per thumbnail.
        QRhiTexture* texture = rhi->newTexture(fmt.rhiFormat, size, 1, {});
        if (!texture) {
            qCWarning(lcOverlay) << "dmabuf import: wrapper texture creation failed (RHI format" << int(fmt.rhiFormat)
                                 << "fourcc 0x" << QString::number(m_desc.fourcc, 16) << ")";
            release();
            return nullptr;
        }
        QRhiTexture::NativeTexture native;
        native.object = nativeObject;
        native.layout = nativeLayout;
        if (!texture->createFrom(native)) {
            qCWarning(lcOverlay) << "dmabuf import: QRhiTexture::createFrom failed";
            delete texture;
            release();
            return nullptr;
        }
        qCDebug(lcOverlay) << "dmabuf import: created GPU thumbnail texture" << size << "fourcc=0x"
                           << QString::number(m_desc.fourcc, 16) << "backend=" << int(api);
        if (traceEnabled) {
            // Runs on the scene-graph render thread: the whole import (native
            // image + RHI wrapper). Nothing further is deferred to a frame.
            qCInfo(lcDmabufThumbnailTrace).nospace()
                << "import " << size.width() << "x" << size.height() << " backend=" << int(api)
                << " import=" << importTimer.nsecsElapsed() / 1000 << "us";
        }
        return new DmabufQsgTexture(texture, release, size, fmt.hasAlpha);
    }

private:
    static void destroyImported(const ImportedImage& imported)
    {
        if (!imported.df || imported.device == VK_NULL_HANDLE) {
            return;
        }
        // The last frame that sampled this image may still be in flight on
        // the GPU when the scene drops the texture (destroying a VkImage
        // referenced by a submitted command buffer is a spec violation with
        // driver-dependent fallout, up to device-lost). Waiting the device
        // idle before the destroy is heavyweight but correct on every
        // driver, and this path runs only at thumbnail teardown (snap-assist
        // dismissal / candidate replacement), never per frame. ASSUMPTION:
        // this render thread is the device's only submitter — Qt creates one
        // QRhi (and VkDevice) per QQuickWindow, so the wait-idle never races
        // another window's queue. If the scene graph ever shares one device
        // across windows, replace this with a per-import fence.
        imported.df->vkDeviceWaitIdle(imported.device);
        if (imported.image != VK_NULL_HANDLE) {
            imported.df->vkDestroyImage(imported.device, imported.image, nullptr);
        }
        if (imported.memory != VK_NULL_HANDLE) {
            imported.df->vkFreeMemory(imported.device, imported.memory, nullptr);
        }
    }

    DmabufThumbnailDesc m_desc;
};

} // namespace

DmabufTextureProvider::PendingEntry::~PendingEntry()
{
    if (desc.fd >= 0) {
        ::close(desc.fd);
    }
}

/// The physical device of each watched window. The thread that renders a
/// window writes its entry, and the GUI thread reads all of them.
struct DmabufTextureProvider::WindowDevices
{
    QMutex mutex;
    QHash<const QQuickWindow*, VkPhysicalDevice> devices;

    void set(const QQuickWindow* window, VkPhysicalDevice device)
    {
        QMutexLocker lock(&mutex);
        if (device == VK_NULL_HANDLE) {
            devices.remove(window);
        } else {
            devices.insert(window, device);
        }
    }

    QList<VkPhysicalDevice> distinct()
    {
        QMutexLocker lock(&mutex);
        QList<VkPhysicalDevice> out;
        for (VkPhysicalDevice device : std::as_const(devices)) {
            if (!out.contains(device)) {
                out.append(device);
            }
        }
        return out;
    }
};

DmabufTextureProvider::DmabufTextureProvider()
    : QQuickImageProvider(QQuickImageProvider::Texture)
    , m_windowDevices(std::make_shared<WindowDevices>())
{
    // The filter sees the creation of each window that comes after the
    // provider, before its scene graph starts.
    if (qGuiApp) {
        qGuiApp->installEventFilter(this);
    }
    // A window that had its surface before the provider is watched too, so
    // its device is not unknown for good. main() sets the basic render loop,
    // so this thread renders the window and can read a device that its scene
    // graph already has.
    const QWindowList windows = QGuiApplication::topLevelWindows();
    for (QWindow* window : windows) {
        auto* quickWindow = qobject_cast<QQuickWindow*>(window);
        if (quickWindow && quickWindow->handle()) {
            watchWindow(quickWindow);
            m_windowDevices->set(quickWindow, renderThreadPhysicalDevice(quickWindow));
        }
    }
}

bool DmabufTextureProvider::watchesWindow(const QQuickWindow* window) const
{
    return m_watchedWindows.contains(const_cast<QQuickWindow*>(window));
}

bool DmabufTextureProvider::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::PlatformSurface
        && static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
        if (auto* window = qobject_cast<QQuickWindow*>(watched)) {
            watchWindow(window);
        }
    }
    return QQuickImageProvider::eventFilter(watched, event);
}

void DmabufTextureProvider::watchWindow(QQuickWindow* window)
{
    if (m_watchedWindows.contains(window)) {
        return;
    }
    m_watchedWindows.insert(window);
    // Direct connections: the scene graph signals come on the thread that
    // renders the window. That is the GUI thread with the basic render loop
    // that main() sets, and a render thread with the threaded loop. The
    // lambdas hold the records, not the provider, which the QML engine can
    // destroy first.
    const std::shared_ptr<WindowDevices> records = m_windowDevices;
    connect(
        window, &QQuickWindow::sceneGraphInitialized, this,
        [records, window]() {
            records->set(window, renderThreadPhysicalDevice(window));
        },
        Qt::DirectConnection);
    connect(
        window, &QQuickWindow::sceneGraphInvalidated, this,
        [records, window]() {
            records->set(window, VK_NULL_HANDLE);
        },
        Qt::DirectConnection);
    connect(window, &QObject::destroyed, this, [this, records, window]() {
        records->set(window, VK_NULL_HANDLE);
        m_watchedWindows.remove(window);
    });
}

DmabufTextureProvider::~DmabufTextureProvider()
{
    clear();
}

bool DmabufTextureProvider::canImport(const DmabufThumbnailDesc& desc)
{
    return mapDrmFormat(desc.fourcc).ok && desc.modifier != DrmFormatModInvalid;
}

bool DmabufTextureProvider::deviceCanImport(const QList<QByteArray>& deviceExtensions)
{
    return deviceExtensions.contains(QByteArrayLiteral("VK_KHR_external_memory_fd"))
        && deviceExtensions.contains(QByteArrayLiteral("VK_EXT_external_memory_dma_buf"))
        && deviceExtensions.contains(QByteArrayLiteral("VK_EXT_image_drm_format_modifier"));
}

std::optional<bool> DmabufTextureProvider::renderDevicesCanImport(const QList<VkPhysicalDevice>& renderDevices,
                                                                  const DeviceCheck& canImport)
{
    if (renderDevices.isEmpty()) {
        return std::nullopt;
    }
    return std::all_of(renderDevices.cbegin(), renderDevices.cend(), canImport);
}

void DmabufTextureProvider::updateImportDevice(QVulkanInstance* instance)
{
    if (!instance) {
        return;
    }
    updateImportDevice(m_windowDevices->distinct(), [instance](VkPhysicalDevice device) {
        return cachedDeviceCanImport(instance, device);
    });
}

void DmabufTextureProvider::updateImportDevice(const QList<VkPhysicalDevice>& renderDevices,
                                               const DeviceCheck& canImport)
{
    QList<VkPhysicalDevice> devices = renderDevices;
    std::sort(devices.begin(), devices.end(), std::less<VkPhysicalDevice>());
    devices.erase(std::unique(devices.begin(), devices.end()), devices.end());
    if (devices.isEmpty() || devices == m_decidedDevices) {
        return;
    }
    const bool available = renderDevicesCanImport(devices, canImport).value_or(false);
    m_decidedDevices = devices;
    if (!available) {
        qCInfo(lcOverlay) << "dma-buf thumbnails: a Vulkan device of the overlay windows cannot import with a DRM"
                          << "format modifier, so thumbnails use raw pixels";
    }
    setModifierImportAvailable(available);
}

bool DmabufTextureProvider::importDeviceKnown() const
{
    return !m_decidedDevices.isEmpty();
}

void DmabufTextureProvider::setModifierImportAvailable(bool available)
{
    m_modifierImportAvailable = available;
}

QString DmabufTextureProvider::insert(const QString& compositorHandle, const DmabufThumbnailDesc& desc)
{
    if (compositorHandle.isEmpty() || desc.fd < 0) {
        return QString();
    }
    if (!m_modifierImportAvailable) {
        qCDebug(lcOverlay) << "dmabuf provider: refusing a buffer, the device of the overlay windows is not known or"
                           << "cannot import with a modifier";
        return QString();
    }
    if (!canImport(desc)) {
        qCDebug(lcOverlay) << "dmabuf provider: refusing a buffer the importer cannot read (fourcc 0x"
                           << QString::number(desc.fourcc, 16) << "modifier 0x" << QString::number(desc.modifier, 16)
                           << ")";
        return QString();
    }
    const QString key = ThumbnailUrl::normaliseHandle(compositorHandle);
    // Same key discipline as the pixel provider: an empty-after-normalize or
    // '/'-bearing handle would be stored under a key requestTexture's
    // `id.section('/', 0, 0)` parse can never reconstruct. Refuse it so the
    // producer sees accepted=false instead of latching an unservable entry.
    if (!ThumbnailUrl::isValidHandleKey(key)) {
        return QString();
    }
    const int storedFd = ::dup(desc.fd);
    if (storedFd < 0) {
        qCWarning(lcOverlay) << "dmabuf provider: dup() of the incoming dma-buf fd failed (fd exhaustion?)";
        return QString();
    }
    QMutexLocker lock(&m_mutex);
    // A fresh generation is un-revealed until its fence signals.
    m_revealed.remove(key);
    auto* entry = new PendingEntry;
    entry->desc = desc;
    entry->desc.fd = storedFd;
    entry->desc.fenceFd = -1; // the fence is consumed by the consumer's reveal-gate, not stored here
    // Pure cache-buster (see header): wrap after 2^32 inserts is benign because
    // requestTexture serves the latest buffer per handle regardless of the
    // generation in the URL, so a recycled value can't select a stale buffer.
    const quint32 gen = ++m_generation;
    entry->url = ThumbnailUrl::makeUrl(ProviderId, key, gen);
    const QString url = entry->url;
    // QCache::insert deletes any replaced entry (closing its fd via
    // ~PendingEntry) and, at capacity, LRU-evicts the same way. A refused
    // insert deletes the new entry immediately — return empty so the
    // producer's accepted-gated dedup never latches a handle we don't hold.
    if (!m_pending.insert(key, entry)) {
        return QString();
    }
    return url;
}

void DmabufTextureProvider::markRevealed(const QString& compositorHandle, const QString& url)
{
    const QString key = ThumbnailUrl::normaliseHandle(compositorHandle);
    QMutexLocker lock(&m_mutex);
    // Generation match: only reveal when the stored entry still IS the
    // generation whose fence signaled. The store is latest-wins per handle,
    // so an OLDER generation's late fence firing after a re-post must not
    // reveal the NEWER, possibly still-rendering buffer. (The object()
    // promotion is fine here — a reveal is a legitimate "this entry is
    // live" touch, unlike the warm-pass probe in urlFor.) An evicted entry
    // yields no match, so the set cannot accumulate keys the store no
    // longer holds either.
    const PendingEntry* entry = m_pending.object(key);
    if (entry && entry->url == url) {
        m_revealed.insert(key);
    }
}

QString DmabufTextureProvider::urlFor(const QString& compositorHandle) const
{
    if (compositorHandle.isEmpty()) {
        return QString();
    }
    const QString key = ThumbnailUrl::normaliseHandle(compositorHandle);
    QMutexLocker lock(&m_mutex);
    // Withhold un-revealed entries: their render fence may not have signaled
    // yet (the reveal gate marks them via markRevealed), or timed out and
    // never will. Test the side set FIRST — QCache::object() promotes to
    // MRU as a side effect, and probing an unservable entry on every
    // warm-cache pass used to pin it (and its dup'd fd) in the LRU
    // indefinitely.
    if (!m_revealed.contains(key)) {
        return QString();
    }
    const PendingEntry* entry = m_pending.object(key);
    return entry ? entry->url : QString();
}

QQuickTextureFactory* DmabufTextureProvider::requestTexture(const QString& id, QSize* size, const QSize& requestedSize)
{
    // requestedSize is intentionally ignored: the import is 1:1 by
    // construction (the producer already rendered at thumbnail size), so
    // there is nothing to downscale at load time.
    Q_UNUSED(requestedSize)
    const QString key = ThumbnailUrl::normaliseHandle(id.section(QLatin1Char('/'), 0, 0));
    DmabufThumbnailDesc desc;
    {
        QMutexLocker lock(&m_mutex);
        // The reveal gate applies here too, not only in urlFor: the store is
        // latest-wins per handle, so QML re-loading a PREVIOUS generation's
        // URL while a fresh un-revealed buffer is stored would otherwise be
        // served the new buffer mid-render — the exact sample the fence
        // exists to prevent. An un-revealed handle loads as an error and the
        // card falls back to its icon until the reveal pushes the new URL.
        if (!m_revealed.contains(key)) {
            if (size) {
                *size = QSize(0, 0);
            }
            return nullptr;
        }
        const PendingEntry* entry = m_pending.object(key);
        if (!entry || entry->desc.fd < 0) {
            if (size) {
                *size = QSize(0, 0);
            }
            return nullptr;
        }
        desc = entry->desc;
        // dup the stored fd UNDER the lock and hand the factory its own copy.
        // requestTexture runs on Qt's image-loader thread while insert()/clear()
        // run on the GUI thread; duping after releasing the lock would race a
        // concurrent insert/clear that closes (and possibly recycles) the fd.
        desc.fd = ::dup(entry->desc.fd);
    }
    if (desc.fd < 0) {
        if (size) {
            *size = QSize(0, 0);
        }
        return nullptr;
    }
    if (size) {
        *size = QSize(desc.width, desc.height);
    }
    return new DmabufTextureFactory(desc); // takes ownership of the dup'd fd
}

void DmabufTextureProvider::clear()
{
    QMutexLocker lock(&m_mutex);
    m_pending.clear(); // ~PendingEntry closes each stored fd
    m_revealed.clear();
}

} // namespace PlasmaZones
