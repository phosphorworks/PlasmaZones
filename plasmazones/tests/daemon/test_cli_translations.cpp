// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// CLI translation loading regression tests for plasmazonesd, plasmazones-editor
// and plasmazones-settings:
//   - --help and --version produce no phosphorpaths.translations noise on
//     stderr in English or German locales (and plasmazonesd produces no stderr
//     at all).
//   - Enabling phosphorpaths.translations.debug=true surfaces the trace on
//     stderr (positive control confirming stderr logging is not suppressed).
//   - Running with LANGUAGE=de loads the built catalogs and translates each
//     program's help text.

#include <QLatin1String>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QTest>

namespace {

struct CliResult
{
    int exitCode = -1;
    QProcess::ExitStatus exitStatus = QProcess::CrashExit;
    QString stdoutText;
    QString stderrText;
};

CliResult runCli(const QString& program, const QStringList& args, const QString& language,
                 const QString& loggingRules = QString())
{
    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_LOGGING_RULES"));
    env.remove(QStringLiteral("QT_LOGGING_CONF"));
    env.remove(QStringLiteral("LC_ALL"));
    env.remove(QStringLiteral("LC_CTYPE"));
    env.remove(QStringLiteral("LC_MESSAGES"));
    env.remove(QStringLiteral("LANG"));
    env.remove(QStringLiteral("LANGUAGE"));
    env.remove(QStringLiteral("QT_QPA_PLATFORMTHEME"));
    env.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    env.insert(QStringLiteral("LANGUAGE"), language);
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    env.insert(QStringLiteral("QT_FORCE_STDERR_LOGGING"), QStringLiteral("1"));
    if (!loggingRules.isEmpty()) {
        env.insert(QStringLiteral("QT_LOGGING_RULES"), loggingRules);
    }
    proc.setProcessEnvironment(env);

    proc.start(program, args);
    if (!proc.waitForStarted(10000) || !proc.waitForFinished(10000)) {
        proc.kill();
        proc.waitForFinished(3000);
        return {};
    }

    CliResult result;
    result.exitCode = proc.exitCode();
    result.exitStatus = proc.exitStatus();
    result.stdoutText = QString::fromUtf8(proc.readAllStandardOutput());
    result.stderrText = QString::fromUtf8(proc.readAllStandardError());
    return result;
}

} // namespace

class TestCliTranslations : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void daemonHelpAndVersionAreQuietAndTranslated()
    {
        const QString bin = QStringLiteral(PLASMAZONESD_BIN);

        const CliResult enHelp = runCli(bin, {QStringLiteral("--help")}, QStringLiteral("en_US"));
        QCOMPARE(enHelp.exitStatus, QProcess::NormalExit);
        QCOMPARE(enHelp.exitCode, 0);
        QVERIFY2(enHelp.stderrText.isEmpty(), qPrintable(enHelp.stderrText));
        QVERIFY2(enHelp.stdoutText.contains(QLatin1String("Window snapping, tiling and scrolling")),
                 qPrintable(enHelp.stdoutText));

        const CliResult enVersion = runCli(bin, {QStringLiteral("--version")}, QStringLiteral("en_US"));
        QCOMPARE(enVersion.exitStatus, QProcess::NormalExit);
        QCOMPARE(enVersion.exitCode, 0);
        QVERIFY2(enVersion.stderrText.isEmpty(), qPrintable(enVersion.stderrText));
        QVERIFY2(enVersion.stdoutText.contains(QLatin1String("plasmazonesd")), qPrintable(enVersion.stdoutText));

        const CliResult deHelp = runCli(bin, {QStringLiteral("--help")}, QStringLiteral("de"));
        QCOMPARE(deHelp.exitStatus, QProcess::NormalExit);
        QCOMPARE(deHelp.exitCode, 0);
        QVERIFY2(deHelp.stderrText.isEmpty(), qPrintable(deHelp.stderrText));
        QVERIFY2(deHelp.stdoutText.contains(QStringLiteral("Einrasten, Kacheln und Bildlauf für Fenster")),
                 qPrintable(deHelp.stdoutText));

        // Positive control: debug logging reaches stderr when explicitly enabled.
        const CliResult debugHelp = runCli(bin, {QStringLiteral("--help")}, QStringLiteral("en_US"),
                                           QStringLiteral("phosphorpaths.translations.debug=true"));
        QCOMPARE(debugHelp.exitStatus, QProcess::NormalExit);
        QCOMPARE(debugHelp.exitCode, 0);
        QVERIFY2(debugHelp.stderrText.contains(QLatin1String("phosphorpaths.translations")),
                 qPrintable(debugHelp.stderrText));
    }

    void editorHelpAndVersionHaveNoTranslationNoiseAndTranslate()
    {
        const QString bin = QStringLiteral(PLASMAZONES_EDITOR_BIN);

        const CliResult enHelp = runCli(bin, {QStringLiteral("--help")}, QStringLiteral("en_US"));
        QCOMPARE(enHelp.exitStatus, QProcess::NormalExit);
        QCOMPARE(enHelp.exitCode, 0);
        QVERIFY2(!enHelp.stderrText.contains(QLatin1String("phosphorpaths.translations")),
                 qPrintable(enHelp.stderrText));
        QVERIFY2(enHelp.stdoutText.contains(QLatin1String("Visual layout editor for PlasmaZones")),
                 qPrintable(enHelp.stdoutText));

        const CliResult enVersion = runCli(bin, {QStringLiteral("--version")}, QStringLiteral("en_US"));
        QCOMPARE(enVersion.exitStatus, QProcess::NormalExit);
        QCOMPARE(enVersion.exitCode, 0);
        QVERIFY2(!enVersion.stderrText.contains(QLatin1String("phosphorpaths.translations")),
                 qPrintable(enVersion.stderrText));
        QVERIFY2(enVersion.stdoutText.contains(QLatin1String("plasmazones-editor")), qPrintable(enVersion.stdoutText));

        const CliResult deHelp = runCli(bin, {QStringLiteral("--help")}, QStringLiteral("de"));
        QCOMPARE(deHelp.exitStatus, QProcess::NormalExit);
        QCOMPARE(deHelp.exitCode, 0);
        QVERIFY2(!deHelp.stderrText.contains(QLatin1String("phosphorpaths.translations")),
                 qPrintable(deHelp.stderrText));
        QVERIFY2(deHelp.stdoutText.contains(QStringLiteral("Visueller Layout-Editor für PlasmaZones")),
                 qPrintable(deHelp.stdoutText));
    }

    void settingsHelpAndVersionHaveNoTranslationNoiseAndTranslate()
    {
        const QString bin = QStringLiteral(PLASMAZONES_SETTINGS_BIN);

        const CliResult enHelp = runCli(bin, {QStringLiteral("--help")}, QStringLiteral("en_US"));
        QCOMPARE(enHelp.exitStatus, QProcess::NormalExit);
        QCOMPARE(enHelp.exitCode, 0);
        QVERIFY2(!enHelp.stderrText.contains(QLatin1String("phosphorpaths.translations")),
                 qPrintable(enHelp.stderrText));
        QVERIFY2(enHelp.stdoutText.contains(QLatin1String("PlasmaZones Settings")), qPrintable(enHelp.stdoutText));

        const CliResult enVersion = runCli(bin, {QStringLiteral("--version")}, QStringLiteral("en_US"));
        QCOMPARE(enVersion.exitStatus, QProcess::NormalExit);
        QCOMPARE(enVersion.exitCode, 0);
        QVERIFY2(!enVersion.stderrText.contains(QLatin1String("phosphorpaths.translations")),
                 qPrintable(enVersion.stderrText));
        QVERIFY2(enVersion.stdoutText.contains(QLatin1String("plasmazones-settings")),
                 qPrintable(enVersion.stdoutText));

        const CliResult deHelp = runCli(bin, {QStringLiteral("--help")}, QStringLiteral("de"));
        QCOMPARE(deHelp.exitStatus, QProcess::NormalExit);
        QCOMPARE(deHelp.exitCode, 0);
        QVERIFY2(!deHelp.stderrText.contains(QLatin1String("phosphorpaths.translations")),
                 qPrintable(deHelp.stderrText));
        QVERIFY2(deHelp.stdoutText.contains(QStringLiteral("PlasmaZones-Einstellungen")),
                 qPrintable(deHelp.stdoutText));
    }
};

QTEST_GUILESS_MAIN(TestCliTranslations)
#include "test_cli_translations.moc"
