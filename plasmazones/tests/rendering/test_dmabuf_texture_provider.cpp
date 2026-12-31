// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// DmabufTextureProvider::insert, the store behind the daemon's
// setWindowThumbnailDmabuf reply. It must refuse a buffer that the
// render-thread Vulkan import cannot read, so the reply says accepted=false
// and the effect sends raw pixels. A buffer stored and then dropped by the
// late import leaves the Snap Assist card with no thumbnail, and the effect
// never learns why.

#include "rendering/dmabuftextureprovider.h"

#include <QHash>
#include <QQuickTextureFactory>
#include <QQuickWindow>
#include <QSize>
#include <QTest>

#include <memory>
#include <optional>

#include <sys/mman.h>
#include <unistd.h>

using namespace PlasmaZones;

namespace {

constexpr uint32_t fourcc(char a, char b, char c, char d)
{
    return static_cast<uint32_t>(a) | (static_cast<uint32_t>(b) << 8) | (static_cast<uint32_t>(c) << 16)
        | (static_cast<uint32_t>(d) << 24);
}

constexpr uint32_t Ar24 = fourcc('A', 'R', '2', '4');
constexpr uint32_t Nv12 = fourcc('N', 'V', '1', '2');
constexpr uint64_t ModLinear = 0;

/// The descriptor of a 177 x 113 thumbnail, the size and padded stride a
/// radeonsi export had in the nested session, over a memfd that stands in
/// for the dma-buf (insert only dups the fd).
DmabufThumbnailDesc descriptor(int fd, uint32_t format, uint64_t modifier)
{
    DmabufThumbnailDesc desc;
    desc.fd = fd;
    desc.width = 177;
    desc.height = 113;
    desc.fourcc = format;
    desc.modifier = modifier;
    desc.stride = 768;
    desc.offset = 0;
    return desc;
}

} // namespace

class TestDmabufTextureProvider : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        m_fd = ::memfd_create("thumbnail", MFD_CLOEXEC);
        QVERIFY(m_fd >= 0);
    }

    void cleanup()
    {
        if (m_fd >= 0) {
            ::close(m_fd);
        }
        m_fd = -1;
    }

    /// An implicit modifier is a driver-private layout, tiled on radeonsi.
    /// The import has no way to read it, whatever the stride.
    void implicitModifierIsRefused()
    {
        DmabufTextureProvider provider;
        provider.setModifierImportAvailable(true);
        const DmabufThumbnailDesc padded = descriptor(m_fd, Ar24, DrmFormatModInvalid);
        QVERIFY(!DmabufTextureProvider::canImport(padded));
        QVERIFY(provider.insert(QStringLiteral("{91ce7d30-92a8-48a5-8358-7c46ccc20741}"), padded).isEmpty());

        DmabufThumbnailDesc tight = padded;
        tight.width = 192;
        QCOMPARE(tight.stride, static_cast<uint32_t>(tight.width) * 4);
        QVERIFY(!DmabufTextureProvider::canImport(tight));
        QVERIFY(provider.insert(QStringLiteral("{91ce7d30-92a8-48a5-8358-7c46ccc20741}"), tight).isEmpty());
    }

    /// An explicit modifier carries its layout, padded stride included.
    void explicitModifierIsStored()
    {
        DmabufTextureProvider provider;
        provider.setModifierImportAvailable(true);
        const DmabufThumbnailDesc desc = descriptor(m_fd, Ar24, ModLinear);
        QVERIFY(DmabufTextureProvider::canImport(desc));
        QVERIFY(!provider.insert(QStringLiteral("{91ce7d30-92a8-48a5-8358-7c46ccc20741}"), desc).isEmpty());
    }

    /// A format with no Vulkan mapping cannot import either.
    void unsupportedFormatIsRefused()
    {
        DmabufTextureProvider provider;
        provider.setModifierImportAvailable(true);
        const DmabufThumbnailDesc desc = descriptor(m_fd, Nv12, ModLinear);
        QVERIFY(!DmabufTextureProvider::canImport(desc));
        QVERIFY(provider.insert(QStringLiteral("{91ce7d30-92a8-48a5-8358-7c46ccc20741}"), desc).isEmpty());
    }

    /// The import needs three device extensions. Without any one of them,
    /// the device cannot import.
    void deviceNeedsEveryImportExtension()
    {
        const QList<QByteArray> required{QByteArrayLiteral("VK_KHR_external_memory_fd"),
                                         QByteArrayLiteral("VK_EXT_external_memory_dma_buf"),
                                         QByteArrayLiteral("VK_EXT_image_drm_format_modifier")};
        QList<QByteArray> full = required;
        full.append(QByteArrayLiteral("VK_KHR_image_format_list"));
        QVERIFY(DmabufTextureProvider::deviceCanImport(full));
        for (const QByteArray& extension : required) {
            QList<QByteArray> without = full;
            without.removeAll(extension);
            QVERIFY2(!DmabufTextureProvider::deviceCanImport(without), extension.constData());
        }
        QVERIFY(!DmabufTextureProvider::deviceCanImport({}));
    }

    /// Only the device that the overlay windows render on counts. Another
    /// device of the instance that cannot import, such as an old software
    /// rasterizer, does not turn the import off for a capable GPU. When no
    /// window has a device yet, the answer is not known.
    void onlyTheWindowDeviceCounts()
    {
        // Two fake handles. The check never dereferences them.
        const auto gpu = reinterpret_cast<VkPhysicalDevice>(quintptr(0x1000));
        const auto software = reinterpret_cast<VkPhysicalDevice>(quintptr(0x2000));
        const QHash<VkPhysicalDevice, QList<QByteArray>> extensions{
            {gpu,
             {QByteArrayLiteral("VK_KHR_external_memory_fd"), QByteArrayLiteral("VK_EXT_external_memory_dma_buf"),
              QByteArrayLiteral("VK_EXT_image_drm_format_modifier")}},
            {software, {QByteArrayLiteral("VK_KHR_external_memory_fd")}},
        };
        const auto check = [&extensions](VkPhysicalDevice device) {
            return DmabufTextureProvider::deviceCanImport(extensions.value(device));
        };
        QCOMPARE(DmabufTextureProvider::renderDevicesCanImport({gpu}, check), std::optional<bool>(true));
        QCOMPARE(DmabufTextureProvider::renderDevicesCanImport({software}, check), std::optional<bool>(false));
        QCOMPARE(DmabufTextureProvider::renderDevicesCanImport({gpu, software}, check), std::optional<bool>(false));
        QCOMPARE(DmabufTextureProvider::renderDevicesCanImport({}, check), std::optional<bool>());
    }

    /// Until the device of the windows is known and can import, the provider
    /// refuses every buffer. The reply then says accepted=false. While the
    /// device is not known, importDeviceKnown is false, so the reply also
    /// says notReady=true and the producer does not count the refusal. The
    /// render thread never reaches a vkCreateImage that would be invalid
    /// without the modifier extension.
    void unknownOrIncapableDeviceRefusesEveryBuffer()
    {
        DmabufTextureProvider provider;
        const DmabufThumbnailDesc desc = descriptor(m_fd, Ar24, ModLinear);
        const QString handle = QStringLiteral("{91ce7d30-92a8-48a5-8358-7c46ccc20741}");
        QVERIFY(DmabufTextureProvider::canImport(desc));
        QVERIFY(provider.insert(handle, desc).isEmpty());
        QVERIFY(!provider.importDeviceKnown());
        // No window has a scene graph in this test, so no window recorded a
        // device. The device stays unknown, and the provider keeps refusing.
        // The instance is never created, and the lookup does not need it.
        QVulkanInstance instance;
        provider.updateImportDevice(&instance);
        QVERIFY(provider.insert(handle, desc).isEmpty());
        QVERIFY(!provider.importDeviceKnown());
        provider.setModifierImportAvailable(false);
        QVERIFY(provider.insert(handle, desc).isEmpty());
        provider.setModifierImportAvailable(true);
        QVERIFY(!provider.insert(handle, desc).isEmpty());
    }

    /// The answer follows the set of window devices. An unknown set leaves
    /// the device unknown. A capable set admits buffers, and the same set is
    /// not checked again. A new set is checked again, and an incapable one
    /// refuses every buffer while the device stays known. An empty set keeps
    /// the last answer.
    void importDeviceFollowsTheWindowDevices()
    {
        DmabufTextureProvider provider;
        const DmabufThumbnailDesc desc = descriptor(m_fd, Ar24, ModLinear);
        const QString handle = QStringLiteral("{91ce7d30-92a8-48a5-8358-7c46ccc20741}");
        // Two fake handles. The check never dereferences them.
        const auto gpu = reinterpret_cast<VkPhysicalDevice>(quintptr(0x1000));
        const auto software = reinterpret_cast<VkPhysicalDevice>(quintptr(0x2000));
        int checks = 0;
        const auto check = [&checks, gpu](VkPhysicalDevice device) {
            ++checks;
            return device == gpu;
        };

        provider.updateImportDevice({}, check);
        QVERIFY(!provider.importDeviceKnown());
        QVERIFY(provider.insert(handle, desc).isEmpty());
        QCOMPARE(checks, 0);

        provider.updateImportDevice({gpu}, check);
        QVERIFY(provider.importDeviceKnown());
        QVERIFY(!provider.insert(handle, desc).isEmpty());
        QCOMPARE(checks, 1);
        provider.updateImportDevice({gpu, gpu}, check);
        QCOMPARE(checks, 1);

        provider.updateImportDevice({software, gpu}, check);
        QVERIFY(provider.importDeviceKnown());
        QVERIFY(provider.insert(handle, desc).isEmpty());
        QVERIFY(checks > 1);

        provider.updateImportDevice({gpu}, check);
        QVERIFY(!provider.insert(handle, desc).isEmpty());
        const int checksBefore = checks;
        provider.updateImportDevice({}, check);
        QVERIFY(provider.importDeviceKnown());
        QVERIFY(!provider.insert(handle, desc).isEmpty());
        QCOMPARE(checks, checksBefore);
    }

    /// The provider watches each window for its device: one that had its
    /// surface before the provider existed, and one created after it. A
    /// window it never watched would leave the device unknown for good.
    void watchesEveryWindow()
    {
        QQuickWindow before;
        before.create();
        QVERIFY(before.handle());
        DmabufTextureProvider provider;
        QVERIFY(provider.watchesWindow(&before));
        QQuickWindow after;
        QVERIFY(!provider.watchesWindow(&after));
        after.create();
        QVERIFY(provider.watchesWindow(&after));
    }

    /// Device reset clears pending and revealed entries, clears static Vulkan
    /// capability and proc-address caches, rejects imports during Recovering,
    /// rejects stale texture factories even after Recreated, and re-probes on
    /// the new device once Recreated completes.
    void deviceResetClearsCachesAndRecoversCleanly()
    {
        DmabufTextureProvider::clearVulkanCaches();

        DmabufTextureProvider provider;
        const QString handle = QStringLiteral("{91ce7d30-92a8-48a5-8358-7c46ccc20741}");
        const DmabufThumbnailDesc desc = descriptor(m_fd, Ar24, ModLinear);
        const auto gpu = reinterpret_cast<VkPhysicalDevice>(quintptr(0x1000));
        const auto logicalDevice = reinterpret_cast<VkDevice>(quintptr(0x3000));

        // Populate both static Vulkan caches and verify hits before reset.
        int physProbeCalls = 0;
        const auto physProbeTrue = [&physProbeCalls](VkPhysicalDevice) {
            ++physProbeCalls;
            return true;
        };
        QVERIFY(DmabufTextureProvider::cachedDeviceCanImportFor(gpu, physProbeTrue));
        QVERIFY(DmabufTextureProvider::cachedDeviceCanImportFor(gpu, physProbeTrue));
        QCOMPARE(physProbeCalls, 1);

        auto fakeProc1 = reinterpret_cast<PFN_vkGetMemoryFdPropertiesKHR>(quintptr(0x4001));
        auto fakeProc2 = reinterpret_cast<PFN_vkGetMemoryFdPropertiesKHR>(quintptr(0x4002));
        int procResolveCalls = 0;
        QCOMPARE(reinterpret_cast<quintptr>(
                     DmabufTextureProvider::cachedMemoryFdPropertiesFn(logicalDevice,
                                                                       [&procResolveCalls, fakeProc1](VkDevice) {
                                                                           ++procResolveCalls;
                                                                           return fakeProc1;
                                                                       })),
                 reinterpret_cast<quintptr>(fakeProc1));
        QCOMPARE(reinterpret_cast<quintptr>(
                     DmabufTextureProvider::cachedMemoryFdPropertiesFn(logicalDevice,
                                                                       [&procResolveCalls, fakeProc2](VkDevice) {
                                                                           ++procResolveCalls;
                                                                           return fakeProc2;
                                                                       })),
                 reinterpret_cast<quintptr>(fakeProc1));
        QCOMPARE(procResolveCalls, 1);

        // Mark device capable, store and reveal an entry, and mint a factory
        // before device loss so we can test epoch gating on the stale factory.
        int deviceDecisionCalls = 0;
        const auto decideCapable = [&deviceDecisionCalls](VkPhysicalDevice) {
            ++deviceDecisionCalls;
            return true;
        };
        provider.updateImportDevice({gpu}, decideCapable);
        QVERIFY(provider.importDeviceKnown());
        QCOMPARE(deviceDecisionCalls, 1);

        const QString urlBefore = provider.insert(handle, desc);
        QVERIFY(!urlBefore.isEmpty());
        provider.markRevealed(handle, urlBefore);
        QCOMPARE(provider.urlFor(handle), urlBefore);

        const QString requestId = urlBefore.mid(QStringLiteral("image://plasmazones-dmabuf-thumbnail/").size());
        QSize texSize;
        std::unique_ptr<QQuickTextureFactory> staleFactory(provider.requestTexture(requestId, &texSize, {}));
        QVERIFY(staleFactory != nullptr);
        QCOMPARE(texSize, QSize(desc.width, desc.height));

        const quint64 epochBefore = provider.graphicsDeviceEpoch();
        QCOMPARE(provider.graphicsDeviceState(), DmabufTextureProvider::GraphicsDeviceState::Ready);

        // Begin device reset: all caches, entries, and device decisions clear.
        provider.onGraphicsDeviceAboutToReset();
        QCOMPARE(provider.graphicsDeviceState(), DmabufTextureProvider::GraphicsDeviceState::Recovering);
        QVERIFY(provider.graphicsDeviceEpoch() > epochBefore);
        QVERIFY(!provider.importDeviceKnown());
        QVERIFY(provider.urlFor(handle).isEmpty());

        QSize recoveringSize(10, 10);
        QCOMPARE(provider.requestTexture(requestId, &recoveringSize, {}), nullptr);
        QCOMPARE(recoveringSize, QSize(0, 0));

        // While Recovering, capability probing and inserts are rejected.
        provider.updateImportDevice({gpu}, decideCapable);
        QCOMPARE(deviceDecisionCalls, 1);
        QVERIFY(!provider.importDeviceKnown());
        provider.setModifierImportAvailable(true);
        QVERIFY(provider.insert(handle, desc).isEmpty());

        // Stale factory from the pre-reset epoch must skip import without
        // touching Vulkan handles.
        QQuickWindow offscreenWindow;
        QCOMPARE(staleFactory->createTexture(&offscreenWindow), nullptr);

        // Both static Vulkan caches must have been cleared so the same handle
        // addresses re-probe cleanly instead of returning stale pointers.
        QVERIFY(!DmabufTextureProvider::cachedDeviceCanImportFor(gpu, [&physProbeCalls](VkPhysicalDevice) {
            ++physProbeCalls;
            return false;
        }));
        QCOMPARE(physProbeCalls, 2);
        QCOMPARE(reinterpret_cast<quintptr>(
                     DmabufTextureProvider::cachedMemoryFdPropertiesFn(logicalDevice,
                                                                       [&procResolveCalls, fakeProc2](VkDevice) {
                                                                           ++procResolveCalls;
                                                                           return fakeProc2;
                                                                       })),
                 reinterpret_cast<quintptr>(fakeProc2));
        QCOMPARE(procResolveCalls, 2);

        // Device recreated: returns to Ready, epoch advances again, stale
        // factory stays rejected, and fresh probing + import succeed.
        const quint64 epochRecovering = provider.graphicsDeviceEpoch();
        provider.onGraphicsDeviceRecreated();
        QCOMPARE(provider.graphicsDeviceState(), DmabufTextureProvider::GraphicsDeviceState::Ready);
        QVERIFY(provider.graphicsDeviceEpoch() > epochRecovering);
        QVERIFY(!provider.importDeviceKnown());
        QCOMPARE(staleFactory->createTexture(&offscreenWindow), nullptr);

        // Re-probe the same VkPhysicalDevice handle: must re-run check because
        // m_decidedDevices was cleared on reset.
        provider.updateImportDevice({gpu}, decideCapable);
        QCOMPARE(deviceDecisionCalls, 2);
        QVERIFY(provider.importDeviceKnown());

        const QString urlAfter = provider.insert(handle, desc);
        QVERIFY(!urlAfter.isEmpty());
        QVERIFY(urlAfter != urlBefore);
        provider.markRevealed(handle, urlAfter);
        QCOMPARE(provider.urlFor(handle), urlAfter);

        const QString freshRequestId = urlAfter.mid(QStringLiteral("image://plasmazones-dmabuf-thumbnail/").size());
        QSize freshSize;
        std::unique_ptr<QQuickTextureFactory> freshFactory(provider.requestTexture(freshRequestId, &freshSize, {}));
        QVERIFY(freshFactory != nullptr);
        QCOMPARE(freshSize, QSize(desc.width, desc.height));

        DmabufTextureProvider::clearVulkanCaches();
    }

    /// Permanent recovery failure clears all caches and stays permanently in
    /// Failed even if onGraphicsDeviceRecreated is called later.
    void deviceRecoveryFailedPermanentlyDisablesImports()
    {
        DmabufTextureProvider::clearVulkanCaches();

        DmabufTextureProvider provider;
        const QString handle = QStringLiteral("{91ce7d30-92a8-48a5-8358-7c46ccc20741}");
        const DmabufThumbnailDesc desc = descriptor(m_fd, Ar24, ModLinear);
        const auto gpu = reinterpret_cast<VkPhysicalDevice>(quintptr(0x1100));
        const auto logicalDevice = reinterpret_cast<VkDevice>(quintptr(0x3100));

        int probeCalls = 0;
        QVERIFY(DmabufTextureProvider::cachedDeviceCanImportFor(gpu, [&probeCalls](VkPhysicalDevice) {
            ++probeCalls;
            return true;
        }));
        auto fakeProc = reinterpret_cast<PFN_vkGetMemoryFdPropertiesKHR>(quintptr(0x4100));
        int resolveCalls = 0;
        QCOMPARE(reinterpret_cast<quintptr>(
                     DmabufTextureProvider::cachedMemoryFdPropertiesFn(logicalDevice,
                                                                       [&resolveCalls, fakeProc](VkDevice) {
                                                                           ++resolveCalls;
                                                                           return fakeProc;
                                                                       })),
                 reinterpret_cast<quintptr>(fakeProc));

        int decideCalls = 0;
        const auto decide = [&decideCalls](VkPhysicalDevice) {
            ++decideCalls;
            return true;
        };
        provider.updateImportDevice({gpu}, decide);
        const QString url = provider.insert(handle, desc);
        QVERIFY(!url.isEmpty());
        provider.markRevealed(handle, url);
        const QString requestId = url.mid(QStringLiteral("image://plasmazones-dmabuf-thumbnail/").size());
        QSize texSize;
        std::unique_ptr<QQuickTextureFactory> staleFactory(provider.requestTexture(requestId, &texSize, {}));
        QVERIFY(staleFactory != nullptr);

        provider.onGraphicsDeviceRecoveryFailed();
        QCOMPARE(provider.graphicsDeviceState(), DmabufTextureProvider::GraphicsDeviceState::Failed);
        QVERIFY(!provider.importDeviceKnown());
        QVERIFY(provider.urlFor(handle).isEmpty());
        QCOMPARE(provider.requestTexture(requestId, &texSize, {}), nullptr);
        QCOMPARE(texSize, QSize(0, 0));

        QQuickWindow offscreenWindow;
        QCOMPARE(staleFactory->createTexture(&offscreenWindow), nullptr);

        // Static Vulkan caches were cleared.
        QVERIFY(!DmabufTextureProvider::cachedDeviceCanImportFor(gpu, [&probeCalls](VkPhysicalDevice) {
            ++probeCalls;
            return false;
        }));
        QCOMPARE(probeCalls, 2);
        QVERIFY(DmabufTextureProvider::cachedMemoryFdPropertiesFn(
                    logicalDevice,
                    [&resolveCalls](VkDevice) {
                        ++resolveCalls;
                        return static_cast<PFN_vkGetMemoryFdPropertiesKHR>(nullptr);
                    })
                == nullptr);
        QCOMPARE(resolveCalls, 2);

        // Failed state is permanent: probing, enabling, inserting, and even a
        // later Recreated hook cannot leave Failed.
        provider.updateImportDevice({gpu}, decide);
        QCOMPARE(decideCalls, 1);
        provider.setModifierImportAvailable(true);
        QVERIFY(provider.insert(handle, desc).isEmpty());

        provider.onGraphicsDeviceRecreated();
        QCOMPARE(provider.graphicsDeviceState(), DmabufTextureProvider::GraphicsDeviceState::Failed);
        provider.updateImportDevice({gpu}, decide);
        QCOMPARE(decideCalls, 1);
        QVERIFY(provider.insert(handle, desc).isEmpty());

        DmabufTextureProvider::clearVulkanCaches();
    }

private:
    int m_fd = -1;
};

QTEST_MAIN(TestDmabufTextureProvider)
#include "test_dmabuf_texture_provider.moc"
