// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <PhosphorEngineRuntime/AnimationBootstrap.h>
#include "common/engineruntimenamespace.h"
#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include "config/configmigration.h"
#include "app/pagecheck.h"
#include "app/settingsaddress.h"
#include "app/shellsearch.h"
#include "app/shortcutreference.h"
#include "appstate/uimode.h"
#include "appstate/whatsnewhistory.h"
#include "common/hostsettings.h"
#include "common/interfacefontwidgets.h"
#include "daemoncontroller.h"
#include "version.h"
#include "phosphor_i18n.h"
#include "phosphor_qml_i18n.h"

#include <PhosphorAnimation/CurveLoader.h>
#include <PhosphorAnimation/PhosphorCurve.h>
#include <PhosphorAnimation/QtQuickClockManager.h>
#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/SearchController.h>
#include <PhosphorPaths/QmlRuntime.h>
#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorShortcuts/GlobalShortcutBlock.h>

#include <hostcommandline.h>
#include <plasmazonesplacementhost.h>
#include <hostlaunchcontroller.h>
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
    // Before anything reads a config or data path.
    PlasmaZones::initPlasmaZonesHost();

    // No MangoHud opt-out here, unlike plasmazonesd. MangoHud attaches as an
    // implicit Vulkan layer, and this app renders through OpenGL unless a
    // Vulkan RHI is forced, so the layer never loads in the default case. An
    // opt-out set in this process's environment would also reach every
    // program QDesktopServices::openUrl starts (file manager, editor,
    // browser), and openUrl takes no environment to strip it from.

    // Before the first QML engine: the incremental garbage collector of Qt up
    // to 6.12.1 can destroy the wrapper of a live object (QTBUG-152364). The
    // programs that QDesktopServices::openUrl starts inherit the setting. It
    // only makes their QML collector non-incremental, with longer pauses.
    PhosphorPaths::applyQmlRuntimeFixes();

    // QApplication (not QGuiApplication): the org.kde.desktop QtQuick Controls
    // style (qqc2-desktop-style) renders every control through a QtWidgets
    // QStyle via KQuickStyleItem. That path calls qApp->style(), which requires
    // a QApplication — under a plain QGuiApplication it operates in a degenerate
    // context that fragile third-party QStyle plugins (e.g. Darkly) dereference
    // into a crash on the first paint frame. See discussion #262.
    QApplication app(argc, argv);
    // Before anything can construct a Settings or run the migration: this
    // process may start while the daemon runs on the last readable config,
    // so an unparseable config.json is left in place rather than moved aside
    // (see ConfigMigration::CorruptConfigHandling).
    PlasmaZones::ConfigMigration::setCorruptConfigHandling(
        PlasmaZones::ConfigMigration::CorruptConfigHandling::LeaveInPlace);
    // The host (settings/host) loads the catalogs: the plasmazones catalog,
    // the catalog of the app shell and of each module
    // (settings/cmake/SettingsCatalogs.cmake), then the shared
    // Phosphor.Components catalog. Then it names the app.
    Facet::SettingsHost::setUpApplication(
        app,
        {
            .applicationName = QStringLiteral("plasmazones-settings"),
            .version = PlasmaZones::VERSION_STRING,
            .appCatalogs = {QStringLiteral("plasmazones"), QStringLiteral("facet"),
                            QStringLiteral("control-module-placement"), QStringLiteral("control-module-plasmazones")},
            .commonCatalogs = {QStringLiteral("phosphor-components")},
        });

    Facet::HostCommandLine commandLine(PhosphorI18n::tr("PlasmaZones Settings"));
    // For the test suite: load both modules and show every page, then exit
    // with 1 on a QML error or warning (app/pagecheck.h). Hidden from --help.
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
    // configuration, animation profiles, or settings modules. A second launch
    // forwards its arguments and XDG activation token and exits. The page
    // check always runs in its own process.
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
            qCCritical(PlasmaZones::lcCore)
                << "Cannot acquire single-instance socket and cannot reach existing instance. Exiting.";
            return 1;
        }
    }

    // Read the requested page address after single-instance ownership succeeds
    // so secondary launches do not log duplicate anchor warnings. SettingsHost
    // maps legacy addresses through setAddressMap() below.
    const QString requestedAddress = commandLine.address();

    Facet::SettingsHost::setUpStyle();

    // Ensure INI→JSON migration has run (the daemon does this too, but the
    // settings app may start before the daemon on first upgrade). A failure
    // here is most often a config.json that does not parse, which this
    // process leaves in place (LeaveInPlace above): the pages then show
    // defaults, saves are refused until the file is repaired, and the
    // placement module says so. Continue either way.
    if (!PlasmaZones::ConfigMigration::ensureJsonConfig()) {
        qCWarning(PlasmaZones::lcCore)
            << "Config migration reported a failure — continuing with whatever the backend can load;"
            << "an unparseable config.json is left in place and saves are refused until it is repaired";
    }

    // The per-process animation registries, so that QML
    // `PhosphorMotionAnimation { profile: "..." }` lookups resolve. Declared
    // before the ApplicationController: the modules that it holds make the
    // Settings that the bootstrap binds to, and those bindings capture the
    // bootstrap, so it must outlive them. The QML engine keeps registry
    // handles too.
    PlasmaZones::AnimationBootstrap animationBootstrap;
    PhosphorAnimation::QtQuickClockManager clockManager;
    PhosphorAnimation::PhosphorCurve::setDefaultRegistry(animationBootstrap.curveRegistry());
    PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(animationBootstrap.profileRegistry());
    PhosphorAnimation::QtQuickClockManager::setDefaultManager(&clockManager);
    auto unpublishAnimationDefaults = qScopeGuard([] {
        PhosphorAnimation::PhosphorCurve::setDefaultRegistry(nullptr);
        PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(nullptr);
        PhosphorAnimation::QtQuickClockManager::setDefaultManager(nullptr);
    });

    // What PlasmaZones gives the placement settings module, before a module
    // loads. The user's per-event animation timing overrides
    // (`Animations/MotionProfileTree`) follow each Settings that the module
    // makes, so that a preview plays at the timing the daemon uses.
    PhosphorEngineRuntime::PlacementSettingsHost placementHost = PlasmaZones::plasmaZonesPlacementSettingsHost();
    placementHost.settingsCreated = [&animationBootstrap](PhosphorEngineRuntime::Settings& settings) {
        animationBootstrap.bindToSettings(settings, /*keepLive=*/true);
    };
    // The callback captures animationBootstrap. Only a Settings that the
    // module makes calls it, and the controller destroys the modules before
    // animationBootstrap goes. The host stays installed until the process
    // ends, because an install after a module has read it logs a warning.
    // Its callback runs only when a module makes a Settings, and the modules
    // go with the controller, so the reference to animationBootstrap is never
    // used after it goes.
    PhosphorEngineRuntime::setPlacementSettingsHost(std::move(placementHost));

    // The pages of the modules register into the controller. The search
    // controller goes after it and before the host: the host's ModuleHost
    // takes its provider out of the search controller when it goes.
    PhosphorControl::ApplicationController controller;
    PhosphorControl::SearchController searchController(&controller, nullptr);
    PlasmaZones::addShellSearchEntries(searchController);

    // The host tier. Declared after the controller, so it goes first. It
    // discards the staged edits while the config backends of the modules,
    // which the controller holds, still exist. A backend writes its file when
    // it goes, so it then writes no staged edit.
    Facet::SettingsHost host(&controller);
    host.setAddressMap(&PlasmaZones::settingsAddress);

    PhosphorControl::ModuleHost* modules = host.modules();
    // A load record of this app, so that the crash of a module here disables
    // it here only.
    modules->setSentinelPath(PhosphorPaths::appStateDir() + QStringLiteral("/control-loading"));
    modules->setSearchController(&searchController);
    modules->setPrimaryModule(QStringLiteral("placement"));
    modules->start();
    // The plasmazones module holds the notice of a stopped daemon, which
    // shows on every page, so it loads now and not with its first page.
    QString moduleError;
    if (!modules->loadModule(QStringLiteral("plasmazones"), &moduleError)) {
        qCWarning(PlasmaZones::lcCore) << "The plasmazones settings module did not load:" << moduleError;
    }

    // The chord recorders suspend every global shortcut while they capture,
    // and kglobalacceld keeps that suspension when the process that asked for
    // it dies. A previous run that crashed mid-capture would have left the
    // session without its keyboard shortcuts, so lift any such block now,
    // once this process is known to be the only instance and before any
    // recorder can take one.
    if (!checkPages) {
        PhosphorShortcuts::releaseStrandedGlobalShortcutBlock();
    }

    // The window shell: the daemon switch, the release history, and the
    // chords that the shortcut overlay lists, read from the saved config.json
    // with a backend of their own, so that a staged edit does not show.
    PlasmaZones::DaemonController daemon;
    PlasmaZones::WhatsNew whatsNew;
    const QString configPath = PhosphorEngineRuntime::ConfigDefaults::configFilePath();
    PlasmaZones::ShortcutReference shortcuts(configPath);

    QQmlApplicationEngine engine;
    Facet::SettingsHost::addSharedQmlImportDirectory(engine, QStringLiteral(PLASMAZONES_SETTINGS_QML_IMPORT_DIR));

    // The colors of Phosphor.Components: the scheme that the shell of the
    // desktop publishes, else the palette of this process, both live.
    if (auto* theme = engine.singletonInstance<QObject*>("Phosphor.Design", "Theme")) {
        theme->setProperty("scheme", QStringLiteral("system"));
        theme->setProperty("material", QStringLiteral("solid"));
    }

    // Before the window loads, so that it shows in the interface font at once.
    const auto interfaceFont = PlasmaZones::makeWidgetInterfaceFont(engine);

    auto* localizedContext = new PhosphorLocalizedContext(&engine);
    engine.rootContext()->setContextObject(localizedContext);
    engine.rootContext()->setContextProperty(QStringLiteral("searchController"), &searchController);

    // The stored mode before the first navigation, so that the deep link of
    // the command line opens in it. The page check sets each mode itself and
    // stores none.
    if (!checkPages) {
        PlasmaZones::UiMode::keep(*controller.registry());
    }
    host.navigateTo(PlasmaZones::startAddress(requestedAddress));

    engine.setInitialProperties({
        {QStringLiteral("controller"), QVariant::fromValue<QObject*>(&controller)},
        {QStringLiteral("host"), QVariant::fromValue<QObject*>(&host)},
        {QStringLiteral("daemon"), QVariant::fromValue<QObject*>(&daemon)},
        {QStringLiteral("whatsNew"), QVariant::fromValue<QObject*>(&whatsNew)},
        {QStringLiteral("shortcuts"), QVariant::fromValue<QObject*>(&shortcuts)},
#ifdef PLASMAZONES_USE_KDE_FRAMEWORKS
        {QStringLiteral("workspacesAvailable"), true},
#else
        {QStringLiteral("workspacesAvailable"), false},
#endif
    });

    engine.loadFromModule("org.plasmazones.settings", "Main");

    if (engine.rootObjects().isEmpty()) {
        qCCritical(PlasmaZones::lcCore) << "Failed to load settings QML";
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
    // `warmComponents` is declared after `engine` so it is destroyed BEFORE
    // the engine (the components reference it). Compilation only — no
    // instantiation — so no `onCompleted` side effects run here.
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
        return PlasmaZones::PageCheck::run(
            engine, controller, host, {QStringLiteral("placement"), QStringLiteral("plasmazones")}, warmComponents);
    }

    return app.exec();
}
