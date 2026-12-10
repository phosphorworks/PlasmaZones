// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The CompositionRoot constructor and destructor: one long, ordered wiring and
// teardown pair whose declaration-order and disconnect-before-reset contracts
// refer to each other in sequence (see the in-body banners).

#include "app/compositionroot.h"
#include "services/settingsedits.h"
#include <PhosphorEngineRuntime/ConfigLogging.h>
#include "common/engineruntimenamespace.h"

#include "stores/shaderpresetbridge.h"

#include <PhosphorShaders/ShaderPresetStore.h>
#include <PhosphorWorkspaces/WorkspaceReconciler.h>

#include "pages/namedworkspaces.h"
#include "rules/rulelookups.h"
#include "pages/pagedata.h"
#include "pages/pagekeys.h"
#include "pages/scrollingconstants.h"
#include "pages/animationconstants.h"
#include "pages/generalpagecontroller.h"
#include "utils/registryshaderpreviewbackend.h"
#include "shaderpreview/shaderpreviewcontroller.h"
#include "pages/snappingtriggers.h"
#include "pages/scrollingtriggers.h"
#include "pages/tilingtriggers.h"
#include "utils/virtualscreenutils.h"
#include <PhosphorEngineRuntime/ConfigBackends.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include "config/settingsvaluelabels.h"
#include "config/configmigration.h"
#include <PhosphorEngineRuntime/LayoutPreviewSerialize.h>
#include <PhosphorEngineRuntime/ScreenIdResolver.h>
#include <PhosphorEngineRuntime/LayoutBundleBuilder.h>
#include <PhosphorEngineRuntime/Constants.h>
#include <PhosphorEngineRuntime/GeometryUtils.h>
#include <PhosphorZones/LayoutComputeService.h>
#include <PhosphorZones/ScrollingTemplate.h>
#include <PhosphorZones/ScrollingTemplateStore.h>
#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorEngineRuntime/Utils.h>
#include "phosphor_i18n.h"
#include "utils/dbusutils.h"
#include "pageadapter.h"
#include "services/settingsstagingdomain.h"
#include "version.h"

#include <PhosphorIdentity/VirtualScreenId.h>
#include <PhosphorProtocol/ClientHelpers.h>
// std::make_unique<RuleStore> in the ctor needs the complete
// type. The header forward-declares it to avoid pulling the
// dependency graph into every consumer of this header.
#include <PhosphorRules/RuleStore.h>
#include <PhosphorRules/RuleStoreWatcher.h>

#include <PhosphorEngineRuntime/ShaderRegistry.h>
#include "pages/overlayspagecontroller.h"

#include <PhosphorAnimation/AnimationShaderRegistry.h>
#include <PhosphorFsLoader/SchemaValidator.h>
#include <PhosphorPointer/PointerShaderRegistry.h>
#include <PhosphorSurface/SurfaceShaderRegistry.h>
#include <PhosphorLayoutApi/LayoutId.h>
#include <PhosphorLayoutApi/LayoutPreview.h>
#include <PhosphorScreens/ScreenIdentity.h>
#include <PhosphorScreens/VirtualScreen.h>
#include <PhosphorTiles/AlgorithmRegistry.h>
#include <PhosphorTiles/ITileAlgorithmRegistry.h>
#include <PhosphorTiles/ScriptedAlgorithmLoader.h>
#include <PhosphorTiles/TilingAlgorithm.h>
#include <PhosphorTiles/TilingState.h>
#include <PhosphorZones/IZoneLayoutRegistry.h>
#include <PhosphorZones/Layout.h>
#include <PhosphorZones/ZonesLayoutSource.h>

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>
#include <QWindow>

#include <algorithm>
#include <memory>

namespace PlasmaZones {

namespace {

// Materialize + register the XDG search dirs for a settings-side shader-pack
// registry (animation / surface): system dirs reversed to lowest-priority-first
// (the loaders reverse-iterate this list and take the first hit, so the LAST
// dir registered wins, yielding user > sys-high > ... > sys-low once the user
// dir is appended last), user dir created up-front so the watcher attaches a
// direct watch instead of a parent-watch proxy.
// @p subdir is the ConfigDefaults::user*Subdir() constant (leading '/'):
// stripped for locateAll's relative-path arg, kept for the writable-base join.
template<typename Registry>
void registerXdgPackDirs(Registry* registry, const QString& subdir)
{
    QStringList dirs =
        QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, subdir.mid(1), QStandardPaths::LocateDirectory);
    std::reverse(dirs.begin(), dirs.end());
    const QString userDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + subdir;
    if (!dirs.contains(userDir))
        dirs.append(userDir);
    QDir().mkpath(userDir);
    registry->setUserPath(userDir);
    registry->addSearchPaths(dirs);
}

} // namespace

CompositionRoot::~CompositionRoot()
{
    // m_profilesPage is a unique_ptr member for the ordering it needs (see its
    // declaration): its ProfileStore borrows m_rulesPage, and member resets run
    // before ~QObject of m_owner reaches the raw children, so it is gone while the
    // RuleController it borrows is still alive.

    // Tear down the RuleController's label lookups while the state they
    // read (the catalog, the scope, the registries and the rest) is still
    // alive. Members destruct in reverse declaration order BEFORE ~QObject of m_owner
    // tears down child QObjects, so by the time ~RuleController runs as part
    // of the QObject teardown, that state is already gone. Any model-signal
    // slot that reaches a lookup during teardown would deref destroyed
    // state.
    if (m_rulesPage) {
        RuleLookups::clear(*m_rulesPage);
    }

    // Drop the preset bridges, then the store. This is what makes the
    // `if (m_presetStore)` guard on the four seeding lambdas a real guard: they
    // are connected with m_owner as context, so Qt severs them in ~QObject, which
    // runs AFTER these unique_ptr members are destroyed — without this the guard
    // could only ever have read an already-destroyed pointer, which is the
    // failure it was written to prevent. Bridges first, because each BORROWS the
    // store by reference (the same reason they are declared after it).
    m_animationPresets.reset();
    m_surfacePresets.reset();
    m_pointerPresets.reset();
    m_overlayPresets.reset();
    m_presetStore.reset();

    // Drop the registry's borrow of the template store, the same posture the
    // lookups above take: the injection is a raw pointer with no owner-side
    // notification, so anything reaching the registry during the remainder of
    // teardown must find it unwired rather than pointing at a store that is
    // about to go. The declaration order in the header already outlives the
    // registry; this makes the contract explicit at the one injection site.
    if (m_localLayoutManager)
        m_localLayoutManager->setScrollingTemplateStore(nullptr);
}

CompositionRoot::CompositionRoot()
    // m_localRuleStore is constructed first (declared before m_settings) so the
    // single shared store exists before m_settings borrows it. Parent stays
    // null on m_settings — it is a value member, not a QObject child of m_owner.
    : m_localRuleStore(std::make_unique<PhosphorRules::RuleStore>(ConfigDefaults::rulesFilePath()))
    , m_localRuleStoreWatcher(std::make_unique<PhosphorRules::RuleStoreWatcher>(*m_localRuleStore))
    // Comma-expression: install the library-level screen-id resolver, then store
    // `true`. Runs BEFORE m_settings (next) whose constructor load()s and
    // migrates per-screen override keys via idForName — so the very first load
    // canonicalises connector names to EDID instead of silently no-op'ing.
    // First call initializes the static; later constructions reuse it.
    , m_screenIdResolverReady((ensureScreenIdResolver(), true))
    , m_settings(m_localRuleStore.get(), nullptr)
    , m_hostSettings(&m_settings)
    , m_screenHelper(&m_settings, &m_owner)
    , m_localAlgorithmRegistry(std::make_unique<PhosphorTiles::AlgorithmRegistry>(nullptr))
    , m_localLayoutManager(
          std::make_unique<PhosphorZones::LayoutRegistry>(m_localRuleStore.get(), ConfigDefaults::layoutsSubdir()))
{
    // Settings loaded config.json in its constructor. Note the quarantine
    // copies now, before anything slower runs: a daemon starting alongside
    // could move the file aside in between, and its copy must not count as
    // one that was already there.
    m_sessionServices.settings = &m_settings;
    m_sessionServices.pages = m_pages.get();
    m_sessionServices.staging = &m_staging;
    m_sessionServices.screens = &m_screenHelper;
    m_sessionServices.localRuleStore = m_localRuleStore.get();
    m_session = std::make_unique<SettingsSession>(m_sessionServices);
    // The screen-id resolver is installed in the member-init list (see
    // m_screenIdResolverReady) so it is ready before m_settings load()s. It
    // lives in libs/plasmazones-core/src/common/screenidresolver.{h,cpp} so daemon/editor/settings
    // share one install-once helper.

    // Auto-discovery pattern: every linked provider library has
    // already registered a builder via static-init. The settings app just
    // publishes the registries it owns via the shared helper
    // (buildStandardLayoutSourceBundle) so the context-wiring is the
    // same across daemon/editor/settings. Adding a new engine library
    // doesn't require editing this file unless the engine demands a
    // service the settings app doesn't already publish.
    m_localTemplateStore =
        std::make_unique<PhosphorZones::ScrollingTemplateStore>(ConfigDefaults::scrollingTemplatesSubdir());
    m_localTemplateStore->loadTemplates();
    buildStandardLayoutSourceBundle(m_localSources, m_localLayoutManager.get(), m_localAlgorithmRegistry.get(),
                                    m_localTemplateStore.get());
    m_localLayoutManager->setScrollingTemplateStore(m_localTemplateStore.get());

    // Begin watching rules.json for external writes. Complements the
    // daemon's rulesChanged D-Bus signal (reloadLocalRuleStore) so the
    // in-process LayoutRegistry's assignment cascade stays fresh even with no
    // daemon running; the store's idempotent load() makes the overlap a no-op.
    m_localRuleStoreWatcher->start();

    // The layout list. The store wires its registry handler in its
    // constructor, so the first load below is routed through it.
    // ZonesLayoutSource self-wires to the registry's unified
    // ILayoutSourceRegistry::contentsChanged, so later reads through the local
    // source reflect current geometry once the store has recalculated it.
    m_layoutStore =
        std::make_unique<LayoutStore>(*m_localLayoutManager, m_localSources, *m_localTemplateStore, &m_owner);
    m_sessionServices.layoutStore = m_layoutStore.get();
    // The SnapToZone picker's zone-name list and the Zone condition's zone
    // options come from the registry's Zone objects, so every registry reload
    // refreshes them, before the store publishes the list.
    QObject::connect(m_layoutStore.get(), &LayoutStore::registryReloaded, &m_owner, [this]() {
        if (m_rulesPage) {
            m_rulesPage->refreshZoneLists();
        }
    });
    // Load the user's layouts now, so the list is populated before any page
    // reads it and before the first daemon read.
    m_layoutStore->loadLocal();

    // Load scripted algorithms so they appear in the algorithm dropdown.
    // The daemon owns its own AlgorithmRegistry + loader; the settings app
    // runs in a separate process and binds to its own per-process registry
    // (m_localAlgorithmRegistry) so picker-side previews stay live even
    // when the daemon is down.
    //
    // Owned by unique_ptr (not parented to m_owner) so reverse member-
    // destruction tears the loader down BEFORE m_localAlgorithmRegistry.
    // Parenting to m_owner would defer destruction to ~QObject, which runs
    // AFTER the registry's unique_ptr has already been reset — a UAF in
    // ~ScriptedAlgorithmLoader's unregisterAlgorithm loop.
    m_scriptLoader = std::make_unique<PhosphorTiles::ScriptedAlgorithmLoader>(scriptedAlgorithmSubdir(),
                                                                              m_localAlgorithmRegistry.get());

    // Algorithm-registry / scripted-loader surface. Owned via unique_ptr so
    // reverse-order destruction runs the service's dtor (which disconnects
    // its watchers) BEFORE m_scriptLoader and m_localAlgorithmRegistry
    // reset — the service holds raw-pointer borrows of both.
    //
    // Construct the service and wire all algorithmsChanged consumers
    // BEFORE scanAndRegister so the canonical
    //   make_unique → connect → scanAndRegister
    // ordering holds — the empty→populated `algorithmsChanged` emit
    // from the initial scan must reach every subscriber, otherwise a
    // future consumer that relies on the transition (rather than
    // querying availableAlgorithms() directly) silently misses initial
    // population.
    m_algorithmService = std::make_unique<AlgorithmService>(m_settings, *m_localAlgorithmRegistry, *m_scriptLoader);

    // Also refresh the layout list when scripted algorithms change (hot-reload):
    // LayoutComboBox's model includes autotile entries from the registry.
    QObject::connect(m_scriptLoader.get(), &PhosphorTiles::ScriptedAlgorithmLoader::algorithmsChanged,
                     m_layoutStore.get(), &LayoutStore::layoutsChanged);

    m_scriptLoader->scanAndRegister();

    // All D-Bus broadcast subscriptions (settings reload, layout
    // mutations, virtual desktop / activity changes, rules mirror) are wired by
    // the subscribeToDaemon of each service below. Any subscription that returns false at
    // construction is appended to @c failedSubscriptions so the post-ctor
    // summary below can surface them in one batched warning.
    QStringList failedSubscriptions;
    m_session->subscribeToDaemon(failedSubscriptions);
    m_layoutStore->subscribeToDaemon(failedSubscriptions);

    // Seed the primary scale that the local previews read. The store
    // refreshes it again when the primary screen changes.
    m_layoutStore->refreshPrimaryScreenScale();

    // Forward daemon running state changes and refresh data when daemon starts
    QObject::connect(&m_daemonController, &DaemonController::runningChanged, &m_owner, [this]() {
        if (m_daemonController.isRunning()) {
            // The freshly started daemon has just read the current rendering
            // config, so the General page's "restart required" banner must
            // stop comparing against the values this app started with.
            if (m_hostRendering) {
                m_hostRendering->rebaselineStartupSnapshots();
            }
            // Daemon just came online — reload all D-Bus-dependent data.
            // LayoutStore::scheduleLoad() and ScreenHelper::refreshScreens()
            // emit their own NOTIFY (layoutsChanged / screensChanged).
            m_layoutStore->scheduleLoad();
            m_layoutStore->refreshPrimaryScreenScale();
            // The catalog compares before and after, and announces only a
            // desktop or activity list that changed.
            m_catalog->refreshAfterDaemonStart();
            m_screenHelper.refreshScreens();
            m_screenAssignments->scheduleRefresh();
        }
    });

    // Every Settings NOTIFY is an edit of the active page, and every
    // per-screen override signal a value-blind one (SettingsSession). They
    // are wired before any page binds Settings, so an edit is marked before
    // the pages rebind.
    m_session->connectSettingsEdits();

    // Dynamic workspaces: the named-list forward and the inputs of
    // workspacesActive. Every workspace chord and slot target is a Settings
    // Q_PROPERTY, so the meta-object loop above already wires their dirty
    // tracking.
    // The layouts, virtual desktops and activities that several pages show
    // names from. It owns the desktops and the activities. The disabled
    // entries of a desktop or an activity that is absent now stay, and apply
    // again when it is back.
    m_catalog = new SettingsCatalog(*m_layoutStore, &m_owner);
    m_sessionServices.catalog = m_catalog;
    m_catalog->subscribeToDaemon(failedSubscriptions);
    m_workspaces = new NamedWorkspaces(
        m_settings, m_hostSettings,
        [this] {
            // Read off the daemon's own desktop count (getVirtualDesktopCount,
            // kept current through virtualDesktopCountChanged), so the settings
            // app needs no KWin listener of its own. A count that did not come
            // from the daemon is the display fallback of 1 and says nothing
            // about the cap.
            return m_catalog->virtualDesktopCountFromDaemon()
                && m_catalog->virtualDesktopCount() >= PhosphorWorkspaces::WorkspaceReconciler::DefaultDesktopCap;
        },
        PhosphorWorkspaces::WorkspaceReconciler::DefaultDesktopCap, &m_owner);
    m_sessionServices.workspaces = m_workspaces;
    QObject::connect(m_catalog, &SettingsCatalog::virtualDesktopsChanged, m_workspaces, &NamedWorkspaces::atCapChanged);

    // An external config reload parks while the user has unsaved edits, so it
    // drains on the same signal the dirty tracking above emits.
    QObject::connect(m_pages.get(), &PageRegistry::dirtyPagesChanged, m_session.get(),
                     &SettingsSession::maybeDrainPendingExternalReload);

    // The pages whose settings are data (pagedata.h) bind them through one
    // value source. The Editor.* settings lack Q_PROPERTY on Settings, so the
    // meta-object loop above misses them: the page's changed() drives dirty
    // tracking here.
    m_settingsValues = std::make_unique<SettingsValueSource>(m_settings);
    // The per-monitor scope that every per-monitor page shares as its `scope`
    // part. The screen list moves are wired with the other screen signals.
    m_monitorScope = new MonitorScope(
        [this] {
            return m_screenHelper.screens();
        },
        &m_owner);
    // The app-wide state, as slices. Each slice holds the page registry or
    // the session, the owners of its data. The shell gets the whole object,
    // and a page gets the slices it reads as parts.
    m_settingsTransfer = new SettingsTransfer(m_settings, &m_owner);
    // An import replaced the files on disk: adopt them the way Discard adopts
    // a reverted state. A reload deferred by onExternalSettingsChanged() would
    // have done the same, so its flag drops.
    QObject::connect(m_settingsTransfer, &SettingsTransfer::imported, m_session.get(),
                     &SettingsSession::adoptImportedFiles);
    m_appState =
        new AppState(*m_pages, *m_session, m_settingsTransfer, loadWhatsNewHistory(), &m_daemonController, &m_owner);
    QObject::connect(m_session.get(), &SettingsSession::pageResetFailed, m_appState->edits(),
                     &EditActions::resetFailed);
    QObject::connect(m_session.get(), &SettingsSession::pageDiscardFailed, m_appState->edits(),
                     &EditActions::discardFailed);
    QObject::connect(m_session.get(), &SettingsSession::configUnreadableChanged, m_appState->configFile(),
                     &ConfigFileState::unreadableChanged);
    QObject::connect(m_session.get(), &SettingsSession::configWriteFailed, m_appState->configFile(),
                     &ConfigFileState::writeFailed);
    QObject::connect(m_session.get(), &SettingsSession::configQuarantined, m_appState->configFile(),
                     &ConfigFileState::quarantined);
    // The Overview page. Its edits are staged assignments, not config: the
    // session keeps their dirty mark (the external-edit envelope of
    // "overview"), Apply and Discard. A change of the dirty set covers an
    // edit, an Apply, a Discard and a Reset, so the page reads its state again
    // on it. A per-monitor override can change the strip axis.
    m_screenAssignments = new ScreenAssignments(
        m_settings, m_staging, *m_catalog,
        [this] {
            return m_daemonController.isRunning();
        },
        &m_owner);
    QObject::connect(m_screenAssignments, &ScreenAssignments::edited, &m_owner, [this] {
        m_session->setNeedsSave(true);
    });
    // currentActivityChanged lands in activitiesChanged too, and each
    // screen's state names the current activity.
    QObject::connect(m_catalog, &SettingsCatalog::activitiesChanged, m_screenAssignments,
                     &ScreenAssignments::scheduleRefresh);
    m_screenAssignments->subscribeToDaemon(failedSubscriptions);
    QObject::connect(&m_daemonController, &DaemonController::runningChanged, m_screenAssignments,
                     &ScreenAssignments::daemonRunningChanged);
    // A per-screen override change can move the strip direction of a screen,
    // which MonitorStatePage re-reads.
    for (void (Settings::*signal)() :
         {&Settings::perScreenAutotileSettingsChanged, &Settings::perScreenSnappingSettingsChanged,
          &Settings::perScreenZoneSelectorSettingsChanged, &Settings::perScreenScrollingZoneSelectorSettingsChanged,
          &Settings::perScreenScrollingSettingsChanged}) {
        QObject::connect(&m_settings, signal, m_screenAssignments, &ScreenAssignments::stripAxisChanged);
    }
    QObject::connect(m_pages.get(), &PageRegistry::dirtyPagesChanged, m_screenAssignments,
                     &ScreenAssignments::stagingChanged);
    m_overviewPage =
        new ConfigPage(QStringLiteral("overview"), *m_settingsValues, {},
                       {{QStringLiteral("scope"), QVariant::fromValue<QObject*>(m_monitorScope)},
                        {QStringLiteral("catalog"), QVariant::fromValue<QObject*>(m_catalog)},
                        {QStringLiteral("assignments"), QVariant::fromValue<QObject*>(m_screenAssignments)}},
                       &m_owner);
    // The Virtual Screens page. Its state is staged, not config: the part
    // owns the staged splits, and the controller keeps the dirty mark, Reset
    // and Discard (the "virtualscreens" branches of isPageDirty, resetPage and
    // discardPage). A change of the dirty set covers an edit, an Apply, a
    // Discard and a Reset, so the page reads its configuration again on it.
    m_virtualScreenStaging = new VirtualScreenStaging(&m_owner);
    m_sessionServices.virtualScreens = m_virtualScreenStaging;
    QObject::connect(m_virtualScreenStaging, &VirtualScreenStaging::edited, &m_owner, [this] {
        m_session->setNeedsSave(true);
    });
    QObject::connect(m_pages.get(), &PageRegistry::dirtyPagesChanged, m_virtualScreenStaging,
                     &VirtualScreenStaging::stagingChanged);
    m_virtualScreensPage =
        new ConfigPage(QStringLiteral("virtualscreens"), *m_settingsValues, {},
                       {{QStringLiteral("scope"), QVariant::fromValue<QObject*>(m_monitorScope)},
                        {QStringLiteral("virtualScreens"), QVariant::fromValue<QObject*>(m_virtualScreenStaging)}},
                       &m_owner);
    // The chord recorders of the Editor page and the workspace pages: the
    // `shortcuts` part.
    m_shortcutRecorder = new ShortcutRecorder(m_settings, &m_owner);
    // The Workspaces pages. Their Settings keys are Q_PROPERTY on Settings,
    // and the two HostSettings keys reach dirty tracking through
    // Settings::hostValueChanged, so no changed() of these pages is
    // connected.
    {
        const QVariant workspacesPart = QVariant::fromValue<QObject*>(m_workspaces);
        const QVariant shortcutsPart = QVariant::fromValue<QObject*>(m_shortcutRecorder);
        m_workspacesBehaviorPage =
            new ConfigPage(QStringLiteral("workspaces-behavior"), *m_settingsValues, workspacesBehaviorPageEntries(),
                           {{QStringLiteral("workspaces"), workspacesPart}}, &m_owner);
        m_workspacesNamedPage =
            new ConfigPage(QStringLiteral("workspaces-named"), *m_settingsValues, workspacesNamedPageEntries(),
                           {{QStringLiteral("workspaces"), workspacesPart},
                            {QStringLiteral("scope"), QVariant::fromValue<QObject*>(m_monitorScope)},
                            {QStringLiteral("shortcuts"), shortcutsPart}},
                           &m_owner);
        m_workspacesShortcutsPage = new ConfigPage(
            QStringLiteral("workspaces-shortcuts"), *m_settingsValues, workspacesShortcutsPageEntries(),
            {{QStringLiteral("workspaces"), workspacesPart}, {QStringLiteral("shortcuts"), shortcutsPart}}, &m_owner);
    }
    m_editorPage =
        new ConfigPage(QStringLiteral("editor"), *m_settingsValues, editorPageEntries(),
                       {{QStringLiteral("shortcuts"), QVariant::fromValue<QObject*>(m_shortcutRecorder)}}, &m_owner);
    QObject::connect(m_editorPage, &ConfigPage::changed, m_session.get(), &SettingsSession::onSettingsPropertyChanged);
    m_fontStyles = new FontStyles(&m_owner);
    // The Scrolling.TabIndicator settings are Q_PROPERTY on Settings, so the
    // meta-object loop above already drives dirty tracking for them, and
    // this page's changed() is not connected.
    m_scrollingTabsPage =
        new ConfigPage(QStringLiteral("scrolling-tabs"), *m_settingsValues, scrollingTabsPageEntries(),
                       {{QStringLiteral("fonts"), QVariant::fromValue<QObject*>(m_fontStyles)},
                        {QStringLiteral("scrollingConstants"), PlasmaZones::scrollingConstants()}},
                       &m_owner);
    // Appearance > Overlays > Appearance. Its settings are Q_PROPERTY on
    // Settings too, so its changed() is not connected.
    m_overlaysAppearancePage =
        new ConfigPage(QStringLiteral("overlays-appearance"), *m_settingsValues, overlaysAppearancePageEntries(),
                       {{QStringLiteral("fonts"), QVariant::fromValue<QObject*>(m_fontStyles)}}, &m_owner);
    // The Snapping, Tiling and Scrolling pages that share the trigger lists
    // of their mode, as their `triggers` part. Their settings are Q_PROPERTY on
    // Settings, so their changed() is not connected either.
    const auto triggersPage = [this](const QString& id, const QList<PhosphorControl::ConfigEntry>& entries,
                                     QObject* triggers) {
        return new ConfigPage(id, *m_settingsValues, entries,
                              {{QStringLiteral("triggers"), QVariant::fromValue(triggers)}}, &m_owner);
    };
    m_snappingTriggers = new SnappingTriggers(m_settings, &m_owner);
    m_snappingSimplePage =
        triggersPage(QStringLiteral("snapping-simple"), snappingSimplePageEntries(), m_snappingTriggers);
    m_snappingOverlayBehaviorPage = triggersPage(QStringLiteral("snapping-overlay-behavior"),
                                                 snappingOverlayBehaviorPageEntries(), m_snappingTriggers);
    m_snappingWindowBehaviorPage = triggersPage(QStringLiteral("snapping-window-behavior"),
                                                snappingWindowBehaviorPageEntries(), m_snappingTriggers);
    m_tilingTriggers = new TilingTriggers(m_settings, &m_owner);
    m_tilingBehaviorPage =
        triggersPage(QStringLiteral("tiling-behavior"), tilingBehaviorPageEntries(), m_tilingTriggers);
    // The simple Tiling page binds only the shared cards, which use no
    // trigger list, so it has no part.
    // The per-screen overrides of autotile and of scrolling, which the
    // per-monitor cards of their mode share as their `overrides` part.
    m_autotileOverrides = PerScreenOverrides::autotile(m_settings, &m_owner);
    m_scrollingOverrides = PerScreenOverrides::scrolling(m_settings, &m_owner);
    // The algorithm catalog and the tuning of each algorithm, the `tuning`
    // part of Tiling > Algorithm and of the simple Tiling page. It borrows the
    // algorithm registry, so a unique_ptr declared after the registry destroys
    // it first. The parent m_owner only marks the owner: the unique_ptr deletes
    // it, and ~QObject then finds nothing to delete. Its writes go to the
    // per-algorithm map only, so its changed() drives the dirty mark.
    m_algorithmTuning = std::make_unique<AlgorithmTuning>(
        m_settings, *m_localAlgorithmRegistry,
        [this] {
            return m_algorithmService->availableAlgorithms();
        },
        &m_owner);
    QObject::connect(m_algorithmService.get(), &AlgorithmService::availableAlgorithmsChanged, m_algorithmTuning.get(),
                     &AlgorithmTuning::algorithmsChanged);
    QObject::connect(m_algorithmTuning.get(), &AlgorithmTuning::changed, m_session.get(),
                     &SettingsSession::onSettingsPropertyChanged);
    // The algorithm list and the zone previews: the `algorithms` part of the
    // tiling pages and the library pages.
    m_algorithmCatalog = new AlgorithmCatalog(*m_algorithmService, &m_owner);
    // Tiling > Algorithm and the simple Tiling page. The Algorithm card is
    // per-monitor, and the simple page shows a notice while a monitor has an
    // override of the "algorithm" section, so both have the `scope` and
    // `overrides` parts. The algorithm card reads the `catalog` and the
    // `algorithms` parts. Their settings are Q_PROPERTY on Settings, so their
    // changed() is not connected.
    const auto tilingAlgorithmPage = [this](const QString& id, const QList<PhosphorControl::ConfigEntry>& entries) {
        return new ConfigPage(id, *m_settingsValues, entries,
                              {{QStringLiteral("scope"), QVariant::fromValue<QObject*>(m_monitorScope)},
                               {QStringLiteral("overrides"), QVariant::fromValue<QObject*>(m_autotileOverrides)},
                               {QStringLiteral("tuning"), QVariant::fromValue<QObject*>(m_algorithmTuning.get())},
                               {QStringLiteral("catalog"), QVariant::fromValue<QObject*>(m_catalog)},
                               {QStringLiteral("algorithms"), QVariant::fromValue<QObject*>(m_algorithmCatalog)}},
                              &m_owner);
    };
    m_tilingSimplePage = tilingAlgorithmPage(QStringLiteral("tiling-simple"), tilingSimplePageEntries());
    m_tilingAlgorithmPage = tilingAlgorithmPage(QStringLiteral("tiling-algorithm"), tilingAlgorithmPageEntries());
    m_scrollingTriggers = new ScrollingTriggers(m_settings, &m_owner);
    // Scrolling > Window hosts the Strip direction card, which is
    // per-monitor, so it has the `scope` and `overrides` parts too.
    m_scrollingWindowPage =
        new ConfigPage(QStringLiteral("scrolling-window"), *m_settingsValues, scrollingWindowPageEntries(),
                       {{QStringLiteral("triggers"), QVariant::fromValue<QObject*>(m_scrollingTriggers)},
                        {QStringLiteral("scope"), QVariant::fromValue<QObject*>(m_monitorScope)},
                        {QStringLiteral("overrides"), QVariant::fromValue<QObject*>(m_scrollingOverrides)}},
                       &m_owner);
    // The simple Scrolling page shows a notice while a monitor has an
    // override of the "sizing" section, hosts the per-monitor Strip direction
    // card, and its width rows take their ranges from the scrolling
    // constants.
    m_scrollingSimplePage =
        new ConfigPage(QStringLiteral("scrolling-simple"), *m_settingsValues, scrollingSimplePageEntries(),
                       {{QStringLiteral("triggers"), QVariant::fromValue<QObject*>(m_scrollingTriggers)},
                        {QStringLiteral("scope"), QVariant::fromValue<QObject*>(m_monitorScope)},
                        {QStringLiteral("overrides"), QVariant::fromValue<QObject*>(m_scrollingOverrides)},
                        {QStringLiteral("scrollingConstants"), PlasmaZones::scrollingConstants()}},
                       &m_owner);
    // The Quick Shortcuts pages have no settings: the daemon keeps the slots,
    // and the dirty tracking of the staged slots is isPageDirty's.
    const auto quickShortcutsPage = [this](int wireMode) {
        auto* slots = new QuickLayoutSlots(*m_layoutStore, m_settings, m_staging, wireMode, &m_owner);
        // An edit of one mode marks the page dirty and refreshes the slot
        // cards of every mode, as a reset, a discard or a daemon change does.
        QObject::connect(slots, &QuickLayoutSlots::edited, m_session.get(),
                         &SettingsSession::markQuickLayoutSlotsEdited);
        QObject::connect(m_session.get(), &SettingsSession::quickLayoutSlotsChanged, slots,
                         &QuickLayoutSlots::slotsChanged);
        return new ConfigPage(quickShortcutsPageId(wireMode), *m_settingsValues, {},
                              {{QStringLiteral("quickLayoutSlots"), QVariant::fromValue<QObject*>(slots)}}, &m_owner);
    };
    m_snappingShortcutsPage = quickShortcutsPage(QuickSlotModeSnapping);
    m_tilingShortcutsPage = quickShortcutsPage(QuickSlotModeTiling);
    m_scrollingShortcutsPage = quickShortcutsPage(QuickSlotModeScrolling);
    // The Priority pages have no settings either: each order part stages its
    // order until Save, and the dirty mark of the staged order is
    // isPageDirty's, which an edit reconciles. The library page of the same
    // mode reads the order too, as its `order` part. @p itemsChanged of
    // @p source is the signal that changes the items of the mode.
    const auto orderingPage = [this](const QString& id, PlacementOrder::Mode mode,
                                     PlacementOrder::Candidates candidates, const auto* source, auto itemsChanged,
                                     PlacementOrder*& order) {
        order = new PlacementOrder(m_settings, mode, std::move(candidates), &m_owner);
        QObject::connect(source, itemsChanged, order, &PlacementOrder::itemsChanged);
        QObject::connect(order, &PlacementOrder::edited, &m_owner, [this, id] {
            m_session->reconcilePageDirty(id);
        });
        return new ConfigPage(id, *m_settingsValues, {},
                              {{QStringLiteral("order"), QVariant::fromValue<QObject*>(order)}}, &m_owner);
    };
    const auto layoutRows = [this](bool) {
        return m_layoutStore->layouts();
    };
    m_snappingOrderingPage =
        orderingPage(QStringLiteral("snapping-ordering"), PlacementOrder::Mode::Snapping, layoutRows,
                     m_layoutStore.get(), &LayoutStore::layoutsChanged, m_snappingOrder);
    m_tilingOrderingPage = orderingPage(
        QStringLiteral("tiling-ordering"), PlacementOrder::Mode::Tiling,
        [this](bool withPreviews) {
            QVariantList rows = m_algorithmService->availableAlgorithms();
            if (withPreviews) {
                // Stamp the preview here rather than in a QML loop over the
                // rows, which would cost the page one invokable round-trip per
                // row. Each stamp runs the algorithm to lay out its preview
                // zones, which is why a move asks for no previews.
                for (QVariant& row : rows) {
                    QVariantMap map = row.toMap();
                    const QString id = map.value(QStringLiteral("id")).toString();
                    if (!id.isEmpty()) {
                        map.insert(QStringLiteral("previewZones"),
                                   m_algorithmService->generateAlgorithmDefaultPreview(id));
                        row = map;
                    }
                }
            }
            return rows;
        },
        m_algorithmService.get(), &AlgorithmService::availableAlgorithmsChanged, m_tilingOrder);
    m_scrollingOrderingPage =
        orderingPage(QStringLiteral("scrolling-ordering"), PlacementOrder::Mode::Scrolling, layoutRows,
                     m_layoutStore.get(), &LayoutStore::layoutsChanged, m_scrollingOrder);
    m_sessionServices.snappingOrder = m_snappingOrder;
    m_sessionServices.tilingOrder = m_tilingOrder;
    m_sessionServices.scrollingOrder = m_scrollingOrder;

    // The two drag selector pages are per-monitor: the `scope` part and the
    // `overrides` part of their selector. Their settings are Q_PROPERTY on
    // Settings, so their changed() is not connected. Both show the same
    // preview size presets.
    const QVariantMap previewSizes{
        {QStringLiteral("small"), ConfigDefaults::previewWidthSmall()},
        {QStringLiteral("medium"), ConfigDefaults::previewWidth()},
        {QStringLiteral("large"), ConfigDefaults::previewWidthLarge()},
    };
    const auto zoneSelectorPage = [this, &previewSizes](const QString& id,
                                                        const QList<PhosphorControl::ConfigEntry>& entries,
                                                        PerScreenOverrides* overrides) {
        return new ConfigPage(id, *m_settingsValues, entries,
                              {{QStringLiteral("scope"), QVariant::fromValue<QObject*>(m_monitorScope)},
                               {QStringLiteral("overrides"), QVariant::fromValue<QObject*>(overrides)},
                               {QStringLiteral("previewSizes"), previewSizes}},
                              &m_owner);
    };
    m_snappingZoneSelectorPage =
        zoneSelectorPage(QStringLiteral("snapping-zoneselector"), snappingZoneSelectorPageEntries(),
                         PerScreenOverrides::zoneSelector(m_settings, &m_owner));
    m_scrollingZoneSelectorPage =
        zoneSelectorPage(QStringLiteral("scrolling-zoneselector"), scrollingZoneSelectorPageEntries(),
                         PerScreenOverrides::scrollingZoneSelector(m_settings, &m_owner));
    // Scrolling > Columns binds the "sizing" section of the scrolling
    // overrides. Its settings are Q_PROPERTY on Settings, so its changed() is
    // not connected.
    m_scrollingColumnsPage =
        new ConfigPage(QStringLiteral("scrolling-columns"), *m_settingsValues, scrollingColumnsPageEntries(),
                       {{QStringLiteral("scope"), QVariant::fromValue<QObject*>(m_monitorScope)},
                        {QStringLiteral("overrides"), QVariant::fromValue<QObject*>(m_scrollingOverrides)},
                        {QStringLiteral("scrollingConstants"), PlasmaZones::scrollingConstants()}},
                       &m_owner);

    // Appearance > Decorations > General. Its Gaps card is per-monitor (the
    // "gap" section of the autotile overrides). Its settings are Q_PROPERTY
    // on Settings, so its changed() is not connected.
    m_windowAppearancePage =
        new ConfigPage(QStringLiteral("window-appearance"), *m_settingsValues, windowAppearancePageEntries(),
                       {{QStringLiteral("scope"), QVariant::fromValue<QObject*>(m_monitorScope)},
                        {QStringLiteral("overrides"), QVariant::fromValue<QObject*>(m_autotileOverrides)},
                        {QStringLiteral("view"), QVariant::fromValue<QObject*>(m_appState->view())}},
                       &m_owner);

    // General page — its `general` part owns the rendering-backend picker
    // data, the shader frame-rate and audio-spectrum bounds with the cava
    // probe, and the window-filtering bounds. Its startup backend snapshot is captured at ctor
    // time, so this must run AFTER m_settings is fully initialized (which is
    // guaranteed by it being a value member: the member-init list runs to
    // completion before any of this ctor body does. Declaration position has
    // nothing to do with it — m_localRuleStore is the first member, and says
    // so itself).
    m_generalController = new GeneralPageController(&m_owner);
    m_hostRendering = new HostRendering(m_hostSettings, &m_owner);
    // Its keys are Q_PROPERTY on Settings, and the two HostSettings keys reach
    // dirty tracking through Settings::hostValueChanged, so no changed() of
    // this page is connected.
    m_generalPage =
        new ConfigPage(QStringLiteral("general"), *m_settingsValues, generalPageEntries(),
                       {{QStringLiteral("general"), QVariant::fromValue<QObject*>(m_generalController)},
                        {QStringLiteral("rendering"), QVariant::fromValue<QObject*>(m_hostRendering)},
                        {QStringLiteral("daemon"), QVariant::fromValue<QObject*>(m_appState->daemon())},
                        {QStringLiteral("view"), QVariant::fromValue<QObject*>(m_appState->view())},
                        {QStringLiteral("edits"), QVariant::fromValue<QObject*>(m_appState->edits())},
                        {QStringLiteral("transfer"), QVariant::fromValue<QObject*>(m_appState->transfer())}},
                       &m_owner);

    // Animation shader registry — settings-side mirror of the daemon's.
    // Both processes scan the same XDG dirs independently; FS watching
    // keeps each in sync without IPC. Mirrors daemon.cpp:setupAnimation
    // ShaderEffects (XDG search paths + user dir, materialized before
    // registration so the watcher attaches a direct watch).
    m_animationShaderRegistry = new PhosphorAnimationShaders::AnimationShaderRegistry(&m_owner);
    // The centralized subdir constant matches
    // AnimationsPageController::userShaderDirectoryPath so the two
    // settings-side consumers can never drift apart.
    registerXdgPackDirs(m_animationShaderRegistry, ConfigDefaults::userAnimationsSubdir());

    // Animations page sub-controller — Q_PROPERTY surface for the new
    // animation-event drilldown. Both halves of an event persist as config
    // keys since schema v8: timing via Settings::motionProfileTree and the
    // pack assignment via Settings::shaderProfileTree.
    m_animationsPage = new AnimationsPageController(m_animationShaderRegistry, &m_settings, &m_owner);
    m_sessionServices.animations = m_animationsPage;
    // Mark dirty whenever the user has unsaved animation changes the
    // Discard button could revert. We don't auto-clear when pending
    // becomes false (commit/revert do that explicitly) — that would
    // race with `m_session->setNeedsSave(false)` in load()/save().
    QObject::connect(m_animationsPage, &AnimationsPageController::pendingChangesChanged, &m_owner, [this]() {
        if (m_session->loading() || m_session->saving() || !m_animationsPage->hasPendingChanges())
            return;
        // An animations pending-change flip can fire from a daemon-side
        // profile-file watcher or registry repopulation, not just from the
        // user viewing the animations page — target the page explicitly
        // so dirty state attaches to the right tab even when the user is
        // currently viewing a different page. Symmetric with the
        // rules handler below.
        //
        // Prefer the user's current animations sub-page when they're
        // already in the animations branch (animations-windows /
        // animations-overlays / animations-side-panels / animations-
        // shaders) so the dirty marker lands where the edit actually
        // happened, not always on the General sub-page. The daemon-
        // file-watcher case (user off the animations tree) still
        // falls back to "animations-general" as a stable parent.
        const QString activePage = m_pages->activePage();
        const QString animationsTarget =
            activePage.startsWith(QLatin1String("animations-")) ? activePage : QStringLiteral("animations-general");
        m_pages->beginExternalEdit(animationsTarget);
        m_session->setNeedsSave(true);
        m_pages->endExternalEdit();
    });

    // Surface shader registry — settings-side mirror of the daemon's /
    // compositor's. Scans the same XDG surface pack dirs
    // independently; FS watching keeps each in sync without IPC. Mirrors
    // the animation-shader registry block above (XDG search paths + user
    // dir, materialized before registration so the watcher attaches a
    // direct watch).
    m_surfaceShaderRegistry = new PhosphorSurfaceShaders::SurfaceShaderRegistry(&m_owner);
    registerXdgPackDirs(m_surfaceShaderRegistry, ConfigDefaults::userSurfaceSubdir());

    // Pointer shader registry — the fourth pack family, scanning the XDG
    // `plasmazones/pointer` dirs the same way the two registries above scan
    // theirs. Built BEFORE the decoration page: the pointer is a decoration
    // surface, so that page owns the pointer chain and takes this registry.
    m_pointerShaderRegistry = new PhosphorPointerShaders::PointerShaderRegistry(&m_owner);
    registerXdgPackDirs(m_pointerShaderRegistry, ConfigDefaults::userPointerSubdir());

    // ── Shader presets ────────────────────────────────────────────────────
    //
    // After the four pack registries, because the store is seeded from what
    // they have already discovered rather than waiting for a reload that may
    // never come. Before the page controllers below, which hand a bridge to
    // QML.
    m_presetStore = std::make_unique<PhosphorShaders::ShaderPresetStore>(nullptr);
    m_presetStore->load(PhosphorShaders::standardUserPresetRoot(ConfigDefaults::shaderPresetsSubdir()));
    {
        // Push each family's pack-declared presets now, and again on every
        // reload, so a pack dropped in while the window is open brings its
        // presets with it.
        //
        // The projection is PhosphorShaders::seedPackPresets, shared with the
        // daemon and the compositor rather than written out here: all three
        // built the same two hashes from a pack list and whole-family replaced,
        // so a fix to it had to land in all three.
        //
        // Each lambda reaches the store through `m_presetStore` and checks it,
        // rather than capturing a reference into the registry. Every other
        // late-bound dependency of this root is hand-cleared in the
        // destructor precisely so a deferred callback cannot reach a dangling
        // one, and a captured `ShaderPresetRegistry&` could not join that
        // discipline: these are connected with m_owner as context, so Qt
        // disconnects them in ~QObject, which runs AFTER the unique_ptr members
        // are destroyed. An effectsChanged arriving in that window would have
        // seeded freed memory. Asking the owning pointer each time puts this
        // dependency back under the rule the destructor enforces for every
        // other late-bound one, with no extra teardown bookkeeping to forget.
        const auto syncAnimation = [this]() {
            if (m_presetStore && m_animationShaderRegistry) {
                PhosphorShaders::seedPackPresets(m_presetStore->registry(), PhosphorShaders::ShaderFamily::Animation,
                                                 m_animationShaderRegistry->availableEffects());
            }
        };
        const auto syncSurface = [this]() {
            if (m_presetStore && m_surfaceShaderRegistry) {
                PhosphorShaders::seedPackPresets(m_presetStore->registry(), PhosphorShaders::ShaderFamily::Surface,
                                                 m_surfaceShaderRegistry->availableEffects());
            }
        };
        const auto syncPointer = [this]() {
            if (m_presetStore && m_pointerShaderRegistry) {
                PhosphorShaders::seedPackPresets(m_presetStore->registry(), PhosphorShaders::ShaderFamily::Pointer,
                                                 m_pointerShaderRegistry->availableEffects());
            }
        };

        syncAnimation();
        syncSurface();
        syncPointer();
        // Overlay is NOT seeded here: m_overlayShaderRegistry does not exist
        // yet. It is built after the Profiles page, further down this ctor, so seeding it from this block only ever hit
        // its own null guard and every overlay pack's shipped presets stayed invisible to the settings UI. It is
        // seeded, and its reload edge connected, immediately after that registry is built.

        QObject::connect(m_animationShaderRegistry, &PhosphorAnimationShaders::AnimationShaderRegistry::effectsChanged,
                         &m_owner, syncAnimation);
        QObject::connect(m_surfaceShaderRegistry, &PhosphorSurfaceShaders::SurfaceShaderRegistry::effectsChanged,
                         &m_owner, syncSurface);
        QObject::connect(m_pointerShaderRegistry, &PhosphorPointerShaders::PointerShaderRegistry::effectsChanged,
                         &m_owner, syncPointer);

        m_animationPresets =
            std::make_unique<ShaderPresetBridge>(*m_presetStore, PhosphorShaders::ShaderFamily::Animation, &m_owner);
        m_surfacePresets =
            std::make_unique<ShaderPresetBridge>(*m_presetStore, PhosphorShaders::ShaderFamily::Surface, &m_owner);
        m_pointerPresets =
            std::make_unique<ShaderPresetBridge>(*m_presetStore, PhosphorShaders::ShaderFamily::Pointer, &m_owner);
        m_overlayPresets =
            std::make_unique<ShaderPresetBridge>(*m_presetStore, PhosphorShaders::ShaderFamily::Overlay, &m_owner);
    }

    // Decoration drill-down sub-controller. PER-SURFACE scope: edits a
    // DecorationProfileTree (per-surface chains of decoration packs) with a
    // baseline global default + walk-up inheritance. The tree persists via the
    // Settings decorationProfileTreeJson Q_PROPERTY, whose NOTIFY
    // (decorationProfileTreeChanged) the meta-object loop above already routes
    // into onSettingsPropertyChanged for dirty tracking — so the root
    // needs no per-page staging (isDirty/apply/discard are no-ops). It is
    // registered with the framework as a headless domain (the drill-down nav
    // nodes are virtual PageAdapters) in buildApplicationController. It takes
    // both pack registries: `pointer` is one of its surfaces.
    m_decorationPage =
        new DecorationPageController(m_surfaceShaderRegistry, &m_settings, m_pointerShaderRegistry, &m_owner);

    // Rules page sub-controller — the unified rule surface. It owns
    // its own RuleModel and talks to the daemon's
    // org.phosphor_works.Placement.Rules adaptor. Dirty-tracking mirrors the
    // animations page: a staged edit flips needsSave; commit/revert run
    // from the session's save() and load() so they don't race the
    // m_session->setNeedsSave(false) those methods emit.
    m_rulesPage = new RuleController(&m_owner);
    m_sessionServices.rules = m_rulesPage;
    // Attribute rule-model dirtiness to the Rules page. Window appearance and
    // per-monitor gaps are config-backed now (refreshed via
    // perScreenAutotileSettingsChanged, wired above), so the Rules page is the
    // only page riding this shared controller's dirty state.
    // m_session->reconcileRuleBackedDirty() is value-based — it compares the staged model
    // to the last daemon-synced snapshot — so it stays correct even when the
    // shared dirty bit does not transition (e.g. editing a baseline while user
    // rules are already dirty). It is driven off the model's per-EDIT signals
    // (dataChanged / rows{Inserted,Removed,Moved}), plus revert/apply/load
    // completion.
    //
    // NOTE: modelReset is deliberately NOT wired here. The only source of a
    // model reset is RuleController::fetchAndLoad's setRules(), whose
    // beginResetModel/endResetModel fires modelReset SYNCHRONOUSLY *before* the
    // controller re-baselines its saved snapshot (captureSavedSnapshot runs on
    // the next line). Reconciling on modelReset would therefore compare the
    // fresh model against the STALE snapshot and spuriously mark the Rules page
    // dirty on every startup / daemon rulesChanged broadcast. That
    // repopulation is instead handled by the rulesLoaded / revertFinished
    // connections below, which fire AFTER the re-baseline.
    const auto reattributeRuleDirty = [this]() {
        if (m_session->loading() || m_session->saving())
            return;
        m_session->reconcileRuleBackedDirty();
    };
    QObject::connect(m_rulesPage, &RuleController::dirtyChanged, &m_owner, reattributeRuleDirty);
    // rulesLoaded fires after fetchAndLoad re-baselines the snapshot (both the
    // initial/broadcast reload and the revert path), so reconciling here sees the
    // fresh snapshot and clears any dirty the daemon set didn't actually change.
    // revertFinished / applyResult land after load()/save() have run their
    // m_session->setNeedsSave(false) blanket-clear; reconcile unconditionally so a failed
    // revert/push (model still divergent from the snapshot) re-marks the right
    // page, and a successful one leaves both clean.
    QObject::connect(m_rulesPage, &RuleController::rulesLoaded, &m_owner, [this]() {
        m_session->reconcileRuleBackedDirty();
    });
    QObject::connect(m_rulesPage, &RuleController::revertFinished, &m_owner, [this](bool) {
        m_session->reconcileRuleBackedDirty();
    });
    QObject::connect(m_rulesPage, &RuleController::applyResult, &m_owner, [this](bool, const QString&) {
        m_session->reconcileRuleBackedDirty();
    });
    if (m_rulesPage->model() != nullptr) {
        RuleModel* ruleModel = m_rulesPage->model();
        QObject::connect(ruleModel, &QAbstractItemModel::dataChanged, &m_owner, reattributeRuleDirty);
        QObject::connect(ruleModel, &QAbstractItemModel::rowsInserted, &m_owner, reattributeRuleDirty);
        QObject::connect(ruleModel, &QAbstractItemModel::rowsRemoved, &m_owner, reattributeRuleDirty);
        QObject::connect(ruleModel, &QAbstractItemModel::rowsMoved, &m_owner, reattributeRuleDirty);
    }

    // Profiles page — settings-profile CRUD + inheritance. Its ProfileStore is
    // owned internally. The controller stages only the active-profile pointer
    // into the Save footer; the applied config changes ride the normal Settings
    // staging path (owning pages badge value-based). Registered as a headless
    // domain in buildApplicationController() and attached to the "profiles"
    // page (m_profilesConfigPage), so its isDirty / apply / discard
    // participate in the framework's Save/Discard.
    m_profilesPage = std::make_unique<ProfilePageController>(m_settings, *m_rulesPage, &m_owner);
    m_sessionServices.profiles = m_profilesPage.get();

    // Overlay shader registry — settings-side mirror of the daemon's. The
    // PlasmaZones::ShaderRegistry subclass auto-wires the standard system
    // + user search paths (`plasmazones/overlays`), so no extra path
    // bookkeeping is needed here. Assignments live in the config as the
    // OverlayShaderTree (Settings::overlayShaderTree — global baseline +
    // per-layout overrides); the Overlays pages edit that tree and resolve
    // layout names through m_localLayoutManager's catalog.
    //
    // The page controller is a `unique_ptr<>` declared after
    // `m_localLayoutManager` (see header), so member-destructor reverse-order
    // tears it down BEFORE the borrowed layout registry. It does take a QObject
    // parent as well; see its construction below for what that is for.
    m_overlayShaderRegistry = new PlasmaZones::ShaderRegistry(&m_owner);

    // The rule-list label lookups, the two zone enumerators the rule editor's
    // pickers read, and the refreshes that keep them live. Installed exactly
    // once, after the last registry that they read (rules/rulelookups.h).
    RuleLookups::install(*m_rulesPage,
                         {
                             .catalog = *m_catalog,
                             .scope = *m_monitorScope,
                             .workspaces = *m_workspaces,
                             .settings = m_settings,
                             .layouts = *m_localLayoutManager,
                             .animationShaders = *m_animationShaderRegistry,
                             .animations = *m_animationsPage,
                             .overlayShaders = *m_overlayShaderRegistry,
                             .surfaceShaders = *m_surfaceShaderRegistry,
                         });

    // Seed the overlay family's pack-declared presets, and re-seed on every
    // rescan. This lives here rather than with the other three families because
    // the registry it reads did not exist at that point — seeding it there only
    // ever hit a null guard, which is why an overlay pack's shipped presets
    // never appeared in the picker even though overlay packs were the one family
    // that could declare them before this feature existed.
    {
        // No outer `if (m_presetStore)` here: it is unconditionally make_unique'd
        // above with nothing in between that could reset it, so the test could only
        // ever be true. The guard that matters is the one INSIDE the lambda, which
        // runs later and after the destructor has cleared the pointer.
        //
        // Through m_presetStore, not a captured registry reference, for the
        // teardown reason given on the three-family block above.
        const auto syncOverlay = [this]() {
            if (m_presetStore && m_overlayShaderRegistry) {
                PhosphorShaders::seedPackPresets(m_presetStore->registry(), PhosphorShaders::ShaderFamily::Overlay,
                                                 m_overlayShaderRegistry->availableShaders());
            }
        };
        syncOverlay();
        QObject::connect(m_overlayShaderRegistry, &PhosphorShaders::ShaderRegistry::shadersChanged, &m_owner,
                         syncOverlay);
    }

    // Shared live-preview feed (T3.1): backed by the local overlay registry +
    // settings (audio-visualizer config). Owned here (unique_ptr, no QObject
    // parent) so it tears down before m_overlayShaderRegistry / m_settings; the
    // browser bridge below borrows it.
    m_shaderPreviewBackend = std::make_unique<RegistryShaderPreviewBackend>(m_overlayShaderRegistry, &m_settings);
    m_shaderPreviewController = std::make_unique<ShaderPreviewController>(m_shaderPreviewBackend.get());

    // Parented to m_owner because registerPage adopts a page with no parent to
    // m_app (destroyed first), and the unique_ptr would then double-free it on
    // close. The unique_ptr still drives destruction in member order, before
    // the borrowed registries.
    m_overlaysPage = std::make_unique<OverlaysPageController>(m_overlayShaderRegistry, m_localLayoutManager.get(),
                                                              &m_settings, m_shaderPreviewController.get(), &m_owner);

    // The pages that edit or browse the shader domains through their domain
    // controller: a ConfigPage each, with the controller (or its set store)
    // as a part. No changed() of these pages is connected. Overlays > Layouts,
    // Animations > Windows and the simple Animations page own config keys,
    // and the comments below say why for the last two. Overlays > Layouts
    // writes its key through the overlays part, and the key is Q_PROPERTY on
    // Settings.
    const auto domainPage = [this](const QString& id, const QList<PhosphorControl::ConfigEntry>& entries,
                                   const QVariantMap& parts) {
        return new ConfigPage(id, *m_settingsValues, entries, parts, &m_owner);
    };
    const auto part = [](QObject* object) {
        return QVariant::fromValue(object);
    };
    m_animationsSetsPage = domainPage(QStringLiteral("animations-motionsets"), {},
                                      {{QStringLiteral("sets"), part(m_animationsPage->setsBridge())},
                                       {QStringLiteral("dirty"), part(m_appState->dirty())}});
    // A Shaders page takes the presets of its family too: the detail dialog
    // of its browser previews them.
    m_animationsShadersPage = domainPage(QStringLiteral("animations-shaders"), {},
                                         {{QStringLiteral("shaders"), part(m_animationsPage)},
                                          {QStringLiteral("presets"), part(m_animationPresets.get())}});
    // The animation event pages and Animations > Presets edit the per-event
    // trees through the animations controller. That state is not a config
    // entry: the Animations tree keeps their dirty mark, Reset and Discard
    // (animationPageScope()). Windows also has the Focused animation row, a
    // HostSettings key that reaches dirty tracking through
    // Settings::hostValueChanged, so its changed() is not connected.
    const QVariantMap animationParts{{QStringLiteral("shaders"), part(m_animationsPage)},
                                     {QStringLiteral("presets"), part(m_animationPresets.get())}};
    for (const QString& id : animationControllerPageIds()) {
        const bool windows = id == QLatin1String("animations-windows");
        m_animationControllerPages.insert(
            id,
            domainPage(id, windows ? animationsWindowsPageEntries() : QList<PhosphorControl::ConfigEntry>{},
                       animationParts));
    }
    // The simple Animations page lists event cards too, and hosts the two
    // cards of Animations > General, so it has their data. Its settings are
    // Q_PROPERTY on Settings, so its changed() is not connected.
    m_animationsSimplePage =
        domainPage(QStringLiteral("animations-simple"), animationsGeneralPageEntries(), animationParts);
    // Animations > General hosts the same two cards. The `shaders` part gives
    // the profile editor of the timing card its duration bounds, and its curve
    // dialog the spring bounds and the preset save.
    m_animationsGeneralPage = domainPage(QStringLiteral("animations-general"), animationsGeneralPageEntries(),
                                         {{QStringLiteral("animationConstants"), animationConstants()},
                                          {QStringLiteral("shaders"), part(m_animationsPage)}});
    // The decoration surface pages edit the decoration tree through the
    // decoration controller. Their state is not a config entry: the
    // Decorations tree keeps their dirty mark, Reset and Discard
    // (isDecorationPage()). The pointer card takes the pointer presets, and
    // every other card takes the surface presets.
    const QVariantMap decorationSurfaceParts{{QStringLiteral("shaders"), part(m_decorationPage)},
                                             {QStringLiteral("presets"), part(m_surfacePresets.get())},
                                             {QStringLiteral("pointerPresets"), part(m_pointerPresets.get())}};
    for (const QString& id : pageGroupChildren().value(QStringLiteral("decorations-surfaces"))) {
        m_decorationSurfacePages.insert(id, domainPage(id, {}, decorationSurfaceParts));
    }
    m_decorationSetsPage = domainPage(QStringLiteral("decorations-sets"), {},
                                      {{QStringLiteral("sets"), part(m_decorationPage->setsBridge())},
                                       {QStringLiteral("dirty"), part(m_appState->dirty())}});
    m_decorationShadersPage = domainPage(QStringLiteral("decorations-shaders"), {}, decorationSurfaceParts);
    m_overlaysSetsPage = domainPage(QStringLiteral("overlays-sets"), {},
                                    {{QStringLiteral("sets"), part(m_overlaysPage->setsBridge())},
                                     {QStringLiteral("overlays"), part(m_overlaysPage.get())},
                                     {QStringLiteral("dirty"), part(m_appState->dirty())}});
    m_overlaysAssignmentsPage = domainPage(QStringLiteral("overlays-assignments"), overlaysAssignmentsPageEntries(),
                                           {{QStringLiteral("overlays"), part(m_overlaysPage.get())},
                                            {QStringLiteral("presets"), part(m_overlayPresets.get())}});
    m_overlaysShadersPage = domainPage(QStringLiteral("overlays-shaders"), {},
                                       {{QStringLiteral("shaders"), part(m_overlaysPage.get())},
                                        {QStringLiteral("presets"), part(m_overlayPresets.get())}});
    // A refusal of a domain controller can come while another page is shown,
    // so the shell shows its toast. One forwarded signal in place of three.
    QObject::connect(m_animationsPage, &AnimationsPageController::toastRequested, m_appState,
                     &AppState::toastRequested);
    QObject::connect(m_decorationPage, &DecorationPageController::toastRequested, m_appState,
                     &AppState::toastRequested);
    QObject::connect(m_overlaysPage.get(), &OverlaysPageController::toastRequested, m_appState,
                     &AppState::toastRequested);
    // The Rules page. RuleController stages the rules and is the page object,
    // so the catalogs and helpers that the rule editor reads are its parts.
    m_runningWindows = new RunningWindows(
        [this] {
            return m_daemonController.isRunning();
        },
        &m_owner);
    m_runningWindows->subscribeToDaemon(failedSubscriptions);
    m_rulesPage->setParts({{QStringLiteral("catalog"), part(m_catalog)},
                           {QStringLiteral("scope"), part(m_monitorScope)},
                           {QStringLiteral("assignments"), part(m_screenAssignments)},
                           {QStringLiteral("workspaces"), part(m_workspaces)},
                           {QStringLiteral("animationPresets"), part(m_animationPresets.get())},
                           {QStringLiteral("overlayPresets"), part(m_overlayPresets.get())},
                           {QStringLiteral("surfacePresets"), part(m_surfacePresets.get())},
                           {QStringLiteral("animations"), part(m_animationsPage)},
                           {QStringLiteral("overlays"), part(m_overlaysPage.get())},
                           {QStringLiteral("decorations"), part(m_decorationPage)},
                           {QStringLiteral("tuning"), part(m_algorithmTuning.get())},
                           {QStringLiteral("runningWindows"), part(m_runningWindows)}});
    // The three library pages: the layout list, the actions on the stores,
    // the algorithm list and the order of their mode. The stores write at
    // once, so the pages have no settings and are never dirty.
    m_layoutLibrary = new LayoutLibrary(*m_layoutStore, *m_algorithmService, &m_owner);
    QObject::connect(m_session.get(), &SettingsSession::layoutOperationFailed, m_layoutLibrary,
                     &LayoutLibrary::layoutOperationFailed);
    const auto libraryPage = [this, &part](const QString& id, PlacementOrder* order) {
        return new ConfigPage(id, *m_settingsValues, {},
                              {{QStringLiteral("catalog"), part(m_catalog)},
                               {QStringLiteral("library"), part(m_layoutLibrary)},
                               {QStringLiteral("algorithms"), part(m_algorithmCatalog)},
                               {QStringLiteral("order"), part(order)}},
                              &m_owner);
    };
    m_snappingLayoutsPage = libraryPage(QStringLiteral("snapping-layouts"), m_snappingOrder);
    m_tilingLibraryPage = libraryPage(QStringLiteral("tiling-library"), m_tilingOrder);
    m_scrollingTemplatesPage = libraryPage(QStringLiteral("scrolling-templates"), m_scrollingOrder);
    // The Profiles page. Its state is the profile files and the staged active
    // profile, not config: m_profilesPage stages the pointer and is attached
    // to the page at registration. The profile diff names layouts, screens,
    // desktops and shader packs, so the page takes their catalogs.
    m_profilesConfigPage = domainPage(QStringLiteral("profiles"), {},
                                      {{QStringLiteral("profiles"), part(m_profilesPage->bridge())},
                                       {QStringLiteral("catalog"), part(m_catalog)},
                                       {QStringLiteral("scope"), part(m_monitorScope)},
                                       {QStringLiteral("animations"), part(m_animationsPage)},
                                       {QStringLiteral("decorations"), part(m_decorationPage)},
                                       {QStringLiteral("overlays"), part(m_overlaysPage.get())},
                                       {QStringLiteral("dirty"), part(m_appState->dirty())}});

    // Screen helper signals — wire BEFORE the initial refreshScreens()
    // so a synchronous screensChanged emit from the refresh reaches our
    // forwarders (and the dirty-tracking guard). Previously refreshScreens
    // ran first and any same-tick screensChanged was lost, leaving QML
    // bindings stale until the next external daemon-driven refresh.
    QObject::connect(&m_screenHelper, &ScreenHelper::screensChanged, m_screenAssignments,
                     &ScreenAssignments::scheduleRefresh);
    // The daemon's screenStatesChanged reports each state move. The states
    // are also re-read whenever the window regains focus, which is when the
    // user comes back to look, so a signal missed while the daemon was
    // restarting cannot leave the tiles stale. The refresh skips a daemon
    // that is not running, so focusing the window never starts one.
    QObject::connect(qGuiApp, &QGuiApplication::applicationStateChanged, &m_owner, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) {
            m_screenAssignments->scheduleRefresh();
        }
    });
    m_screenHelper.connectToDaemonSignals();
    // Hot-unplug: if the monitor the per-monitor groups are scoped to goes
    // away, the scope falls back to "All Monitors" (MonitorScope). Lives here
    // (not in the transient DisplayMap popover) so the scope is pruned even
    // when no scope UI is open. Connected BEFORE the QML-facing screensChanged
    // forward below so a QML onScreensChanged handler observes the
    // already-pruned scope.
    QObject::connect(&m_screenHelper, &ScreenHelper::screensChanged, m_monitorScope, &MonitorScope::refreshScreens);
    QObject::connect(&m_screenHelper, &ScreenHelper::needsSave, &m_owner, [this]() {
        // A daemon-driven screen refresh that fires while load()/save() is
        // batching its own state-transitions must not flip the page dirty
        // — the same guard every other dirty-tracking path uses.
        if (m_session->loading() || m_session->saving())
            return;
        m_session->setNeedsSave(true);
    });
    m_screenHelper.refreshScreens();
    // Seed the states with one blocking call, as the screen list above was,
    // so the Rules page's first tiles already evaluate against them rather
    // than drawing a stateless pass and redrawing when an asynchronous reply
    // lands. The refresh above may also have scheduled an asynchronous
    // re-read, whose reply republishes only on a difference.
    m_screenAssignments->seed();

    // (The Editor page reads its values through its ConfigPage, so no
    // plumbing is needed here.)

    // PhosphorControl integration — must run AFTER every page controller
    // has been constructed (the registry holds stable pointers to them).
    buildApplicationController();

    // Summary if any D-Bus subscription dropped during ctor. Surfaces a
    // single boot-time line listing every unwired route so the operator
    // can quickly see "daemon was not up at settings-app start, these
    // signals are silently dead" — far easier to diagnose than scattered
    // per-call warnings throughout the log.
    if (!failedSubscriptions.isEmpty()) {
        qCWarning(PlasmaZones::lcCore)
            << "CompositionRoot: " << failedSubscriptions.size()
            << " D-Bus signal subscription(s) failed at construction — affected routes:"
            << failedSubscriptions.join(QStringLiteral(", "))
            << "— corresponding live-update features will be inert until the next settings-app launch.";
    }

    // Initial loads
    m_layoutStore->scheduleLoad();
    m_catalog->refreshDesktops();
    m_catalog->refreshActivities();
}

} // namespace PlasmaZones
