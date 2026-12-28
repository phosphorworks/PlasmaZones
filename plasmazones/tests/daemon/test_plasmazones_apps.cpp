// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/plasmazonesapps.h"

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

class TestPlasmaZonesApps : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void openEditorLaunchesWithLayoutAndScreen()
    {
        QString launchedProgram;
        QStringList launchedArgs;
        int launchCount = 0;

        PlasmaZonesApps apps(
            [&](const QString& program, const QStringList& args, const QProcessEnvironment&) {
                ++launchCount;
                launchedProgram = program;
                launchedArgs = args;
                return true;
            },
            []() {
                return QStringLiteral("/usr/bin/mullion");
            });

        IHostApps::EditorRequest request;
        request.layoutId = QStringLiteral("{11111111-2222-3333-4444-555555555555}");
        request.screenId = QStringLiteral("DP-1");

        QVERIFY(apps.openEditor(request));
        QCOMPARE(launchCount, 1);
        QCOMPARE(launchedProgram, QStringLiteral("/usr/bin/mullion"));
        QCOMPARE(launchedArgs,
                 (QStringList{QStringLiteral("--layout"), QStringLiteral("{11111111-2222-3333-4444-555555555555}"),
                              QStringLiteral("--screen"), QStringLiteral("DP-1")}));
    }

    void openEditorLaunchesWithScrollingTemplate()
    {
        QStringList launchedArgs;
        PlasmaZonesApps apps(
            [&](const QString&, const QStringList& args, const QProcessEnvironment&) {
                launchedArgs = args;
                return true;
            },
            []() {
                return QStringLiteral("/usr/bin/mullion");
            });

        IHostApps::EditorRequest request;
        request.scrollingTemplateId = QStringLiteral("wide-three-column");
        request.layoutId = QStringLiteral("ignored-layout");
        request.screenId = QStringLiteral("DP-2");

        QVERIFY(apps.openEditor(request));
        QCOMPARE(launchedArgs,
                 (QStringList{QStringLiteral("--scrolling-template"), QStringLiteral("wide-three-column")}));
    }

    void openEditorLaunchesWithNewScrollingTemplate()
    {
        QStringList launchedArgs;
        PlasmaZonesApps apps(
            [&](const QString&, const QStringList& args, const QProcessEnvironment&) {
                launchedArgs = args;
                return true;
            },
            []() {
                return QStringLiteral("/usr/bin/mullion");
            });

        IHostApps::EditorRequest request;
        request.newScrollingTemplate = true;
        request.scrollingTemplateId = QStringLiteral("ignored-template");

        QVERIFY(apps.openEditor(request));
        QCOMPARE(launchedArgs, (QStringList{QStringLiteral("--new-scrolling-template")}));
    }

    void openEditorMissingBinaryReturnsFalseWithoutCaching()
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
        int launchCount = 0;
        PlasmaZonesApps apps(
            [&](const QString& program, const QStringList&, const QProcessEnvironment&) {
                ++launchCount;
                launchedProgram = program;
                return true;
            },
            [&appDir]() {
                return PlasmaZonesApps::findEditorExecutable(appDir.path());
            });

        QTest::ignoreMessage(
            QtWarningMsg,
            QRegularExpression(QStringLiteral("Cannot open layout editor.*mullion executable is missing")));
        QVERIFY(!apps.openEditor({}));
        QCOMPARE(launchCount, 0);

        // Installing mullion on PATH after daemon start must work on the next
        // call without restarting plasmazonesd.
        const QString installed = createFakeExecutable(pathDir, QStringLiteral("mullion"));
        QVERIFY(!installed.isEmpty());

        QVERIFY(apps.openEditor({}));
        QCOMPARE(launchCount, 1);
        QCOMPARE(QFileInfo(launchedProgram).canonicalFilePath(), QFileInfo(installed).canonicalFilePath());
    }

    void findEditorExecutableFallsBackToApplicationDir()
    {
        QTemporaryDir emptyPathDir;
        QTemporaryDir appDir;
        QVERIFY(emptyPathDir.isValid());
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
        qputenv("PATH", QFile::encodeName(emptyPathDir.path()));

        // A directory named "mullion" must not count as an executable.
        QVERIFY(QDir(appDir.path()).mkdir(QStringLiteral("mullion")));
        QVERIFY(PlasmaZonesApps::findEditorExecutable(appDir.path()).isEmpty());
        QVERIFY(QDir(appDir.path()).rmdir(QStringLiteral("mullion")));

        // A non-executable file named "mullion" must not count either.
        const QString nonExec = createFakeExecutable(appDir, QStringLiteral("mullion"), false);
        QVERIFY(!nonExec.isEmpty());
        QVERIFY(PlasmaZonesApps::findEditorExecutable(appDir.path()).isEmpty());
        QVERIFY(QFile::remove(nonExec));

        // An executable file beside the daemon's binary is returned.
        const QString localBin = createFakeExecutable(appDir, QStringLiteral("mullion"), true);
        QVERIFY(!localBin.isEmpty());
        QCOMPARE(QFileInfo(PlasmaZonesApps::findEditorExecutable(appDir.path())).canonicalFilePath(),
                 QFileInfo(localBin).canonicalFilePath());
    }

    void openEditorReturnsFalseWhenLauncherFails()
    {
        PlasmaZonesApps apps(
            [](const QString&, const QStringList&, const QProcessEnvironment&) {
                return false;
            },
            []() {
                return QStringLiteral("/usr/bin/mullion");
            });

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot start layout editor")));
        QVERIFY(!apps.openEditor({}));
    }

    void openEditorFallsBackToDirectLaunchWithoutUserSystemd()
    {
        QTemporaryDir bin;
        QTemporaryDir runtimeDir;
        QVERIFY(bin.isValid());
        QVERIFY(runtimeDir.isValid());

        const QString systemdSentinel = bin.filePath(QStringLiteral("systemd-run-called"));
        QFile fakeSystemdRun(bin.filePath(QStringLiteral("systemd-run")));
        QVERIFY(fakeSystemdRun.open(QIODevice::WriteOnly));
        fakeSystemdRun.write("#!/bin/sh\necho called > '" + QFile::encodeName(systemdSentinel) + "'\nexit 1\n");
        fakeSystemdRun.close();
        QVERIFY(fakeSystemdRun.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        const QString mullionArgsFile = bin.filePath(QStringLiteral("mullion-args"));
        QFile fakeMullion(bin.filePath(QStringLiteral("mullion")));
        QVERIFY(fakeMullion.open(QIODevice::WriteOnly));
        fakeMullion.write("#!/bin/sh\necho \"$*\" > '" + QFile::encodeName(mullionArgsFile) + "'\n");
        fakeMullion.close();
        QVERIFY(fakeMullion.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        const bool hadPath = qEnvironmentVariableIsSet("PATH");
        const QByteArray savedPath = qgetenv("PATH");
        const bool hadRuntimeDir = qEnvironmentVariableIsSet("XDG_RUNTIME_DIR");
        const QByteArray savedRuntimeDir = qgetenv("XDG_RUNTIME_DIR");
        const auto restoreEnv = qScopeGuard([hadPath, &savedPath, hadRuntimeDir, &savedRuntimeDir] {
            if (hadPath) {
                qputenv("PATH", savedPath);
            } else {
                qunsetenv("PATH");
            }
            if (hadRuntimeDir) {
                qputenv("XDG_RUNTIME_DIR", savedRuntimeDir);
            } else {
                qunsetenv("XDG_RUNTIME_DIR");
            }
        });
        qputenv("PATH", QFile::encodeName(bin.path()));
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(runtimeDir.path()));

        PlasmaZonesApps apps;
        IHostApps::EditorRequest request;
        request.layoutId = QStringLiteral("{11111111-2222-3333-4444-555555555555}");
        request.screenId = QStringLiteral("DP-1");

        QVERIFY(apps.openEditor(request));
        const auto readMullionArgs = [&mullionArgsFile] {
            QFile file(mullionArgsFile);
            return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
        };
        QTRY_COMPARE(readMullionArgs(), QByteArray("--layout {11111111-2222-3333-4444-555555555555} --screen DP-1"));
        QVERIFY(!QFileInfo::exists(systemdSentinel));
    }

    void openSettingsPrefersFacetWithPlacementModule()
    {
        QString launchedProgram;
        QStringList launchedArgs;
        int launchCount = 0;
        int failureCount = 0;

        PlasmaZonesApps apps(
            [&](const QString& program, const QStringList& args, const QProcessEnvironment&) {
                ++launchCount;
                launchedProgram = program;
                launchedArgs = args;
                return true;
            },
            {},
            [](const QString& name) {
                if (name == QLatin1String("facet")) {
                    return QStringLiteral("/usr/bin/facet");
                }
                if (name == QLatin1String("plasmazones-settings")) {
                    return QStringLiteral("/usr/bin/plasmazones-settings");
                }
                return QString();
            },
            [&]() {
                ++failureCount;
            });

        QVERIFY(apps.openSettings());
        QCOMPARE(launchCount, 1);
        QCOMPARE(failureCount, 0);
        QCOMPARE(launchedProgram, QStringLiteral("/usr/bin/facet"));
        QCOMPARE(launchedArgs, (QStringList{QStringLiteral("--module"), QStringLiteral("placement")}));
    }

    void openSettingsFallsBackToLegacyWhenFacetMissing()
    {
        QString launchedProgram;
        QStringList launchedArgs;
        int launchCount = 0;
        int failureCount = 0;

        PlasmaZonesApps apps(
            [&](const QString& program, const QStringList& args, const QProcessEnvironment&) {
                ++launchCount;
                launchedProgram = program;
                launchedArgs = args;
                return true;
            },
            {},
            [](const QString& name) {
                if (name == QLatin1String("plasmazones-settings")) {
                    return QStringLiteral("/usr/bin/plasmazones-settings");
                }
                return QString();
            },
            [&]() {
                ++failureCount;
            });

        QVERIFY(apps.openSettings());
        QCOMPARE(launchCount, 1);
        QCOMPARE(failureCount, 0);
        QCOMPARE(launchedProgram, QStringLiteral("/usr/bin/plasmazones-settings"));
        QVERIFY(launchedArgs.isEmpty());
    }

    void openSettingsFallsBackToLegacyWhenFacetFailsToStart()
    {
        QStringList attemptedPrograms;
        QStringList legacyArgs;
        int failureCount = 0;

        PlasmaZonesApps apps(
            [&](const QString& program, const QStringList& args, const QProcessEnvironment&) {
                attemptedPrograms << program;
                if (program == QLatin1String("/usr/bin/facet")) {
                    return false;
                }
                legacyArgs = args;
                return true;
            },
            {},
            [](const QString& name) {
                if (name == QLatin1String("facet")) {
                    return QStringLiteral("/usr/bin/facet");
                }
                if (name == QLatin1String("plasmazones-settings")) {
                    return QStringLiteral("/usr/bin/plasmazones-settings");
                }
                return QString();
            },
            [&]() {
                ++failureCount;
            });

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot start settings application")));
        QVERIFY(apps.openSettings());
        QCOMPARE(failureCount, 0);
        QCOMPARE(attemptedPrograms,
                 (QStringList{QStringLiteral("/usr/bin/facet"), QStringLiteral("/usr/bin/plasmazones-settings")}));
        QVERIFY(legacyArgs.isEmpty());
    }

    void openSettingsMissingBothReturnsFalseWithoutCachingAndNotifies()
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
        QStringList launchedArgs;
        int launchCount = 0;
        int failureCount = 0;
        PlasmaZonesApps apps(
            [&](const QString& program, const QStringList& args, const QProcessEnvironment&) {
                ++launchCount;
                launchedProgram = program;
                launchedArgs = args;
                return true;
            },
            {},
            [&appDir](const QString& name) {
                return PlasmaZonesApps::findExecutable(name, appDir.path());
            },
            [&]() {
                ++failureCount;
            });

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("install the facet package")));
        QVERIFY(!apps.openSettings());
        QCOMPARE(launchCount, 0);
        QCOMPARE(failureCount, 1);

        // Installing facet beside the daemon or on PATH must work on the next
        // call without restarting plasmazonesd.
        const QString installed = createFakeExecutable(appDir, QStringLiteral("facet"));
        QVERIFY(!installed.isEmpty());

        QVERIFY(apps.openSettings());
        QCOMPARE(launchCount, 1);
        QCOMPARE(failureCount, 1);
        QCOMPARE(QFileInfo(launchedProgram).canonicalFilePath(), QFileInfo(installed).canonicalFilePath());
        QCOMPARE(launchedArgs, (QStringList{QStringLiteral("--module"), QStringLiteral("placement")}));
    }

    void openSettingsReturnsFalseAndNotifiesWhenBothLaunchersFail()
    {
        int failureCount = 0;
        PlasmaZonesApps apps(
            [](const QString&, const QStringList&, const QProcessEnvironment&) {
                return false;
            },
            {},
            [](const QString& name) {
                if (name == QLatin1String("facet")) {
                    return QStringLiteral("/usr/bin/facet");
                }
                if (name == QLatin1String("plasmazones-settings")) {
                    return QStringLiteral("/usr/bin/plasmazones-settings");
                }
                return QString();
            },
            [&]() {
                ++failureCount;
            });

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot start settings application")));
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Cannot start legacy settings application")));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("install the facet package")));
        QVERIFY(!apps.openSettings());
        QCOMPARE(failureCount, 1);
    }

    void openSettingsPreservesXdgActivationTokenInChildEnvironment()
    {
        QTemporaryDir bin;
        QTemporaryDir runtimeDir;
        QVERIFY(bin.isValid());
        QVERIFY(runtimeDir.isValid());

        const QString outputFile = bin.filePath(QStringLiteral("facet-env"));
        QFile fakeFacet(bin.filePath(QStringLiteral("facet")));
        QVERIFY(fakeFacet.open(QIODevice::WriteOnly));
        fakeFacet.write("#!/bin/sh\nprintf '%s|%s\\n' \"$*\" \"$XDG_ACTIVATION_TOKEN\" > '"
                        + QFile::encodeName(outputFile) + "'\n");
        fakeFacet.close();
        QVERIFY(fakeFacet.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        const bool hadPath = qEnvironmentVariableIsSet("PATH");
        const QByteArray savedPath = qgetenv("PATH");
        const bool hadRuntimeDir = qEnvironmentVariableIsSet("XDG_RUNTIME_DIR");
        const QByteArray savedRuntimeDir = qgetenv("XDG_RUNTIME_DIR");
        const bool hadToken = qEnvironmentVariableIsSet("XDG_ACTIVATION_TOKEN");
        const QByteArray savedToken = qgetenv("XDG_ACTIVATION_TOKEN");
        const auto restoreEnv =
            qScopeGuard([hadPath, &savedPath, hadRuntimeDir, &savedRuntimeDir, hadToken, &savedToken] {
                if (hadPath) {
                    qputenv("PATH", savedPath);
                } else {
                    qunsetenv("PATH");
                }
                if (hadRuntimeDir) {
                    qputenv("XDG_RUNTIME_DIR", savedRuntimeDir);
                } else {
                    qunsetenv("XDG_RUNTIME_DIR");
                }
                if (hadToken) {
                    qputenv("XDG_ACTIVATION_TOKEN", savedToken);
                } else {
                    qunsetenv("XDG_ACTIVATION_TOKEN");
                }
            });
        qputenv("PATH", QFile::encodeName(bin.path()));
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(runtimeDir.path()));
        qputenv("XDG_ACTIVATION_TOKEN", QByteArrayLiteral("kwin-activation-token-123"));

        PlasmaZonesApps apps;
        QVERIFY(apps.openSettings());

        const auto readOutput = [&outputFile] {
            QFile file(outputFile);
            return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
        };
        QTRY_COMPARE(readOutput(), QByteArray("--module placement|kwin-activation-token-123"));
    }
};

QTEST_GUILESS_MAIN(TestPlasmaZonesApps)
#include "test_plasmazones_apps.moc"
