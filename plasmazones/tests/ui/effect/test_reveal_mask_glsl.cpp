// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_reveal_mask_glsl.cpp
 * @brief The reveal mask of the Revealed Focused mode
 *        (plasmazoneseffect/revealmask.h) compiles in the dialects KWin
 *        compiles the window-animation stage in: GLSL ES 3.00 (KWin 6.8, also
 *        on a desktop context) and GLSL 1.40 (a KWin 6.7 desktop context). A
 *        compile error there is swallowed at run time and turns every window
 *        animation flat gray, and test_animation_shader_kwin_bake, which
 *        compiles the mask with every pack, needs a desktop OpenGL context
 *        that a headless run does not have. This test needs only glslang.
 *
 * The shader around the mask has the shape of KWin's stage: KWin's version
 * and precision lines, a stand-in for the color-management finalize block,
 * the mask, then a pack's main() that writes fragColor through
 * PHOSPHOR_FINALIZE_COLOR with vTexCoord and surfaceColor() in scope.
 *
 * covers.glsl of phosphor-shader-packs, for a pack that handles the covers
 * itself, compiles in the same dialects beside the mask, and in the Vulkan
 * dialect with the uniform block of animation_uniforms.glsl.
 */

#include "plasmazoneseffect/revealmask.h"

#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace {

// The main() of a pack that handles the covers itself: it shows a tile that no
// cover touches as it is.
const QString CoversMain = QStringLiteral(
    "    vec2 v[12];\n"
    "    for (int i = 0; i < 12; ++i) v[i] = vTexCoord + vec2(float(i), float(i * i));\n"
    "    if (iCoverCount > 0 && !coverTouchesPolygon(v, 6)) c = surfaceColor(vTexCoord);\n");

QString coversInclude()
{
    QFile file(QStringLiteral(PHOSPHOR_ANIMATION_PACKS_DIR "/shared/covers.glsl"));
    return file.open(QIODevice::ReadOnly | QIODevice::Text) ? QString::fromUtf8(file.readAll()) : QString();
}

QString shaderFor(const QString& versionLines, bool packHandlesCovers)
{
    return versionLines
        + QStringLiteral(
               "#define PHOSPHOR_KWIN\n"
               "vec4 phosphorFinalizeColor(vec4 c) { return c; }\n"
               "#define PHOSPHOR_FINALIZE_COLOR(c) phosphorFinalizeColor(c)\n")
        + PlasmaZones::RevealMask::glsl() + (packHandlesCovers ? coversInclude() : QString())
        + QStringLiteral(
               "uniform sampler2D uTexture0;\n"
               "in vec2 vTexCoord;\n"
               "out vec4 fragColor;\n"
               "vec4 surfaceColor(vec2 uv) { return texture(uTexture0, uv); }\n"
               "void main() {\n"
               "    vec4 c = surfaceColor(vTexCoord) * 0.5;\n")
        + (packHandlesCovers ? CoversMain : QString())
        + QStringLiteral(
               "    fragColor = PHOSPHOR_FINALIZE_COLOR(c);\n"
               "}\n");
}

/// Runs glslang on @p source with @p arguments, and gives its output. An empty
/// @p error means that the shader compiles.
QString runGlslang(const QString& source, const QStringList& arguments, QString* error)
{
    QString glslang = QStandardPaths::findExecutable(QStringLiteral("glslangValidator"));
    if (glslang.isEmpty()) {
        glslang = QStandardPaths::findExecutable(QStringLiteral("glslang"));
    }
    if (glslang.isEmpty()) {
        *error = QStringLiteral("glslangValidator or glslang is not on PATH");
        return QString();
    }
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("mask.frag"));
    QFile file(path);
    if (!dir.isValid() || !file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        *error = QStringLiteral("cannot write the shader");
        return QString();
    }
    file.write(source.toUtf8());
    file.close();

    QProcess process;
    process.setWorkingDirectory(dir.path());
    process.start(glslang, arguments + QStringList{path});
    const bool finished = process.waitForFinished(30000);
    const QString output = QString::fromUtf8(process.readAllStandardOutput() + process.readAllStandardError());
    if (!finished || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        *error = output.isEmpty() ? process.errorString() : output;
    }
    return output;
}

} // namespace

class TestRevealMaskGlsl : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void compiles_data()
    {
        QTest::addColumn<QString>("versionLines");
        QTest::addColumn<bool>("packHandlesCovers");
        const QString gles = QStringLiteral("#version 300 es\nprecision highp float;\n");
        const QString desktop = QStringLiteral("#version 140\n");
        QTest::newRow("gles-300") << gles << false;
        QTest::newRow("glsl-140") << desktop << false;
        QTest::newRow("gles-300, pack handles covers") << gles << true;
        QTest::newRow("glsl-140, pack handles covers") << desktop << true;
    }

    void compiles()
    {
        QFETCH(QString, versionLines);
        QFETCH(bool, packHandlesCovers);
        QVERIFY2(!coversInclude().isEmpty(), "covers.glsl is not in the animation packs");
        QString error;
        runGlslang(shaderFor(versionLines, packHandlesCovers), {}, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }

    // Without PHOSPHOR_KWIN, covers.glsl reads the two members of the uniform
    // block. Their offsets are the ones that AnimationUniformExtension writes.
    void coversCompileWithTheUniformBlock()
    {
        const QString source = QStringLiteral(
                                   "#version 450\n"
                                   "#extension GL_GOOGLE_include_directive : require\n"
                                   "#include <animation_uniforms.glsl>\n"
                                   "#include <covers.glsl>\n"
                                   "layout(location = 0) in vec2 vTexCoord;\n"
                                   "layout(location = 0) out vec4 fragColor;\n"
                                   "void main() {\n"
                                   "    vec4 c = surfaceColor(vTexCoord) * 0.5;\n")
            + CoversMain
            + QStringLiteral("    fragColor = PHOSPHOR_FINALIZE_COLOR(c);\n"
                             "}\n");
        QString error;
        const QString output = runGlslang(
            source,
            {QStringLiteral("-V"), QStringLiteral("-q"), QStringLiteral("-I" PHOSPHOR_ANIMATION_PACKS_DIR "/shared")},
            &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY2(output.contains(QStringLiteral("iCoverCount: offset 1440,")), qPrintable(output));
        QVERIFY2(output.contains(QStringLiteral("iCoverRects: offset 1456,"))
                     || output.contains(QStringLiteral("iCoverRects[0]: offset 1456,")),
                 qPrintable(output));
    }

    // The uniform array has one entry for each cover the effect uploads.
    void declaresOneRectForEachCover()
    {
        const QString block = PlasmaZones::RevealMask::glsl();
        QVERIFY(block.contains(
            QStringLiteral("uniform vec4 pzCoverRects[%1];").arg(PlasmaZones::RaiseDecisions::MaxRevealCovers)));
        QCOMPARE(PlasmaZones::RevealMask::rectUniformName(2), QByteArrayLiteral("pzCoverRects[2]"));
        QVERIFY(coversInclude().contains(
            QStringLiteral("uniform vec4 iCoverRects[%1];").arg(PlasmaZones::RaiseDecisions::MaxRevealCovers)));
        QCOMPARE(PlasmaZones::RevealMask::packRectUniformName(2), QByteArrayLiteral("iCoverRects[2]"));
    }
};

QTEST_GUILESS_MAIN(TestRevealMaskGlsl)
#include "test_reveal_mask_glsl.moc"
