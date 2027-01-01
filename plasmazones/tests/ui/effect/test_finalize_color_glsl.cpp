// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_finalize_color_glsl.cpp
 * @brief The color conversion of the packs (plasmazoneseffect/finalizecolor.h)
 *        compiles in the dialects of KWin, GLSL ES 3.00 and GLSL 1.40, and
 *        gives the right colors.
 *
 * A stand-in with the functions of KWin's colormanagement.glsl that the block
 * calls takes the place of the include. It knows an sRGB source with white at
 * 200 nits, and a target that holds nits. As in KWin, its doTonemapping() clips
 * to the peak of the source.
 */

#include "plasmazoneseffect/finalizecolor.h"

#include <QFile>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QVector4D>

#include <array>
#include <cmath>
#include <memory>

namespace {

constexpr float White = 200.0f;

QString blockWithoutKWin()
{
    const QString include = QStringLiteral("#include \"colormanagement.glsl\"\n");
    QString block = PlasmaZones::FinalizeColor::glsl();
    if (block.count(include) != 1) {
        return {};
    }
    return block.replace(
        include,
        QStringLiteral("uniform mat4 colorimetryTransform;\n"
                       "uniform int sourceNamedTransferFunction;\n"
                       "uniform vec2 sourceTransferFunctionParams;\n"
                       "uniform float destinationReferenceLuminance;\n"
                       "uniform float maxTonemappingLuminance;\n"
                       "vec4 encodingToNits(vec4 c, int transfer, float offset, float scale) {\n"
                       "    vec3 v = c.rgb / max(c.a, 0.001);\n"
                       "    vec3 high = pow((v + 0.055) / 1.055, vec3(2.4));\n"
                       "    vec3 linear = mix(high, v / 12.92, vec3(lessThanEqual(v, vec3(0.04045))));\n"
                       "    return vec4((linear * scale + vec3(offset)) * c.a, c.a);\n"
                       "}\n"
                       "vec3 doTonemapping(vec3 c) { return clamp(c, vec3(0.0), vec3(maxTonemappingLuminance)); }\n"
                       "vec4 nitsToDestinationEncoding(vec4 c) { return c; }\n"));
}

QString shaderFor(const QString& versionLines)
{
    return versionLines + blockWithoutKWin()
        + QStringLiteral(
               "uniform vec4 packColor;\n"
               "out vec4 fragColor;\n"
               "void main() { fragColor = PHOSPHOR_FINALIZE_COLOR(packColor); }\n");
}

/// The nits of an sRGB value.
float nitsOf(float srgb)
{
    return White * (srgb <= 0.04045f ? srgb / 12.92f : std::pow((srgb + 0.055f) / 1.055f, 2.4f));
}

/// The sRGB value of light that is @p light times white.
float srgbOf(float light)
{
    return light <= 0.0031308f ? light * 12.92f : 1.055f * std::pow(light, 1.0f / 2.4f) - 0.055f;
}

} // namespace

class TestFinalizeColorGlsl : public QObject
{
    Q_OBJECT

    std::unique_ptr<QOffscreenSurface> m_surface;
    std::unique_ptr<QOpenGLContext> m_context;
    GLuint m_program = 0;
    GLuint m_framebuffer = 0;
    GLuint m_texture = 0;

    GLuint compiled(GLenum type, const QByteArray& source, QByteArray* log)
    {
        QOpenGLExtraFunctions* const f = m_context->extraFunctions();
        const GLuint shader = f->glCreateShader(type);
        const char* text = source.constData();
        f->glShaderSource(shader, 1, &text, nullptr);
        f->glCompileShader(shader);
        GLint ok = 0;
        f->glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            log->resize(4096);
            f->glGetShaderInfoLog(shader, log->size(), nullptr, log->data());
        }
        return shader;
    }

    /// What the target gets for the premultiplied color @p color of a pack.
    QVector4D finalized(const QVector4D& color, float peak)
    {
        QOpenGLExtraFunctions* const f = m_context->extraFunctions();
        f->glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
        f->glViewport(0, 0, 1, 1);
        f->glUseProgram(m_program);
        f->glUniform4f(f->glGetUniformLocation(m_program, "packColor"), color.x(), color.y(), color.z(), color.w());
        f->glUniform1f(f->glGetUniformLocation(m_program, PlasmaZones::FinalizeColor::PeakUniform), peak);
        f->glDrawArrays(GL_TRIANGLES, 0, 3);
        QVector4D result;
        f->glReadPixels(0, 0, 1, 1, GL_RGBA, GL_FLOAT, &result);
        return result;
    }

    static bool isNear(float value, float expected)
    {
        return std::abs(value - expected) <= 0.5f;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGL);
        format.setProfile(QSurfaceFormat::CoreProfile);
        format.setVersion(3, 3);
        m_surface = std::make_unique<QOffscreenSurface>();
        m_surface->setFormat(format);
        m_surface->create();
        auto context = std::make_unique<QOpenGLContext>();
        context->setFormat(format);
        if (!m_surface->isValid() || !context->create() || !context->makeCurrent(m_surface.get())
            || context->isOpenGLES() || context->format().version() < qMakePair(3, 3)) {
            return;
        }
        m_context = std::move(context);
        QOpenGLExtraFunctions* const f = m_context->extraFunctions();
        QByteArray log;
        const GLuint vertex = compiled(GL_VERTEX_SHADER,
                                       "#version 330 core\n"
                                       "void main() {\n"
                                       "    gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0,\n"
                                       "                       gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0);\n"
                                       "}\n",
                                       &log);
        const GLuint fragment =
            compiled(GL_FRAGMENT_SHADER, shaderFor(QStringLiteral("#version 330 core\n")).toUtf8(), &log);
        QVERIFY2(log.isEmpty(), log.constData());
        m_program = f->glCreateProgram();
        f->glAttachShader(m_program, vertex);
        f->glAttachShader(m_program, fragment);
        f->glLinkProgram(m_program);
        f->glDeleteShader(vertex);
        f->glDeleteShader(fragment);
        GLint ok = 0;
        f->glGetProgramiv(m_program, GL_LINK_STATUS, &ok);
        QVERIFY(ok);
        GLuint vao = 0;
        f->glGenVertexArrays(1, &vao);
        f->glBindVertexArray(vao);
        f->glGenTextures(1, &m_texture);
        f->glBindTexture(GL_TEXTURE_2D, m_texture);
        f->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 1, 1, 0, GL_RGBA, GL_FLOAT, nullptr);
        f->glGenFramebuffers(1, &m_framebuffer);
        f->glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
        f->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texture, 0);
        QCOMPARE(f->glCheckFramebufferStatus(GL_FRAMEBUFFER), GLenum(GL_FRAMEBUFFER_COMPLETE));
        f->glUseProgram(m_program);
        const std::array<float, 16> identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        f->glUniformMatrix4fv(f->glGetUniformLocation(m_program, "colorimetryTransform"), 1, GL_FALSE, identity.data());
        f->glUniform2f(f->glGetUniformLocation(m_program, "sourceTransferFunctionParams"), 0.0f, White);
        f->glUniform1f(f->glGetUniformLocation(m_program, "destinationReferenceLuminance"), White);
        f->glUniform1f(f->glGetUniformLocation(m_program, "maxTonemappingLuminance"), White);
    }

    void cleanupTestCase()
    {
        if (m_context) {
            m_context->doneCurrent();
        }
    }

    void compiles_data()
    {
        QTest::addColumn<QString>("versionLines");
        QTest::newRow("gles-300") << QStringLiteral("#version 300 es\nprecision highp float;\n");
        QTest::newRow("glsl-140") << QStringLiteral("#version 140\n");
    }

    void compiles()
    {
        QFETCH(const QString, versionLines);
        QString glslang = QStandardPaths::findExecutable(QStringLiteral("glslangValidator"));
        if (glslang.isEmpty()) {
            glslang = QStandardPaths::findExecutable(QStringLiteral("glslang"));
        }
        QVERIFY2(!glslang.isEmpty(), "glslangValidator or glslang is not on PATH");
        QVERIFY(!blockWithoutKWin().isEmpty());
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("finalize.frag"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        file.write(shaderFor(versionLines).toUtf8());
        file.close();
        QProcess process;
        process.start(glslang, {path});
        QVERIFY(process.waitForFinished(30000));
        const QString output = QString::fromUtf8(process.readAllStandardOutput() + process.readAllStandardError());
        QVERIFY2(process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0, qPrintable(output));
    }

    void anSdrOutputGetsTheColorsOfKWin_data()
    {
        QTest::addColumn<float>("peak");
        QTest::newRow("the peak of SDR") << 1.0f;
        QTest::newRow("a peak that nothing set") << 0.0f;
    }

    void anSdrOutputGetsTheColorsOfKWin()
    {
        if (!m_context) {
            QSKIP("no desktop OpenGL 3.3 context");
        }
        QFETCH(const float, peak);
        const QVector4D opaque = finalized({0.5f, 1.0f, 0.0f, 1.0f}, peak);
        QVERIFY(isNear(opaque.x(), nitsOf(0.5f)) && isNear(opaque.y(), White) && isNear(opaque.z(), 0.0f));
        // KWin takes a glow above alpha as a very bright color, and clips it at white.
        QVERIFY(isNear(finalized({0.5f, 0.5f, 0.5f, 0.1f}, peak).x(), White));
        QVERIFY(isNear(finalized({2.0f, 2.0f, 2.0f, 1.0f}, peak).x(), White));
    }

    void anHdrOutputShowsAGlowAboveWhite()
    {
        if (!m_context) {
            QSKIP("no desktop OpenGL 3.3 context");
        }
        constexpr float peak = 4.0f;
        // Content keeps its color.
        const QVector4D opaque = finalized({0.5f, 1.0f, 0.0f, 1.0f}, peak);
        QVERIFY(isNear(opaque.x(), nitsOf(0.5f)) && isNear(opaque.y(), White) && isNear(opaque.z(), 0.0f));
        const QVector4D translucent = finalized({0.25f, 0.5f, 0.0f, 0.5f}, peak);
        QVERIFY(isNear(translucent.x(), 0.5f * nitsOf(0.5f)) && isNear(translucent.y(), 0.5f * White));
        QCOMPARE(translucent.w(), 0.5f);
        // The brightest glow of a pack, outputPeak(), is exactly as bright as the output can show.
        const float brightest = 1.0f + srgbOf(peak - 1.0f);
        QVERIFY(isNear(finalized({brightest, brightest, brightest, 1.0f}, peak).x(), peak * White));
        QVERIFY(isNear(finalized({9.0f, 9.0f, 9.0f, 1.0f}, peak).x(), peak * White));
    }

    void aGlowHasNoBrightEdge()
    {
        if (!m_context) {
            QSKIP("no desktop OpenGL 3.3 context");
        }
        // The same glow with less and less coverage only loses the part that covers.
        float last = finalized({0.5f, 0.5f, 0.5f, 0.5f}, 4.0f).x();
        for (const float alpha : {0.4f, 0.3f, 0.2f, 0.1f, 0.01f, 0.0f}) {
            const float now = finalized({0.5f, 0.5f, 0.5f, alpha}, 4.0f).x();
            QVERIFY2(now <= last + 0.5f, qPrintable(QStringLiteral("%1 nits after %2").arg(now).arg(last)));
            last = now;
        }
        QVERIFY(isNear(last, nitsOf(0.5f)));
    }
};

QTEST_MAIN(TestFinalizeColorGlsl)
#include "test_finalize_color_glsl.moc"
