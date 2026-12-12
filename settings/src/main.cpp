// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <PhosphorEngineRuntime/AnimationBootstrap.h>
#include "common/engineruntimenamespace.h"
#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include "config/configmigration.h"
#include "app/compositionroot.h"
#include "app/pagecheck.h"
#include "version.h"
#include "phosphor_i18n.h"
#include "phosphor_qml_i18n.h"
#include "search/searchcatalog.h"
#include "search/searchproviders.h"
#include "pages/animationspagecontroller.h"
#include "pages/namedworkspaces.h"
#include "pages/profilepagecontroller.h"
#include "stores/profilestore.h"
#include "rules/rulecontroller.h"
#include "rules/rulemodel.h"

#include <PhosphorControl/SearchController.h>
#include <PhosphorPaths/QmlRuntime.h>

#include "common/hostsettings.h"
#include <PhosphorEngineRuntime/Constants.h>

#include <PhosphorAnimation/CurveLoader.h>
#include <PhosphorAnimation/PhosphorCurve.h>
#include <PhosphorRendering/ShaderEffect.h>
#include <PhosphorShortcuts/GlobalShortcutBlock.h>
#include <PhosphorAnimation/QtQuickClockManager.h>

#include <hostcommandline.h>
#include <plasmazonesplacementhost.h>
#include <hostlaunchcontroller.h>
#include <settingshost.h>

#include <QApplication>
#include <QDir>
#include <QDirIterator>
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

    // What PlasmaZones gives the placement settings module. After the
    // catalogs, since the labels of the layout import are translated here,
    // and before a module loads.
    PlasmaZones::installPlasmaZonesPlacementSettingsHost();

    Facet::HostCommandLine commandLine(PhosphorI18n::tr("PlasmaZones Settings"));
    // For the test suite: load every QML file and show every page, then exit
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

    const QString requestedAddress = commandLine.address();

    // Single-instance: if another instance is running, forward the request and
    // exit. The page check always runs in a process of its own.
    if (!checkPages && Facet::forwardToRunningInstance(requestedAddress)) {
        return 0;
    }

    Facet::SettingsHost::setUpStyle();

    // Ensure INI→JSON migration has run (the daemon does this too, but the
    // settings app may start before the daemon on first upgrade). A failure
    // here is most often a config.json that does not parse, which this
    // process leaves in place (LeaveInPlace above): the pages then show
    // defaults, saves are refused until the file is repaired, and the window
    // header says so. Continue either way.
    if (!PlasmaZones::ConfigMigration::ensureJsonConfig()) {
        qCWarning(PlasmaZones::lcCore)
            << "Config migration reported a failure — continuing with whatever the backend can load;"
            << "an unparseable config.json is left in place and saves are refused until it is repaired";
    }

    // Bootstrap the per-process PhosphorProfileRegistry so QML
    // `PhosphorMotionAnimation { profile: "..." }` lookups resolve. The
    // shipped tree carries no bundled profile JSONs; timings are driven
    // entirely by the Settings UI's per-node overrides, which are applied
    // from config further down. Must outlive the QML engine (Behavior
    // bindings keep registry handles).
    // Declared BEFORE the app, deliberately: bindToSettings below wires
    // connections that capture this bootstrap and are scoped to the settings
    // object the app owns, so the bootstrap has to outlive it. Reverse
    // these two declarations and those connections hold a dangling pointer
    // through the app's teardown, which nothing here can detect.
    PlasmaZones::AnimationBootstrap animationBootstrap;

    // Publish the bootstrap-owned registries + a fresh clock manager as
    // the QML-side defaults. Phase A3 of the architecture refactor
    // retired the prior `PhosphorProfileRegistry::instance()` /
    // `QtQuickClockManager::instance()` Meyers singletons — composition
    // roots own and publish their own.
    PhosphorAnimation::QtQuickClockManager clockManager;
    PhosphorAnimation::PhosphorCurve::setDefaultRegistry(animationBootstrap.curveRegistry());
    PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(animationBootstrap.profileRegistry());
    PhosphorAnimation::QtQuickClockManager::setDefaultManager(&clockManager);
    auto unpublishAnimationDefaults = qScopeGuard([] {
        PhosphorAnimation::PhosphorCurve::setDefaultRegistry(nullptr);
        PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(nullptr);
        PhosphorAnimation::QtQuickClockManager::setDefaultManager(nullptr);
    });

    // The pages, built into the app. They register into the
    // ApplicationController of `root`, which the host navigates.
    PlasmaZones::CompositionRoot root;

    // The host tier. Declared after `root`, so it is destroyed first: it holds
    // the ApplicationController of `root`, and its navigator calls the page
    // registry of `root`. The page registry resolves an address among the
    // built-in pages (the mode, the counterparts and the anchor).
    Facet::SettingsHost host(root.app());
    host.setNavigator([&root](const QString& address) {
        root.pageRegistry()->navigateTo(address);
    });

    // Claim the D-Bus name so that future launches forward to this one. When
    // the claim fails, another instance claimed it after the check above:
    // forward to it and exit.
    if (!checkPages && !host.claimInstance()) {
        qCWarning(PlasmaZones::lcCore) << "D-Bus service already owned; forwarding to running instance";
        if (Facet::forwardToRunningInstance(requestedAddress)) {
            return 0;
        }
        // D-Bus name is taken but we can't reach the owner — bail out
        // rather than running a second instance without single-instance support.
        qCCritical(PlasmaZones::lcCore) << "Cannot register D-Bus service and cannot reach existing instance; exiting";
        return 1;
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

    // The live DECORATION preview's SurfaceShaderItem stages need no
    // registration: they and the SurfaceDecoration.qml chain host ship in the
    // org.phosphor.surface module linked into this binary.
    // The raw rendering-library shader item, for the live ANIMATION preview:
    // the preview pane instantiates one over the stand-in card and drives its
    // iTime as a real transition leg's clock would. The daemon never creates
    // this from QML (SurfaceAnimator builds its legs in C++), so the
    // registration exists only where the preview pane lives.
    qmlRegisterType<PhosphorRendering::ShaderEffect>("PlasmaZones", 1, 0, "AnimationShaderItem");
    // The same rendering-library item again under a pointer name, for the live
    // POINTER preview. A separate registration rather than reuse of
    // AnimationShaderItem only so the QML reads as the family it belongs to.
    // Both names resolve to the one C++ type, so instanceof and qobject_cast
    // treat them as the same item.
    // The compositor draws pointer packs itself and never creates this from
    // QML, so the registration exists only where the preview lives.
    qmlRegisterType<PhosphorRendering::ShaderEffect>("PlasmaZones", 1, 0, "PointerShaderItem");

    // Global settings search, set up BEFORE the engine so everything here
    // outlives ~QQmlApplicationEngine. Declaration order is the lifetime
    // contract, in three layers:
    //   1. The provider unique_ptr locals come FIRST so they outlive
    //      searchController, which holds them non-owning with no removal
    //      path (ISearchProvider is not a QObject, so no parent applies).
    //   2. searchController is an UNPARENTED unique_ptr local declared after
    //      them. An owner inside `root` would destroy it inside
    //      ~CompositionRoot's child teardown, AFTER these providers are
    //      gone, and ~CompositionRoot's own body emits signals wired to
    //      invalidate() (refreshLabels → dataChanged), which recomputes
    //      synchronously when a query is pending and dereferences every
    //      registered provider in buildIndex().
    //   3. `engine` is declared later still, so the QML side drops its
    //      references before any of this tears down.
    auto layoutsProvider = std::make_unique<PlasmaZones::LayoutsSearchProvider>(root.layoutStore());
    auto rulesProvider = std::make_unique<PlasmaZones::RulesSearchProvider>(root.rulesPage());
    auto profilesProvider = std::make_unique<PlasmaZones::ProfilesSearchProvider>(root.profilesPage());
    auto searchController = std::make_unique<PhosphorControl::SearchController>(root.app(), nullptr);
    PlasmaZones::seedSearchCatalog(searchController.get(), root.labels(), *root.app()->registry());
    searchController->registerProvider(layoutsProvider.get());
    searchController->registerProvider(rulesProvider.get());
    searchController->registerProvider(profilesProvider.get());
    QObject::connect(root.layoutStore(), &PlasmaZones::LayoutStore::layoutsChanged, searchController.get(),
                     &PhosphorControl::SearchController::invalidate);
    if (root.rulesPage() != nullptr && root.rulesPage()->model() != nullptr) {
        // Both add/remove (countChanged) and any in-place edit (rename,
        // match-summary, … via dataChanged) must refresh the index. invalidate()
        // is lazy, so over-firing on unrelated role changes is cheap.
        QObject::connect(root.rulesPage()->model(), &PlasmaZones::RuleModel::countChanged, searchController.get(),
                         &PhosphorControl::SearchController::invalidate);
        QObject::connect(root.rulesPage()->model(), &PlasmaZones::RuleModel::dataChanged, searchController.get(),
                         &PhosphorControl::SearchController::invalidate);
    }

    if (root.profilesPage() != nullptr && root.profilesPage()->bridge() != nullptr) {
        // One signal covers the lot: profilesChanged fires on create, rename,
        // duplicate, delete, import, reparent, and activation.
        QObject::connect(root.profilesPage()->bridge(), &PlasmaZones::ProfileStore::profilesChanged,
                         searchController.get(), &PhosphorControl::SearchController::invalidate);
    }

    // Apply the user's per-event animation TIMING overrides
    // (`Animations/MotionProfileTree`) to the bootstrap registry, and keep
    // them applied. The bootstrap ctor cannot do this itself: it runs before
    // the app exists, and the tree changes while the app is open.
    // Without it this process resolves every event at the family seed while
    // the daemon animates at the user's value.
    if (auto* appSettings = root.settings()) {
        // One call rather than four hand-written steps. The editor does the
        // same, and the two had already drifted doing it separately.
        animationBootstrap.bindToSettings(*appSettings, /*keepLive=*/true);
    }

    QQmlApplicationEngine engine;
    Facet::SettingsHost::addSharedQmlImportDirectory(engine, QStringLiteral(PLASMAZONES_SETTINGS_QML_IMPORT_DIR));

    auto* localizedContext = new PhosphorLocalizedContext(&engine);
    engine.rootContext()->setContextObject(localizedContext);

    engine.rootContext()->setContextProperty(QStringLiteral("appSettings"), root.settings());
    engine.rootContext()->setContextProperty(QStringLiteral("hostSettings"), root.hostSettings());
    engine.rootContext()->setContextProperty(QStringLiteral("searchController"), searchController.get());

    host.navigateTo(requestedAddress);

    // The shell reads the app-wide state, the profile staging and the
    // workspaces feature through these, and hands each page and dialog the
    // slices that it reads. `controller` is the ApplicationController that
    // drives the sidebar, the breadcrumbs and the footer.
    engine.setInitialProperties({
        {QStringLiteral("controller"), QVariant::fromValue<QObject*>(root.app())},
        {QStringLiteral("appState"), QVariant::fromValue<QObject*>(root.appState())},
        {QStringLiteral("profiles"), QVariant::fromValue<QObject*>(root.profilesPage())},
        {QStringLiteral("workspaces"), QVariant::fromValue<QObject*>(root.namedWorkspaces())},
        {QStringLiteral("layoutLibrary"), QVariant::fromValue<QObject*>(root.layoutLibrary())},
        {QStringLiteral("scope"), QVariant::fromValue<QObject*>(root.monitorScope())},
    });

    engine.loadFromModule("org.plasmazones.settings", "Main");

    if (engine.rootObjects().isEmpty()) {
        qCCritical(PlasmaZones::lcCore) << "Failed to load settings QML";
        return 1;
    }

    // Background-compile every settings QML unit — the pages AND the shared
    // child component types they use (SettingsCard, AnimationEventCard,
    // AnimationProfileEditor, CurveThumbnail, …). A page's child component
    // types compile LAZILY on first instantiation, not when the page's own
    // unit compiles, so the first navigation to a page otherwise pays that
    // first-time child compilation — which measurement showed dominates
    // first-visit cost (e.g. Rules' first build was ~1560 ms, ~1300 ms
    // of it child compilation; warmed it drops to ~260 ms). Compiling here,
    // asynchronously (on the type-loader thread, never blocking the UI) and
    // holding the components so the engine keeps the compiled units cached,
    // means PageHost's Loader pays construction only on first visit.
    //
    // `warmComponents` is declared after `engine` so it is destroyed BEFORE
    // the engine (the components reference it). Compilation only — no
    // instantiation — so no page `onCompleted` side effects run here.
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
        return PlasmaZones::PageCheck::run(engine, root, warmComponents);
    }

    return app.exec();
}
