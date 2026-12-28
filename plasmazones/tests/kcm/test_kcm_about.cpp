// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "kcmabout.h"

#include <KPluginMetaData>

#include <QCoreApplication>
#include <QProcessEnvironment>
#include <QPromise>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTest>

#include <memory>
#include <optional>

using namespace PlasmaZones;

class TestKcmAbout : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void setsAndClearsLaunchErrorOnFailureAndSuccess()
    {
        bool facetAvailable = false;
        QString launchedProgram;
        QStringList launchedArgs;

        KcmSettingsLauncher launcher(
            [&](const QString& name) {
                if (facetAvailable && name == QLatin1String("facet")) {
                    return QStringLiteral("/usr/bin/facet");
                }
                return QString();
            },
            [&](const QString& program, const QStringList& args, const QProcessEnvironment&) {
                launchedProgram = program;
                launchedArgs = args;
                return true;
            });

        KCMAbout kcm(nullptr, KPluginMetaData{}, std::move(launcher));
        QSignalSpy errorSpy(&kcm, &KCMAbout::launchErrorChanged);
        QVERIFY(kcm.launchError().isEmpty());

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Install the facet package")));
        kcm.openSettings();
        QCOMPARE(errorSpy.count(), 1);
        QVERIFY(!kcm.launchError().isEmpty());
        QVERIFY(kcm.launchError().contains(QStringLiteral("facet")));

        // Repeating the same failure must not emit a duplicate change signal.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Install the facet package")));
        kcm.openSettings();
        QCOMPARE(errorSpy.count(), 1);

        // Once facet becomes available, launch succeeds and clears the error.
        facetAvailable = true;
        kcm.openSettings(QStringLiteral("snapping"));
        QCOMPARE(errorSpy.count(), 2);
        QVERIFY(kcm.launchError().isEmpty());
        QCOMPARE(launchedProgram, QStringLiteral("/usr/bin/facet"));
        QCOMPARE(launchedArgs, (QStringList{QStringLiteral("--page"), QStringLiteral("snapping")}));
    }

    void setsLaunchErrorWhenFacetMissingEvenIfLegacyBinaryExists()
    {
        QString launchedProgram;

        KcmSettingsLauncher launcher(
            [](const QString& name) {
                if (name == QLatin1String("plasmazones-settings")) {
                    return QStringLiteral("/usr/bin/plasmazones-settings");
                }
                return QString();
            },
            [&](const QString& program, const QStringList&, const QProcessEnvironment&) {
                launchedProgram = program;
                return true;
            });

        KCMAbout kcm(nullptr, KPluginMetaData{}, std::move(launcher));
        QSignalSpy errorSpy(&kcm, &KCMAbout::launchErrorChanged);

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Install the facet package")));
        kcm.openSettings();
        QCOMPARE(errorSpy.count(), 1);
        QVERIFY(!kcm.launchError().isEmpty());
        QVERIFY(kcm.launchError().contains(QStringLiteral("facet")));
        QVERIFY(launchedProgram.isEmpty());
    }

    void launchesQueuedWithResolvedActivationToken()
    {
        QString requestedAppId;
        QString launchedProgram;
        QStringList launchedArgs;
        QProcessEnvironment launchedEnv;
        int launchCount = 0;

        QPromise<QString> promise;
        promise.start();

        KcmSettingsLauncher launcher(
            [](const QString& name) {
                return name == QLatin1String("facet") ? QStringLiteral("/usr/bin/facet") : QString();
            },
            [&](const QString& program, const QStringList& args, const QProcessEnvironment& env) {
                ++launchCount;
                launchedProgram = program;
                launchedArgs = args;
                launchedEnv = env;
                return true;
            });

        KCMAbout kcm(
            nullptr, KPluginMetaData{}, std::move(launcher),
            [&](QWindow*, const QString& appId) {
                requestedAppId = appId;
                return promise.future();
            },
            KCMAbout::DefaultActivationTimeoutMs);

        kcm.openSettings(QStringLiteral("snapping"));
        QCOMPARE(requestedAppId, QStringLiteral("org.phosphor_works.Facet"));
        QCOMPARE(launchCount, 0);

        promise.addResult(QStringLiteral("wayland-token-42"));
        promise.finish();
        // Launch must run queued on the event loop, never synchronously during Wayland dispatch.
        QCOMPARE(launchCount, 0);

        QTRY_COMPARE(launchCount, 1);
        QCOMPARE(launchedProgram, QStringLiteral("/usr/bin/facet"));
        QCOMPARE(launchedArgs, (QStringList{QStringLiteral("--page"), QStringLiteral("snapping")}));
        QCOMPARE(launchedEnv.value(QStringLiteral("XDG_ACTIVATION_TOKEN")), QStringLiteral("wayland-token-42"));
        QVERIFY(kcm.launchError().isEmpty());
    }

    void destroyingWhileActivationPendingDoesNotLaunchOrCrash()
    {
        int launchCount = 0;
        const auto makeLauncher = [&launchCount] {
            return KcmSettingsLauncher(
                [](const QString& name) {
                    return name == QLatin1String("facet") ? QStringLiteral("/usr/bin/facet") : QString();
                },
                [&launchCount](const QString&, const QStringList&, const QProcessEnvironment&) {
                    ++launchCount;
                    return true;
                });
        };

        // Case 1: destroyed before the promise resolves with a token.
        {
            QPromise<QString> promise;
            promise.start();
            auto kcm = std::make_unique<KCMAbout>(
                nullptr, KPluginMetaData{}, makeLauncher(),
                [&promise](QWindow*, const QString&) {
                    return promise.future();
                },
                30);
            kcm->openSettings(QStringLiteral("snapping"));
            kcm.reset();

            promise.addResult(QStringLiteral("late-token"));
            promise.finish();
            QCoreApplication::processEvents();
            QTest::qWait(50);
            QCOMPARE(launchCount, 0);
        }

        // Case 2: destroyed while pending, then the promise is destroyed without finishing.
        {
            std::optional<QPromise<QString>> promise;
            promise.emplace();
            promise->start();
            auto kcm = std::make_unique<KCMAbout>(
                nullptr, KPluginMetaData{}, makeLauncher(),
                [&promise](QWindow*, const QString&) {
                    return promise->future();
                },
                30);
            kcm->openSettings(QStringLiteral("tiling"));
            kcm.reset();

            promise.reset();
            QCoreApplication::processEvents();
            QTest::qWait(50);
            QCOMPARE(launchCount, 0);
        }

        // Case 3: promise finishes (queueing launch), then KCMAbout is destroyed before delivery.
        {
            QPromise<QString> promise;
            promise.start();
            auto kcm = std::make_unique<KCMAbout>(
                nullptr, KPluginMetaData{}, makeLauncher(),
                [&promise](QWindow*, const QString&) {
                    return promise.future();
                },
                KCMAbout::DefaultActivationTimeoutMs);
            kcm->openSettings(QStringLiteral("scrolling"));
            promise.addResult(QStringLiteral("queued-token"));
            promise.finish();
            QCOMPARE(launchCount, 0);
            kcm.reset();

            QCoreApplication::processEvents();
            QCOMPARE(launchCount, 0);
        }
    }

    void fallsBackWithoutTokenWhenActivationTimesOut()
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
        qunsetenv("XDG_ACTIVATION_TOKEN");

        QString launchedProgram;
        QStringList launchedArgs;
        QProcessEnvironment launchedEnv;
        int launchCount = 0;

        QPromise<QString> stalledPromise;
        stalledPromise.start();

        KcmSettingsLauncher launcher(
            [](const QString& name) {
                return name == QLatin1String("facet") ? QStringLiteral("/usr/bin/facet") : QString();
            },
            [&](const QString& program, const QStringList& args, const QProcessEnvironment& env) {
                ++launchCount;
                launchedProgram = program;
                launchedArgs = args;
                launchedEnv = env;
                return true;
            });

        KCMAbout kcm(
            nullptr, KPluginMetaData{}, std::move(launcher),
            [&stalledPromise](QWindow*, const QString&) {
                return stalledPromise.future();
            },
            30);

        kcm.openSettings(QStringLiteral("tiling"));
        QTRY_COMPARE_WITH_TIMEOUT(launchCount, 1, 2000);
        QCOMPARE(launchedProgram, QStringLiteral("/usr/bin/facet"));
        QCOMPARE(launchedArgs, (QStringList{QStringLiteral("--page"), QStringLiteral("tiling")}));
        QVERIFY(!launchedEnv.contains(QStringLiteral("XDG_ACTIVATION_TOKEN")));

        // A late compositor answer must not trigger a second launch.
        stalledPromise.addResult(QStringLiteral("too-late-token"));
        stalledPromise.finish();
        QCoreApplication::processEvents();
        QTest::qWait(50);
        QCOMPARE(launchCount, 1);
    }

    void supersedesEarlierPendingActivationOnSecondOpenSettings()
    {
        QStringList launchedArgs;
        QProcessEnvironment launchedEnv;
        int launchCount = 0;

        QPromise<QString> firstPromise;
        firstPromise.start();
        QPromise<QString> secondPromise;
        secondPromise.start();
        int requestCount = 0;

        KcmSettingsLauncher launcher(
            [](const QString& name) {
                return name == QLatin1String("facet") ? QStringLiteral("/usr/bin/facet") : QString();
            },
            [&](const QString&, const QStringList& args, const QProcessEnvironment& env) {
                ++launchCount;
                launchedArgs = args;
                launchedEnv = env;
                return true;
            });

        KCMAbout kcm(
            nullptr, KPluginMetaData{}, std::move(launcher),
            [&](QWindow*, const QString&) {
                ++requestCount;
                return requestCount == 1 ? firstPromise.future() : secondPromise.future();
            },
            KCMAbout::DefaultActivationTimeoutMs);

        kcm.openSettings(QStringLiteral("snapping"));
        kcm.openSettings(QStringLiteral("tiling"));

        firstPromise.addResult(QStringLiteral("stale-token"));
        firstPromise.finish();
        QCoreApplication::processEvents();
        QCOMPARE(launchCount, 0);

        secondPromise.addResult(QStringLiteral("fresh-token"));
        secondPromise.finish();
        QTRY_COMPARE(launchCount, 1);
        QCOMPARE(launchedArgs, (QStringList{QStringLiteral("--page"), QStringLiteral("tiling")}));
        QCOMPARE(launchedEnv.value(QStringLiteral("XDG_ACTIVATION_TOKEN")), QStringLiteral("fresh-token"));
    }
};

QTEST_MAIN(TestKcmAbout)
#include "test_kcm_about.moc"
