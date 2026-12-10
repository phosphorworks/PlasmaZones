// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The direction of a geometry morph on the KWin path (PlasmaZones#110).
//
// The window-morph pack draws the morphing rect at screen positions that it
// reconstructs from vTexCoord, and vTexCoord is Y-down only when the texcoord
// orientation define matches the KWin that runs the effect. With the wrong
// define, every screen position is mirrored about the output's horizontal
// center: a window that moves up animates down, and it still lands in the
// right place, because the leg ends and the plain window paint takes over.
//
// This test draws the KWin variant of the pack over a quad with the
// texcoords that KWin 6.8.4's OffscreenData gives (bottom-up), with the define
// that offscreenorientation.h chooses for a running 6.8.4 and an effect built
// against 6.8.3 (which says top-down). It reads the pixels back at the start of
// a leg that moves a window from the bottom half to the top half of the output,
// and checks that the window is drawn in the bottom half, where it departs.
// The mirrored control row pins that the define decides the result, so the
// test cannot pass with either define.
//
// Skips when no desktop OpenGL >= 4.5 offscreen context is available, like
// test_animation_shader_kwin_bake.

#include "offscreenorientation.h"
#include "plasmazoneseffect/revealmask.h"

#include <PhosphorAnimation/AnimationShaderRegistry.h>
#include <PhosphorShaders/ShaderEntryPoint.h>
#include <PhosphorShaders/ShaderIncludeResolver.h>
#include <PhosphorShaders/ShaderParamPreamble.h>

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QSurfaceFormat>
#include <QTest>

#include <memory>

using PhosphorAnimationShaders::AnimationShaderEffect;
using PhosphorAnimationShaders::AnimationShaderRegistry;

namespace {
// A portrait output, as on the report, scaled down: the top half and the
// bottom half are the two zones of the leg.
constexpr int OutputW = 64;
constexpr int OutputH = 128;
} // namespace

class TestWindowMorphDirection : public QObject
{
    Q_OBJECT

    QOffscreenSurface* m_surface = nullptr;
    QOpenGLContext* m_ctx = nullptr;
    bool m_glReady = false;

    static QString packDir()
    {
        return QStringLiteral(PHOSPHOR_ANIMATION_PACKS_DIR "/window-morph");
    }

    static AnimationShaderEffect loadEffect()
    {
        const QString dir = packDir();
        QFile f(dir + QStringLiteral("/metadata.json"));
        if (!f.open(QIODevice::ReadOnly)) {
            return {};
        }
        AnimationShaderEffect eff = AnimationShaderEffect::fromJson(QJsonDocument::fromJson(f.readAll()).object());
        eff.sourceDir = dir;
        eff.fragmentShaderPath = dir + QStringLiteral("/effect.frag");
        eff.vertexShaderPath = dir + QStringLiteral("/effect.vert");
        return eff;
    }

    // The KWin variant of one stage, assembled as test_animation_shader_kwin_bake
    // and the effect assemble it.
    static QString kwinStage(const AnimationShaderEffect& eff, PhosphorShaders::ShaderStage stage,
                             const QString& extraDefines, QString* error)
    {
        const bool fragment = stage == PhosphorShaders::ShaderStage::Fragment;
        const QString path = fragment ? eff.fragmentShaderPath : eff.vertexShaderPath;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            *error = QStringLiteral("cannot read ") + path;
            return {};
        }
        QString src = QString::fromUtf8(file.readAll());
        if (fragment) {
            src = PhosphorShaders::assembleEntryPoint(src, AnimationShaderRegistry::animationEntryPrologue(),
                                                      AnimationShaderRegistry::animationEntryCandidates());
        }
        const QStringList includePaths = {QStringLiteral(PHOSPHOR_ANIMATION_PACKS_DIR "/shared")};
        src = PhosphorShaders::ShaderIncludeResolver::expandIncludes(src, QFileInfo(path).absolutePath(), includePaths,
                                                                     error);
        if (src.isEmpty()) {
            return {};
        }
        src = PhosphorShaders::spliceAfterVersion(src, AnimationShaderRegistry::paramPreamble(eff));
        if (fragment) {
            src = PhosphorShaders::spliceAfterVersion(
                src,
                QStringLiteral("vec4 phosphorFinalizeColor(vec4 c) { return c; }\n"
                               "#define PHOSPHOR_FINALIZE_COLOR(c) phosphorFinalizeColor(c)\n")
                    + PlasmaZones::RevealMask::glsl());
        }
        return PhosphorShaders::kwinCompositorSource(src, stage, extraDefines);
    }

    GLuint compile(GLenum type, const QString& source, QString* log)
    {
        QOpenGLExtraFunctions* f = m_ctx->extraFunctions();
        const GLuint sh = f->glCreateShader(type);
        const QByteArray bytes = source.toUtf8();
        const char* ptr = bytes.constData();
        const GLint len = bytes.size();
        f->glShaderSource(sh, 1, &ptr, &len);
        f->glCompileShader(sh);
        GLint ok = 0;
        f->glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            QByteArray buf(4096, '\0');
            f->glGetShaderInfoLog(sh, buf.size(), nullptr, buf.data());
            *log = QString::fromUtf8(buf.constData());
            f->glDeleteShader(sh);
            return 0;
        }
        return sh;
    }

    // Draws the leg at progress @p t with the texcoords of a KWin whose
    // OffscreenData gives @p kwinTopDown texcoords, and the shader built with
    // the define for @p shaderTopDown. Returns the output, top row first.
    QImage drawLeg(float t, bool kwinTopDown, bool shaderTopDown, QString* error)
    {
        const AnimationShaderEffect eff = loadEffect();
        if (!eff.isValid()) {
            *error = QStringLiteral("cannot load the window-morph pack");
            return {};
        }
        const QString defines = shaderTopDown ? PhosphorShaders::kwinTopDownTexcoordsDefine() : QString();
        const QString vsrc = kwinStage(eff, PhosphorShaders::ShaderStage::Vertex, defines, error);
        const QString fsrc = kwinStage(eff, PhosphorShaders::ShaderStage::Fragment, defines, error);
        if (vsrc.isEmpty() || fsrc.isEmpty()) {
            return {};
        }
        QOpenGLExtraFunctions* f = m_ctx->extraFunctions();
        const GLuint vs = compile(GL_VERTEX_SHADER, vsrc, error);
        const GLuint fs = vs ? compile(GL_FRAGMENT_SHADER, fsrc, error) : 0;
        if (!vs || !fs) {
            return {};
        }
        const GLuint prog = f->glCreateProgram();
        f->glAttachShader(prog, vs);
        f->glAttachShader(prog, fs);
        // KWin's attribute locations (VA_Position, VA_TexCoord).
        f->glBindAttribLocation(prog, 0, "position");
        f->glBindAttribLocation(prog, 1, "texCoord");
        f->glLinkProgram(prog);
        f->glDeleteShader(vs);
        f->glDeleteShader(fs);
        GLint linked = 0;
        f->glGetProgramiv(prog, GL_LINK_STATUS, &linked);
        if (!linked) {
            QByteArray buf(4096, '\0');
            f->glGetProgramInfoLog(prog, buf.size(), nullptr, buf.data());
            *error = QString::fromUtf8(buf.constData());
            f->glDeleteProgram(prog);
            return {};
        }

        GLuint fbo = 0;
        GLuint color = 0;
        f->glGenFramebuffers(1, &fbo);
        f->glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        f->glGenRenderbuffers(1, &color);
        f->glBindRenderbuffer(GL_RENDERBUFFER, color);
        f->glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, OutputW, OutputH);
        f->glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
        f->glViewport(0, 0, OutputW, OutputH);
        f->glClearColor(0, 0, 0, 0);
        f->glClear(GL_COLOR_BUFFER_BIT);

        // The window's content: one opaque white texel.
        GLuint tex = 0;
        f->glGenTextures(1, &tex);
        f->glActiveTexture(GL_TEXTURE0);
        f->glBindTexture(GL_TEXTURE_2D, tex);
        const quint32 white = 0xffffffffu;
        f->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &white);
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

        f->glUseProgram(prog);
        // Logical pixels, Y down, to clip space, as KWin's projection does.
        QMatrix4x4 mvp;
        mvp.ortho(0, OutputW, OutputH, 0, -1, 1);
        f->glUniformMatrix4fv(f->glGetUniformLocation(prog, "modelViewProjectionMatrix"), 1, GL_FALSE, mvp.constData());
        // The leg: from the bottom half up to the top half. The window is
        // committed at the top half, so its origin and its offset in the
        // output are those of the top half, and the output origin they give
        // is (0, 0).
        const QRectF from(0, OutputH / 2, OutputW, OutputH / 2);
        const QRectF to(0, 0, OutputW, OutputH / 2);
        f->glUniform4f(f->glGetUniformLocation(prog, "iFromRect"), from.x(), from.y(), from.width(), from.height());
        f->glUniform4f(f->glGetUniformLocation(prog, "iToRect"), to.x(), to.y(), to.width(), to.height());
        f->glUniform1f(f->glGetUniformLocation(prog, "iTime"), t);
        f->glUniform2f(f->glGetUniformLocation(prog, "iResolution"), OutputW, OutputH);
        f->glUniform4f(f->glGetUniformLocation(prog, "iSurfaceScreenPos"), to.x(), to.y(), OutputW, OutputH);
        f->glUniform2f(f->glGetUniformLocation(prog, "iAnchorPosInFbo"), to.x(), to.y());
        f->glUniform2f(f->glGetUniformLocation(prog, "iAnchorSize"), to.width(), to.height());
        f->glUniform4f(f->glGetUniformLocation(prog, "iAnchorRectInTexture"), 0, 0, 1, 1);
        f->glUniform4f(f->glGetUniformLocation(prog, "iLayerRectInTexture"), 0, 0, 1, 1);
        f->glUniform1f(f->glGetUniformLocation(prog, "iWindowOpacity"), 1.0f);
        f->glUniform1i(f->glGetUniformLocation(prog, "uTexture0"), 0);

        // The output-spanning quad. Its texcoords run as OffscreenData gives
        // them: top-down puts v = 0 at the top edge, bottom-up at the bottom.
        const float vTop = kwinTopDown ? 0.0f : 1.0f;
        const float vBottom = 1.0f - vTop;
        const float verts[] = {
            0,
            0,
            0,
            vTop, // top left
            float(OutputW),
            0,
            1,
            vTop, // top right
            0,
            float(OutputH),
            0,
            vBottom, // bottom left
            float(OutputW),
            float(OutputH),
            1,
            vBottom, // bottom right
        };
        GLuint vao = 0;
        GLuint vbo = 0;
        f->glGenVertexArrays(1, &vao);
        f->glBindVertexArray(vao);
        f->glGenBuffers(1, &vbo);
        f->glBindBuffer(GL_ARRAY_BUFFER, vbo);
        f->glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
        f->glEnableVertexAttribArray(0);
        f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
        f->glEnableVertexAttribArray(1);
        f->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                                 reinterpret_cast<const void*>(2 * sizeof(float)));
        f->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        f->glDeleteBuffers(1, &vbo);
        f->glDeleteVertexArrays(1, &vao);
        f->glDeleteTextures(1, &tex);
        f->glDeleteProgram(prog);
        // glReadPixels returns the bottom row first (clip-space -Y), so the
        // rows are mirrored into an image whose first row is the top edge.
        QImage bottomFirst(OutputW, OutputH, QImage::Format_RGBA8888);
        f->glReadPixels(0, 0, OutputW, OutputH, GL_RGBA, GL_UNSIGNED_BYTE, bottomFirst.bits());
        f->glBindFramebuffer(GL_FRAMEBUFFER, 0);
        f->glDeleteRenderbuffers(1, &color);
        f->glDeleteFramebuffers(1, &fbo);
        return bottomFirst.flipped(Qt::Vertical);
    }

    // The share of opaque pixels in the rows [@p y0, @p y1).
    static qreal coverage(const QImage& img, int y0, int y1)
    {
        int hit = 0;
        for (int y = y0; y < y1; ++y) {
            for (int x = 0; x < img.width(); ++x) {
                hit += qAlpha(img.pixel(x, y)) > 127 ? 1 : 0;
            }
        }
        return qreal(hit) / qreal((y1 - y0) * img.width());
    }

private Q_SLOTS:
    void initTestCase()
    {
        QSurfaceFormat fmt;
        fmt.setRenderableType(QSurfaceFormat::OpenGL);
        fmt.setProfile(QSurfaceFormat::CoreProfile);
        fmt.setVersion(4, 5);
        m_surface = new QOffscreenSurface;
        m_surface->setFormat(fmt);
        m_surface->create();
        if (!m_surface->isValid()) {
            return;
        }
        m_ctx = new QOpenGLContext;
        m_ctx->setFormat(fmt);
        if (!m_ctx->create() || !m_ctx->makeCurrent(m_surface)) {
            return;
        }
        const QPair<int, int> v = m_ctx->format().version();
        if (m_ctx->isOpenGLES() || v.first < 4 || (v.first == 4 && v.second < 5)) {
            m_ctx->doneCurrent();
            return;
        }
        m_glReady = true;
    }

    void cleanupTestCase()
    {
        if (m_ctx && m_ctx->isValid()) {
            m_ctx->doneCurrent();
        }
        delete m_ctx;
        m_ctx = nullptr;
        if (m_surface) {
            m_surface->destroy();
        }
        delete m_surface;
        m_surface = nullptr;
    }

    // The case of the report: an effect built against KWin 6.8.3, whose build
    // value says top-down, runs in KWin 6.8.4, which gives bottom-up texcoords.
    // At the start of a leg up, the window is drawn where it departs (the
    // bottom half), not mirrored into the top half.
    void moveUp_startsAtTheBottom_onKwin684_withEffectBuiltAgainst683()
    {
        if (!m_glReady) {
            QSKIP("no desktop OpenGL >= 4.5 offscreen context available");
        }
        QVERIFY(m_ctx->makeCurrent(m_surface));
        const bool builtTopDown = PlasmaZones::OffscreenOrientation::topDownForVersion(u"6.8.3").value();
        QVERIFY(builtTopDown);
        const bool shaderTopDown = PlasmaZones::OffscreenOrientation::topDown(u"6.8.4", builtTopDown);
        QString error;
        const QImage start = drawLeg(0.0f, /*kwinTopDown=*/false, shaderTopDown, &error);
        QVERIFY2(!start.isNull(), qPrintable(error));
        QCOMPARE_GT(coverage(start, OutputH / 2 + 2, OutputH), 0.95);
        QCOMPARE_LT(coverage(start, 0, OutputH / 2 - 2), 0.05);

        // Early in the leg the window has moved UP: its top edge is above the
        // output's center, and the bottom rows are free again.
        const QImage early = drawLeg(0.25f, false, shaderTopDown, &error);
        QVERIFY2(!early.isNull(), qPrintable(error));
        QCOMPARE_GT(coverage(early, OutputH / 2 - OutputH / 8 + 2, OutputH / 2), 0.95);
        QCOMPARE_LT(coverage(early, OutputH - OutputH / 8 + 2, OutputH), 0.05);
    }

    // The same leg on KWin 6.8.0 to 6.8.3, which gives top-down texcoords.
    void moveUp_startsAtTheBottom_onKwin683()
    {
        if (!m_glReady) {
            QSKIP("no desktop OpenGL >= 4.5 offscreen context available");
        }
        QVERIFY(m_ctx->makeCurrent(m_surface));
        const bool shaderTopDown = PlasmaZones::OffscreenOrientation::topDown(u"6.8.3", false);
        QString error;
        const QImage start = drawLeg(0.0f, /*kwinTopDown=*/true, shaderTopDown, &error);
        QVERIFY2(!start.isNull(), qPrintable(error));
        QCOMPARE_GT(coverage(start, OutputH / 2 + 2, OutputH), 0.95);
        QCOMPARE_LT(coverage(start, 0, OutputH / 2 - 2), 0.05);
    }

    // The control: the define of the build (top-down) on KWin 6.8.4 draws the
    // start of the leg mirrored into the top half, which is the defect of the
    // report. If this stops holding, the rows above no longer test anything.
    void control_buildValueOnKwin684_isMirrored()
    {
        if (!m_glReady) {
            QSKIP("no desktop OpenGL >= 4.5 offscreen context available");
        }
        QVERIFY(m_ctx->makeCurrent(m_surface));
        QString error;
        const QImage start = drawLeg(0.0f, /*kwinTopDown=*/false, /*shaderTopDown=*/true, &error);
        QVERIFY2(!start.isNull(), qPrintable(error));
        QCOMPARE_GT(coverage(start, 0, OutputH / 2 - 2), 0.95);
        QCOMPARE_LT(coverage(start, OutputH / 2 + 2, OutputH), 0.05);
    }
};

QTEST_MAIN(TestWindowMorphDirection)
#include "test_window_morph_direction.moc"
