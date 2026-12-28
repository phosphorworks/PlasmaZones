// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app/interfacefont.h"
#include "app/pagecheck.h"
#include "app/shellqmli18n.h"
#include "app/shellsearch.h"
#include "appstate/uimode.h"
#include "appstate/whatsnewhistory.h"

#include <PhosphorAnimation/CurveLoader.h>
#include <PhosphorAnimation/CurveRegistry.h>
#include <PhosphorAnimation/PhosphorCurve.h>
#include <PhosphorAnimation/PhosphorProfileRegistry.h>
#include <PhosphorAnimation/ProfileLoader.h>
#include <PhosphorAnimation/QtQuickClockManager.h>
#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/SearchController.h>
#include <PhosphorPaths/QmlRuntime.h>
#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorShortcuts/GlobalShortcutBlock.h>

#include <hostcommandline.h>
#include <hosti18n.h>
#include <hostlaunchcontroller.h>
#include <hostlogging.h>
#include <settingshost.h>

#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QScopeGuard>

#include <memory>
#include <vector>

int main(int argc, char* argv[])
{
    // App directory name for this executable's own state, translations, and
    // sentinel file. Each control module manages its own app config and
    // migrations in its IControlModulePrepare::prepare() hook without mutating
    // the host process's directory name.
    PhosphorPaths::setAppDirectoryName(QStringLiteral(PLASMAZONES_SETTINGS_APP_DIR));

    // Before the first QML engine: the incremental garbage collector of Qt up
    // to 6.12.1 can destroy the wrapper of a live object (QTBUG-152364).
    PhosphorPaths::applyQmlRuntimeFixes();

    // QApplication (not QGuiApplication): the org.kde.desktop QtQuick Controls
    // style (qqc2-desktop-style) renders every control through a QtWidgets
    // QStyle via KQuickStyleItem. That path calls qApp->style(), which requires
    // a QApplication — under a plain QGuiApplication fragile third-party QStyle
    // plugins crash on the first paint frame.
    QApplication app(argc, argv);

    Facet::SettingsHost::setUpApplication(
        app,
        {
            .applicationName = QStringLiteral("plasmazones-settings"),
            .version = QStringLiteral(PLASMAZONES_SETTINGS_VERSION),
            .appCatalogs = {QStringLiteral("plasmazones"), QStringLiteral("facet"),
                            QStringLiteral("control-module-placement"), QStringLiteral("control-module-plasmazones")},
            .commonCatalogs = {QStringLiteral("phosphor-components")},
        });

    Facet::HostCommandLine commandLine(Facet::HostI18n::tr("PlasmaZones Settings"));
    // For the test suite: load every discovered module and show every page,
    // then exit with 1 on a QML error or warning (app/pagecheck.h).
    QCommandLineOption checkPagesOption(QStringLiteral("check-pages"),
                                        QStringLiteral("Load every page, then exit with 1 on a QML warning."));
    checkPagesOption.setFlags(QCommandLineOption::HiddenFromHelp);
    commandLine.parser().addOption(checkPagesOption);
    commandLine.process(app);

    const bool checkPages = commandLine.parser().isSet(checkPagesOption);
    if (checkPages) {
        PlasmaZones::PageCheck::install();
    }

    // Single-instance: acquire the per-display socket early, before loading
    // animation registries or settings modules. A second launch forwards its
    // arguments and XDG activation token and exits. The page check always runs
    // in its own process.
    std::unique_ptr<Facet::HostLaunchController> launcher;
    if (!checkPages) {
        const QString socketPath =
            Facet::HostLaunchController::defaultSocketPath(QStringLiteral("plasmazones-settings"));
        launcher = std::make_unique<Facet::HostLaunchController>(socketPath);
        const auto acquireResult =
            launcher->acquireOrForward(app.arguments(), qEnvironmentVariable("XDG_ACTIVATION_TOKEN"));
        if (acquireResult == Facet::HostLaunchController::AcquireResult::Forwarded) {
            return 0;
        }
        if (acquireResult == Facet::HostLaunchController::AcquireResult::Failed) {
            qCCritical(Facet::lcHost)
                << "Cannot acquire single-instance socket and cannot reach existing instance. Exiting.";
            return 1;
        }
    }

    // Read the requested page address after single-instance ownership succeeds
    // so secondary launches do not log duplicate anchor warnings. SettingsHost
    // maps legacy aliases through ModuleHost::resolvePageAlias().
    const QString requestedAddress = commandLine.address();

    Facet::SettingsHost::setUpStyle();

    // Baseline animation registries and clock manager for chrome animations
    // (sidebar collapse, overlay fade). Preparing modules (such as plasmazones)
    // may override the curve and profile registries with daemon-synchronized
    // registries during ModuleHost::start().
    PhosphorAnimation::CurveRegistry curveRegistry;
    PhosphorAnimation::PhosphorProfileRegistry profileRegistry;
    // Keep loaders alive for the lifetime of the registries: their destructors
    // clear their owned entries from the registries.
    PhosphorAnimation::CurveLoader curveLoader(curveRegistry);
    curveLoader.loadLibraryBuiltins();
    PhosphorAnimation::ProfileLoader profileLoader(profileRegistry, curveRegistry);
    profileLoader.loadLibraryBuiltins();
    PhosphorAnimation::QtQuickClockManager clockManager;
    PhosphorAnimation::PhosphorCurve::setDefaultRegistry(&curveRegistry);
    PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(&profileRegistry);
    PhosphorAnimation::QtQuickClockManager::setDefaultManager(&clockManager);
    auto unpublishAnimationDefaults = qScopeGuard([] {
        PhosphorAnimation::PhosphorCurve::setDefaultRegistry(nullptr);
        PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(nullptr);
        PhosphorAnimation::QtQuickClockManager::setDefaultManager(nullptr);
    });

    // The pages of the modules register into the controller. The search
    // controller goes after it and before the host: the host's ModuleHost
    // takes its provider out of the search controller when it goes.
    PhosphorControl::ApplicationController controller;
    PhosphorControl::SearchController searchController(&controller, nullptr);
    PlasmaZones::addShellSearchEntries(searchController);

    // The host tier. Declared after the controller, so it goes first. It
    // discards the staged edits while the config backends of the modules,
    // which the controller holds, still exist.
    Facet::SettingsHost host(&controller);

    PhosphorControl::ModuleHost* modules = host.modules();
    // A load record of this app, so that the crash of a module here disables
    // it here only.
    modules->setSentinelPath(PhosphorPaths::appStateDir() + QStringLiteral("/control-loading"));
    modules->setSearchController(&searchController);
    modules->setPrimaryModule(QStringLiteral("placement"));
    modules->start();

    // The chord recorders suspend every global shortcut while they capture,
    // and kglobalacceld keeps that suspension when the process that asked for
    // it dies. Lift any stranded block once this process is the sole instance.
    if (!checkPages) {
        PhosphorShortcuts::releaseStrandedGlobalShortcutBlock();
    }

    PlasmaZones::WhatsNew whatsNew(modules);

    QQmlApplicationEngine engine;
    Facet::SettingsHost::addSharedQmlImportDirectory(engine, QStringLiteral(PLASMAZONES_SETTINGS_QML_IMPORT_DIR));

    // The colors of Phosphor.Components: the scheme that the shell of the
    // desktop publishes, else the palette of this process, both live.
    if (auto* theme = engine.singletonInstance<QObject*>("Phosphor.Design", "Theme")) {
        theme->setProperty("scheme", QStringLiteral("system"));
        theme->setProperty("material", QStringLiteral("solid"));
    }

    // Before the window loads, so that it shows in the interface font at once.
    const auto interfaceFont = Facet::makeWidgetInterfaceFont(engine);

    auto* localizedContext = new Facet::ShellLocalizedContext(&engine);
    engine.rootContext()->setContextObject(localizedContext);
    engine.rootContext()->setContextProperty(QStringLiteral("searchController"), &searchController);

    // The stored mode before the first navigation, so that the deep link of
    // the command line opens in it. The page check sets each mode itself and
    // stores none.
    if (!checkPages) {
        PlasmaZones::UiMode::keep(*controller.registry());
    }
    const QString initialAddress = requestedAddress.isEmpty() ? host.defaultStartAddress() : requestedAddress;
    host.navigateTo(initialAddress);

    engine.setInitialProperties({
        {QStringLiteral("controller"), QVariant::fromValue<QObject*>(&controller)},
        {QStringLiteral("host"), QVariant::fromValue<QObject*>(&host)},
        {QStringLiteral("whatsNew"), QVariant::fromValue<QObject*>(&whatsNew)},
    });

    engine.loadFromModule("org.plasmazones.settings", "Main");

    if (engine.rootObjects().isEmpty()) {
        qCCritical(Facet::lcHost) << "Failed to load settings QML";
        return 1;
    }

    // Attach the single-instance navigator after loading Main.qml so any
    // parked activation runs after the QWindow and QML Connections exist.
    if (launcher) {
        QPointer<Facet::SettingsHost> safeHost(&host);
        launcher->setNavigator([safeHost](const QString& address) {
            if (safeHost) {
                safeHost->navigateTo(address);
            }
        });
    }

    // Background-compile every QML file of the shell, on the type-loader
    // thread, so that a dialog does not pay its first compile when it opens.
    std::vector<std::unique_ptr<QQmlComponent>> warmComponents;
    {
        QDirIterator qmlIt(QStringLiteral(":/qt/qml/org/plasmazones/settings/qml"),
                           QStringList{QStringLiteral("*.qml")}, QDir::Files, QDirIterator::Subdirectories);
        while (qmlIt.hasNext()) {
            qmlIt.next();
            const QUrl url(QStringLiteral("qrc") + qmlIt.filePath());
            warmComponents.push_back(std::make_unique<QQmlComponent>(&engine, url, QQmlComponent::Asynchronous));
        }
    }

    if (checkPages) {
        return PlasmaZones::PageCheck::run(engine, controller, host, warmComponents);
    }

    return app.exec();
}
