// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// Renders every pinned zone overlay, animation and pointer pack offscreen on
// Vulkan, the only backend of plasmazonesd, with the Khronos validation layer,
// through the shader-render pipeline. It uses the same pack assembly and
// shader items that the daemon uses. A validation error or warning fails the
// test: Qt reports each one as a "vkDebug:" message, which this test counts,
// and the ctest FAIL_REGULAR_EXPRESSION also catches a message that the layer
// prints itself.
//
// It also checks that a Vulkan zone overlay and animation render come out
// upright.
//
// It runs on a private X server from xvfb-run (privatexdisplay.h). Without a
// Vulkan device, without the validation layer (vulkan-validation-layers), or
// without xvfb-run, the test exits with 77, which ctest reports as skipped.
// On a machine without a GPU, lavapipe (vulkan-swrast on Arch,
// mesa-vulkan-drivers on Fedora) gives the device.

#include "../layoutloader.h"
#include "../metadataloader.h"
#include "../renderer.h"
#include "privatexdisplay.h"

#include <PhosphorPaths/QmlRuntime.h>

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QMutex>
#include <QStringList>
#include <QTest>
#include <QVulkanFunctions>
#include <QVulkanInstance>

#include <cstdio>

using namespace PlasmaZones::ShaderRender;

namespace {

/// The validation messages that Qt's debug callback logged, from any thread.
QMutex g_messagesMutex;
QStringList g_validationMessages;
QtMessageHandler g_previousHandler = nullptr;

void validationMessageHandler(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    if (message.contains(QLatin1String("vkDebug:"))) {
        const QMutexLocker lock(&g_messagesMutex);
        g_validationMessages.append(message);
    }
    if (g_previousHandler) {
        g_previousHandler(type, context, message);
    }
}

/// Every pack directory under @p familyDir, by its directory name.
QStringList packIds(const QString& familyDir)
{
    QStringList ids;
    const QDir dir(familyDir);
    for (const QString& id : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (QFileInfo::exists(dir.filePath(id + QStringLiteral("/metadata.json")))) {
            ids.append(id);
        }
    }
    return ids;
}

/// Why Vulkan validation cannot run here, or an empty string when it can.
QString validationUnavailableReason()
{
    QVulkanInstance probe;
    if (!probe.supportedLayers().contains(QByteArrayLiteral("VK_LAYER_KHRONOS_validation"))) {
        return QStringLiteral("the Vulkan validation layer is not installed (vulkan-validation-layers)");
    }
    if (!probe.create()) {
        return QStringLiteral("no Vulkan instance (the Vulkan loader or a driver is missing)");
    }
    QVulkanFunctions* functions = probe.functions();
    uint32_t deviceCount = 0;
    if (!functions || functions->vkEnumeratePhysicalDevices(probe.vkInstance(), &deviceCount, nullptr) != VK_SUCCESS
        || deviceCount == 0) {
        return QStringLiteral("no Vulkan device");
    }
    return {};
}

/// Drops every frame: the test checks the validation output, not the image.
class NullSink : public FrameSink
{
public:
    bool writeFrame(const QImage& frame) override
    {
        Q_UNUSED(frame);
        ++frames;
        return true;
    }
    bool finalize() override
    {
        return true;
    }
    int frames = 0;
};

/// Keeps the last frame only.
class KeepLastSink : public FrameSink
{
public:
    bool writeFrame(const QImage& frame) override
    {
        last = frame.convertToFormat(QImage::Format_RGB32);
        return true;
    }
    bool finalize() override
    {
        return true;
    }
    QImage last;
};

} // namespace

/// The pack family of a data row. Outside the anonymous namespace: a local
/// struct of the test class holds one.
enum class PackFamily {
    Overlay,
    Animation,
    Pointer,
};

Q_DECLARE_METATYPE(PackFamily)

class TestVulkanValidationRender : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // Here and not in main(): QTest::qExec installs its own message
        // handler, which would replace one installed before it. This one
        // passes every message on to it.
        g_previousHandler = qInstallMessageHandler(validationMessageHandler);
        const QString reason = validationUnavailableReason();
        if (!reason.isEmpty()) {
            m_environmentSkipped = true;
            QSKIP(qPrintable(reason));
        }
        if (!Renderer::graphicsAvailable()) {
            m_environmentSkipped = true;
            QSKIP("QQuickRenderControl cannot start Vulkan here");
        }
    }

    void pack_rendersWithoutValidationMessages_data()
    {
        QTest::addColumn<PackFamily>("family");
        QTest::addColumn<QString>("metadataPath");
        const struct
        {
            PackFamily family;
            const char* name;
            QString dir;
        } families[] = {
            {PackFamily::Overlay, "overlay", QStringLiteral(PZ_SHADER_RENDER_OVERLAY_PACKS_DIR)},
            {PackFamily::Animation, "animation", QStringLiteral(PZ_SHADER_RENDER_ANIMATION_PACKS_DIR)},
            {PackFamily::Pointer, "pointer", QStringLiteral(PZ_SHADER_RENDER_POINTER_PACKS_DIR)},
        };
        for (const auto& family : families) {
            const QStringList ids = packIds(family.dir);
            QVERIFY2(!ids.isEmpty(), qPrintable(QStringLiteral("no packs in %1").arg(family.dir)));
            for (const QString& id : ids) {
                QTest::addRow("%s/%s", family.name, qPrintable(id))
                    << family.family << QDir(family.dir).filePath(id + QStringLiteral("/metadata.json"));
            }
        }
    }

    void pack_rendersWithoutValidationMessages()
    {
        QFETCH(PackFamily, family);
        QFETCH(QString, metadataPath);

        RenderOptions opts;
        QVERIFY(loadShaderMetadata(metadataPath, opts.metadata));
        opts.metadataPath = QFileInfo(metadataPath).absoluteFilePath();
        opts.resolution = QSize(320, 180);
        // Two frames: the first creates the pipelines and the targets, the
        // second reuses them, as every later frame of the daemon does.
        opts.frameCount = 2;
        opts.fps = 30;
        if (family == PackFamily::Overlay) {
            const QString layoutPath = QStringLiteral(PZ_SHADER_RENDER_ENGINE_DATA_DIR "/layouts/master-stack.json");
            QVERIFY2(loadLayoutZones(layoutPath, opts.resolution, opts.zones), qPrintable(layoutPath));
        } else if (family == PackFamily::Animation) {
            opts.animation.enabled = true;
        } else {
            opts.pointer.enabled = true;
            opts.pointer.pressAt = 0.0;
            opts.pointer.releaseAt = -1.0;
        }

        NullSink sink;
        opts.sink = &sink;
        {
            const QMutexLocker lock(&g_messagesMutex);
            g_validationMessages.clear();
        }
        Renderer renderer;
        QCOMPARE(renderer.render(opts), 0);
        QCOMPARE(sink.frames, opts.frameCount);

        const QMutexLocker lock(&g_messagesMutex);
        QVERIFY2(g_validationMessages.isEmpty(), qPrintable(g_validationMessages.join(QLatin1Char('\n'))));
    }

    /// A zone overlay render is upright on Vulkan. The renderer flipped every
    /// readback, which is right for OpenGL (bottom-up rows) and turned each
    /// Vulkan render (top-down rows) upside down. In master-stack, zone 2 is
    /// the top one of the right column and zone 4 the bottom one. With zone 2
    /// highlighted, the top of the right column is the brighter part.
    void zoneOverlay_highlightedZoneIsUpright()
    {
        const QString metadataPath = QStringLiteral(PZ_SHADER_RENDER_OVERLAY_PACKS_DIR "/neon-city/metadata.json");
        RenderOptions opts;
        QVERIFY(loadShaderMetadata(metadataPath, opts.metadata));
        opts.metadataPath = QFileInfo(metadataPath).absoluteFilePath();
        opts.resolution = QSize(480, 270);
        opts.frameCount = 2;
        opts.stillHighlightZone = 2;
        const QString layoutPath = QStringLiteral(PZ_SHADER_RENDER_ENGINE_DATA_DIR "/layouts/master-stack.json");
        QVERIFY2(loadLayoutZones(layoutPath, opts.resolution, opts.zones), qPrintable(layoutPath));
        KeepLastSink sink;
        opts.sink = &sink;
        Renderer renderer;
        QCOMPARE(renderer.render(opts), 0);
        QVERIFY(!sink.last.isNull());

        const QImage& frame = sink.last;
        const auto meanGray = [&frame](double top, double bottom) {
            double sum = 0.0;
            int count = 0;
            for (int y = int(top * frame.height()); y < int(bottom * frame.height()); ++y) {
                for (int x = int(0.65 * frame.width()); x < int(0.95 * frame.width()); ++x) {
                    sum += qGray(frame.pixel(x, y));
                    ++count;
                }
            }
            return sum / count;
        };
        const double zone2 = meanGray(0.05, 0.28);
        const double zone4 = meanGray(0.72, 0.95);
        QVERIFY2(zone2 > zone4 + 8.0,
                 qPrintable(QStringLiteral("the overlay is upside down: the highlighted zone 2 (mean gray %1) is not "
                                           "brighter than zone 4 (mean gray %2)")
                                .arg(zone2)
                                .arg(zone4)));
    }

    /// An animation render is upright on Vulkan too. The animation scene
    /// writes its output with y opposite to the zone path on OpenGL only, so
    /// its extra flip belongs to OpenGL only. The last frame of a show leg is
    /// the plain synthetic window: its dark title bar is at the top and its
    /// light body below.
    void animationShowLeg_endsUpright()
    {
        const QString metadataPath =
            QStringLiteral(PZ_SHADER_RENDER_ANIMATION_PACKS_DIR "/directional-wipe/metadata.json");
        RenderOptions opts;
        QVERIFY(loadShaderMetadata(metadataPath, opts.metadata));
        opts.metadataPath = QFileInfo(metadataPath).absoluteFilePath();
        opts.resolution = QSize(480, 270);
        opts.frameCount = 6;
        opts.animation.enabled = true;
        KeepLastSink sink;
        opts.sink = &sink;
        Renderer renderer;
        QCOMPARE(renderer.render(opts), 0);
        QVERIFY(!sink.last.isNull());

        // The rows of the center column that are not the clear color are the
        // window. Its title bar (#2a2e32) is only a little darker than the
        // clear color (#31363b). Compare the title bar with the middle of
        // the window.
        const QColor clear(QStringLiteral("#31363b"));
        const int x = sink.last.width() / 2;
        int top = -1;
        int bottom = -1;
        for (int y = 0; y < sink.last.height(); ++y) {
            const QColor c = sink.last.pixelColor(x, y);
            if (qAbs(c.red() - clear.red()) + qAbs(c.green() - clear.green()) + qAbs(c.blue() - clear.blue()) > 12) {
                if (top < 0) {
                    top = y;
                }
                bottom = y;
            }
        }
        QVERIFY2(top >= 0 && bottom - top > 20, "the last frame shows no window");
        const int titleBar = qGray(sink.last.pixel(x, top + 2));
        const int body = qGray(sink.last.pixel(x, (top + bottom) / 2));
        QVERIFY2(titleBar < body,
                 qPrintable(QStringLiteral("the window is upside down: the top row (gray %1) is not darker than its "
                                           "middle (gray %2)")
                                .arg(titleBar)
                                .arg(body)));
    }

public:
    bool environmentSkipped() const
    {
        return m_environmentSkipped;
    }

private:
    bool m_environmentSkipped = false;
};

int main(int argc, char** argv)
{
    // This test builds the renderer of plasmazones-shader-render without its
    // main(), and its folder does not get the test initializer of
    // plasmazones-test-support. Before the first QML engine: the incremental
    // garbage collector of Qt up to 6.12.1 can destroy the wrapper of a live
    // object (QTBUG-152364). The child on the private X display inherits it.
    PhosphorPaths::applyQmlRuntimeFixes();
    if (const int status = TestSupport::runOnPrivateXDisplay(argc, argv); status >= 0) {
        return status;
    }
    // Vulkan, with the validation layer on the renderer's instance. Both
    // must be set before the first QQuickWindow.
    qputenv("QSG_RHI_BACKEND", QByteArrayLiteral("vulkan"));
    qputenv("QSG_RHI_DEBUG_LAYER", QByteArrayLiteral("1"));
    QGuiApplication app(argc, argv);
    TestVulkanValidationRender tc;
    QTEST_SET_MAIN_SOURCE_PATH
    const int rc = QTest::qExec(&tc, argc, argv);
    // A QSKIP leaves qExec at 0, which ctest reports as passed. Report a run
    // with no Vulkan device or no validation layer as skipped.
    if (rc == 0 && tc.environmentSkipped()) {
        std::fprintf(stderr, "SKIP: no Vulkan device or no validation layer, the renders were not checked\n");
        return 77;
    }
    return rc;
}

#include "test_vulkan_validation_render.moc"
