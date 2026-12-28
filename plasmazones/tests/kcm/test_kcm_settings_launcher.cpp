// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingslauncher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>

using namespace PlasmaZones;

namespace {

QString createFakeExecutable(const QTemporaryDir& dir, const QString& name, bool executable = true)
{
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return {};
    }
    file.write("#!/bin/sh\nexit 0\n");
    file.close();
    QFile::Permissions perms = QFile::ReadOwner | QFile::WriteOwner;
    if (executable) {
        perms |= QFile::ExeOwner;
    }
    if (!file.setPermissions(perms)) {
        return {};
    }
    return path;
}

} // namespace

class TestKcmSettingsLauncher : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void prefersFacetWithPlacementModuleWhenPageEmpty()
    {
        QString launchedProgram;
        QStringList launchedArgs;
        int launchCount = 0;

        KcmSettingsLauncher launcher(
            [](const QString& name) {
                if (name == QLatin1String("facet")) {
                    return QStringLiteral("/usr/bin/facet");
                }
                if (name == QLatin1String("plasmazones-settings")) {
                    return QStringLiteral("/usr/bin/plasmazones-settings");
                }
                return QString();
            },
            [&](const QString& program, const QStringList& args, const QProcessEnvironment&) {
                ++launchCount;
                launchedProgram = program;
                launchedArgs = args;
                return true;
            });

        QVERIFY(launcher.launch());
        QCOMPARE(launchCount, 1);
        QCOMPARE(launchedProgram, QStringLiteral("/usr/bin/facet"));
        QCOMPARE(launchedArgs, (QStringList{QStringLiteral("--module"), QStringLiteral("placement")}));
    }

    void prefersFacetWithPageArgumentWhenPageSet()
    {
        QString launchedProgram;
        QStringList launchedArgs;

        KcmSettingsLauncher launcher(
            [](const QString& name) {
                return name == QLatin1String("facet") ? QStringLiteral("/usr/bin/facet") : QString();
            },
            [&](const QString& program, const QStringList& args, const QProcessEnvironment&) {
                launchedProgram = program;
                launchedArgs = args;
                return true;
            });

        QVERIFY(launcher.launch(QStringLiteral("snapping")));
        QCOMPARE(launchedProgram, QStringLiteral("/usr/bin/facet"));
        QCOMPARE(launchedArgs, (QStringList{QStringLiteral("--page"), QStringLiteral("snapping")}));
    }

    void fallsBackToLegacySettingsWhenFacetMissing()
    {
        QString launchedProgram;
        QStringList launchedArgs;

        KcmSettingsLauncher launcher(
            [](const QString& name) {
                return name == QLatin1String("plasmazones-settings") ? QStringLiteral("/usr/bin/plasmazones-settings")
                                                                     : QString();
            },
            [&](const QString& program, const QStringList& args, const QProcessEnvironment&) {
                launchedProgram = program;
                launchedArgs = args;
                return true;
            });

        QVERIFY(launcher.launch());
        QCOMPARE(launchedProgram, QStringLiteral("/usr/bin/plasmazones-settings"));
        QVERIFY(launchedArgs.isEmpty());

        QVERIFY(launcher.launch(QStringLiteral("tiling")));
        QCOMPARE(launchedProgram, QStringLiteral("/usr/bin/plasmazones-settings"));
        QCOMPARE(launchedArgs, (QStringList{QStringLiteral("--page"), QStringLiteral("tiling")}));
    }

    void fallsBackToLegacySettingsWhenFacetFailsToStart()
    {
        QStringList attemptedPrograms;
        QStringList legacyArgs;

        KcmSettingsLauncher launcher(
            [](const QString& name) {
                if (name == QLatin1String("facet")) {
                    return QStringLiteral("/usr/bin/facet");
                }
                if (name == QLatin1String("plasmazones-settings")) {
                    return QStringLiteral("/usr/bin/plasmazones-settings");
                }
                return QString();
            },
            [&](const QString& program, const QStringList& args, const QProcessEnvironment&) {
                attemptedPrograms << program;
                if (program == QLatin1String("/usr/bin/facet")) {
                    return false;
                }
                legacyArgs = args;
                return true;
            });

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot start settings application")));
        QVERIFY(launcher.launch(QStringLiteral("shortcuts")));
        QCOMPARE(attemptedPrograms,
                 (QStringList{QStringLiteral("/usr/bin/facet"), QStringLiteral("/usr/bin/plasmazones-settings")}));
        QCOMPARE(legacyArgs, (QStringList{QStringLiteral("--page"), QStringLiteral("shortcuts")}));
    }

    void returnsFalseWhenNeitherBinaryExistsAndResolvesDynamically()
    {
        QTemporaryDir pathDir;
        QTemporaryDir appDir;
        QVERIFY(pathDir.isValid());
        QVERIFY(appDir.isValid());

        const bool hadPath = qEnvironmentVariableIsSet("PATH");
        const QByteArray savedPath = qgetenv("PATH");
        const auto restorePath = qScopeGuard([hadPath, &savedPath] {
            if (hadPath) {
                qputenv("PATH", savedPath);
            } else {
                qunsetenv("PATH");
            }
        });
        qputenv("PATH", QFile::encodeName(pathDir.path()));

        QString launchedProgram;
        KcmSettingsLauncher launcher(
            [&appDir](const QString& name) {
                return KcmSettingsLauncher::findExecutable(name, appDir.path());
            },
            [&](const QString& program, const QStringList&, const QProcessEnvironment&) {
                launchedProgram = program;
                return true;
            });

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Install the facet package")));
        QVERIFY(!launcher.launch());
        QVERIFY(launchedProgram.isEmpty());

        // Non-executable and directory entries must not be treated as binaries.
        QVERIFY(QDir(appDir.path()).mkdir(QStringLiteral("facet")));
        QVERIFY(KcmSettingsLauncher::findExecutable(QStringLiteral("facet"), appDir.path()).isEmpty());
        QVERIFY(QDir(appDir.path()).rmdir(QStringLiteral("facet")));

        const QString nonExec = createFakeExecutable(appDir, QStringLiteral("facet"), false);
        QVERIFY(!nonExec.isEmpty());
        QVERIFY(KcmSettingsLauncher::findExecutable(QStringLiteral("facet"), appDir.path()).isEmpty());
        QVERIFY(QFile::remove(nonExec));

        const QString appDirExec = createFakeExecutable(appDir, QStringLiteral("facet"), true);
        QVERIFY(!appDirExec.isEmpty());
        const QString foundInAppDir = KcmSettingsLauncher::findExecutable(QStringLiteral("facet"), appDir.path());
        QCOMPARE(QFileInfo(foundInAppDir).canonicalFilePath(), QFileInfo(appDirExec).canonicalFilePath());
        QVERIFY(QFile::remove(appDirExec));

        const QString installed = createFakeExecutable(pathDir, QStringLiteral("facet"), true);
        QVERIFY(!installed.isEmpty());
        QVERIFY(launcher.launch());
        QCOMPARE(QFileInfo(launchedProgram).canonicalFilePath(), QFileInfo(installed).canonicalFilePath());
    }

    void propagatesActivationTokenToChildEnvironment()
    {
        const bool hadToken = qEnvironmentVariableIsSet("XDG_ACTIVATION_TOKEN");
        const QByteArray savedToken = qgetenv("XDG_ACTIVATION_TOKEN");
        const auto restoreToken = qScopeGuard([hadToken, &savedToken] {
            if (hadToken) {
                qputenv("XDG_ACTIVATION_TOKEN", savedToken);
            } else {
                qunsetenv("XDG_ACTIVATION_TOKEN");
            }
        });

        qputenv("XDG_ACTIVATION_TOKEN", QByteArrayLiteral("inherited-token"));
        const QProcessEnvironment inherited = KcmSettingsLauncher::buildEnvironment();
        QCOMPARE(inherited.value(QStringLiteral("XDG_ACTIVATION_TOKEN")), QStringLiteral("inherited-token"));

        const QProcessEnvironment explicitToken =
            KcmSettingsLauncher::buildEnvironment(QStringLiteral("fresh-wayland-token"));
        QCOMPARE(explicitToken.value(QStringLiteral("XDG_ACTIVATION_TOKEN")), QStringLiteral("fresh-wayland-token"));

        QTemporaryDir bin;
        QVERIFY(bin.isValid());
        const QString outputFile = bin.filePath(QStringLiteral("facet-out"));
        QFile fakeFacet(bin.filePath(QStringLiteral("facet")));
        QVERIFY(fakeFacet.open(QIODevice::WriteOnly));
        fakeFacet.write("#!/bin/sh\nprintf '%s|%s\\n' \"$*\" \"$XDG_ACTIVATION_TOKEN\" > '"
                        + QFile::encodeName(outputFile) + "'\n");
        fakeFacet.close();
        QVERIFY(fakeFacet.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        const bool hadPath = qEnvironmentVariableIsSet("PATH");
        const QByteArray savedPath = qgetenv("PATH");
        const auto restorePath = qScopeGuard([hadPath, &savedPath] {
            if (hadPath) {
                qputenv("PATH", savedPath);
            } else {
                qunsetenv("PATH");
            }
        });
        qputenv("PATH", QFile::encodeName(bin.path()));

        KcmSettingsLauncher realLauncher;
        QVERIFY(realLauncher.launch(QStringLiteral("layouts"), QStringLiteral("fresh-wayland-token")));

        const auto readOutput = [&outputFile] {
            QFile file(outputFile);
            return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
        };
        QTRY_COMPARE(readOutput(), QByteArray("--page layouts|fresh-wayland-token"));
    }
};

QTEST_GUILESS_MAIN(TestKcmSettingsLauncher)
#include "test_kcm_settings_launcher.moc"
