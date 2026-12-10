// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The composition root of the standalone settings application. It builds and
// owns the shared Settings instance, the services, the page controllers and
// the ConfigPages with the parts that each page reads, and AppState, the
// app-wide slices that main.cpp gives the shell. SettingsSession
// (services/settingssession.h) owns the load, the save and the dirty
// tracking. Page registration is app/compositionroot_pages.cpp.

#pragma once

#include "common/engineruntimenamespace.h"

#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include "phosphor_i18n.h"
#include <PhosphorEngineRuntime/Settings.h>
#include "daemoncontroller.h"
#include "common/hostsettings.h"
#include "utils/screenhelper.h"
#include <PhosphorEngineRuntime/Constants.h>
#include <PhosphorEngineRuntime/Enums.h>
#include <PhosphorZones/LayoutRegistry.h>
#include <PhosphorLayoutApi/LayoutSourceBundle.h>

namespace PhosphorTiles {
class AlgorithmRegistry;
class ScriptedAlgorithmLoader;
}

namespace PhosphorAnimationShaders {
class AnimationShaderRegistry;
}

namespace PhosphorSurfaceShaders {
class SurfaceShaderRegistry;
}

namespace PhosphorPointerShaders {
class PointerShaderRegistry;
}

namespace PhosphorShaders {
class ShaderPresetStore;
}

namespace PhosphorRules {
// Forward-declared for the `std::unique_ptr<RuleStore>` member
// below. The complete type is needed only in compositionroot.cpp
// (where m_localRuleStore is constructed); pulling
// <PhosphorRules/RuleStore.h> into the header would force
// every consumer of this header to re-parse the RuleStore
// dependency graph.
class RuleStore;
class RuleStoreWatcher;
}

namespace PhosphorEngineRuntime {
class ShaderRegistry;
} // namespace PhosphorEngineRuntime

namespace PlasmaZones {
class ShaderPreviewController;
class RegistryShaderPreviewBackend;
class NamedWorkspaces;
}

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStack>
#include <QString>
#include <QDBusConnection>
#include <QUrl>
#include <QVariantList>
#include <QTimer>
#include <memory>

#include <PhosphorControl/ApplicationController.h>

#include "app/modulelabels.h"

#include "services/algorithmservice.h"
#include "services/layoutstore.h"
#include "pages/animationspagecontroller.h"
#include "stores/shaderpresetbridge.h"
#include "pages/configpage.h"
#include "pages/fontstyles.h"
#include "pages/monitorscope.h"
#include "pages/perscreenoverrides.h"
#include "pages/placementorder.h"
#include "pages/quicklayoutslots.h"
#include "pages/algorithmcatalog.h"
#include "pages/layoutlibrary.h"
#include "pages/runningwindows.h"
#include "pages/shortcutrecorder.h"
#include "pages/screenassignments.h"
#include "appstate/appstate.h"
#include "pages/settingscatalog.h"
#include "pages/settingsvaluesource.h"
#include "pages/virtualscreenstaging.h"
#include "services/externaleditscope.h"
#include "services/pageregistry.h"
#include "services/settingssession.h"
#include "pages/pagetopology.h"
#include "pages/generalpagecontroller.h"
#include "pages/hostrendering.h"
#include "pages/profilepagecontroller.h"
#include "pages/snappingtriggers.h"
#include "pages/overlayspagecontroller.h"
#include "pages/decorationpagecontroller.h"
#include "services/stagingservice.h"
#include "pages/algorithmtuning.h"
#include "pages/scrollingtriggers.h"
#include "pages/tilingtriggers.h"
#include "rules/rulecontroller.h"

namespace PlasmaZones {

/// The composition root of the settings app. It builds the services, the
/// ConfigPages with their parts, AppState and the ApplicationController, and
/// connects them. It owns them for the life of the app. It is not a QObject:
/// it has no signal, no slot and no data of its own. QML does not see it.
class CompositionRoot
{
public:
    CompositionRoot();
    ~CompositionRoot();

    CompositionRoot(const CompositionRoot&) = delete;
    CompositionRoot& operator=(const CompositionRoot&) = delete;

    /// Which page is shown and which pages are dirty.
    PageRegistry* pageRegistry() const
    {
        return m_pages.get();
    }
    /// The session: load, save, defaults, the value truth of each page, and
    /// Reset and Discard.
    SettingsSession* session() const
    {
        return m_session.get();
    }

    Settings* settings()
    {
        return &m_settings;
    }
    /// PlasmaZones' own settings, stored through settings().
    HostSettings* hostSettings()
    {
        return &m_hostSettings;
    }
    /// The layouts of this app and the actions on them.
    LayoutStore* layoutStore() const
    {
        return m_layoutStore.get();
    }

    /// The Rules page controller, for the search catalog in main.cpp.
    RuleController* rulesPage() const
    {
        return m_rulesPage;
    }
    /// The profile staging, which main.cpp gives the shell.
    ProfilePageController* profilesPage() const
    {
        return m_profilesPage.get();
    }

    /// The ApplicationController that hosts the PageRegistry. main.cpp gives
    /// it to the shell as `controller` for the sidebar, the breadcrumbs and
    /// the footer.
    PhosphorControl::ApplicationController* app() const
    {
        return m_app.get();
    }

    /// The app-wide state as slices (appstate/appstate.h). main.cpp gives it
    /// to the shell, and each page gets the slices it reads as parts.
    AppState* appState() const
    {
        return m_appState;
    }
    NamedWorkspaces* namedWorkspaces() const
    {
        return m_workspaces;
    }
    /// The actions on the layout stores. main.cpp gives it to the shell for
    /// the layout context menu.
    LayoutLibrary* layoutLibrary() const
    {
        return m_layoutLibrary;
    }
    /// The per-monitor scope. main.cpp gives it to the shell for the screen
    /// list of the layout context menu.
    MonitorScope* monitorScope() const
    {
        return m_monitorScope;
    }
    /// The page names and search labels of the modules. main.cpp seeds the
    /// search with them.
    const ModuleLabels& labels() const
    {
        return m_labels;
    }

private:
    /// The parent of the pages and parts that the root builds, and the
    /// context of the connections that it makes. Declared FIRST, so it is
    /// destroyed LAST: its children go after every member below, in the order
    /// they were built, and its connections are cut before them.
    QObject m_owner;
    /// The labels of the modules, read once for the locale of the app. The
    /// page registration reads the page titles from it.
    ModuleLabels m_labels;
    /// The active page, the mode and the dirty marks. Declared FIRST so it
    /// outlives every member whose teardown can still mark a page.
    std::unique_ptr<PageRegistry> m_pages = std::make_unique<PageRegistry>();
    /// The services that the session reads, filled as each one is built.
    SettingsSession::Services m_sessionServices;
    /// The load, the save and the dirty tracking. Declared right after the
    /// registry, so that like the registry it outlives every member whose
    /// teardown can still announce an edit.
    std::unique_ptr<SettingsSession> m_session;

    /// Single Rule store shared by m_settings (disable lists) and the
    /// LayoutRegistry. Declared before the rest so it outlives all borrowers.
    std::unique_ptr<PhosphorRules::RuleStore> m_localRuleStore;
    /// Opt-in cross-process auto-reload of m_localRuleStore on external writes
    /// (mainly the no-daemon case). Declared after the store; tears down first.
    std::unique_ptr<PhosphorRules::RuleStoreWatcher> m_localRuleStoreWatcher;
    /// Installs the process-global screen-id resolver before `m_settings`, whose
    /// constructor load()s and canonicalizes per-screen override keys via
    /// `idForName`. Declared (and initialized) immediately before `m_settings`
    /// so member-init order guarantees the resolver is ready for that first
    /// migration on EVERY construction path. The stored value is unused.
    [[maybe_unused]] const bool m_screenIdResolverReady;
    Settings m_settings;
    HostSettings m_hostSettings;
    /// The values that every ConfigPage binds to. Declared after m_settings,
    /// so it goes before it.
    std::unique_ptr<SettingsValueSource> m_settingsValues;
    /// The per-monitor scope, the `scope` part of every per-monitor page.
    MonitorScope* m_monitorScope = nullptr;
    /// The Virtual Screens page: a ConfigPage with no settings and the parts
    /// `scope` (m_monitorScope) and `virtualScreens` (m_virtualScreenStaging,
    /// which owns the staged splits).
    VirtualScreenStaging* m_virtualScreenStaging = nullptr;
    ConfigPage* m_virtualScreensPage = nullptr;
    /// The layouts, virtual desktops and activities, the `catalog` part of
    /// each page that shows names from them.
    SettingsCatalog* m_catalog = nullptr;
    /// The app-wide state (dirty pages, edit actions, view mode, daemon,
    /// settings transfer, config file health, release history), as slices.
    AppState* m_appState = nullptr;
    /// The whole-config export and import: the `transfer` slice of
    /// m_appState (a QObject child).
    SettingsTransfer* m_settingsTransfer = nullptr;
    /// The Overview page (MonitorStatePage): a ConfigPage with no settings and
    /// the parts `scope`, `catalog` and `assignments` (m_screenAssignments:
    /// the state of each screen and the staged assignments).
    ScreenAssignments* m_screenAssignments = nullptr;
    /// The chord recorders' canonical spelling, conflict check and global
    /// shortcut block: the `shortcuts` part.
    ShortcutRecorder* m_shortcutRecorder = nullptr;
    /// The window picker of the rule editor: a part of the Rules page.
    RunningWindows* m_runningWindows = nullptr;
    ConfigPage* m_overviewPage = nullptr;
    /// The Profiles page: a ConfigPage with no settings and the parts
    /// `profiles` (the ProfileStore of m_profilesPage), `catalog`, `scope`,
    /// `animations`, `decorations` and `overlays` (the shader catalogs of the
    /// profile diff). m_profilesPage is a headless staging domain attached to
    /// it, so the page stays dirty while a profile activation is staged.
    ConfigPage* m_profilesConfigPage = nullptr;
    /// Per-page sub-controllers: expose the Q_PROPERTY surface for a single
    /// settings page each. Parented to m_owner, so Qt handles cleanup via
    /// ~QObject AFTER the member destructors below have run. Any
    /// sub-controller that borrows a unique_ptr member (e.g., the algorithm
    /// registry for AlgorithmTuning) must instead be declared as
    /// a `std::unique_ptr<>` AFTER the borrowed member — see
    /// m_algorithmTuning below.
    /// The Editor page, a ConfigPage over m_settingsValues and
    /// editorPageEntries().
    ConfigPage* m_editorPage = nullptr;
    /// The font database queries that the pages with a font setting share.
    FontStyles* m_fontStyles = nullptr;
    /// Scrolling > Tabs, a ConfigPage over m_settingsValues and
    /// scrollingTabsPageEntries().
    ConfigPage* m_scrollingTabsPage = nullptr;
    /// Appearance > Overlays > Appearance, a ConfigPage over m_settingsValues
    /// and overlaysAppearancePageEntries(), with the part `fonts`.
    ConfigPage* m_overlaysAppearancePage = nullptr;
    /// Animations > General and the simple Animations page, ConfigPages over
    /// m_settingsValues and animationsGeneralPageEntries(). General has the
    /// parts `animationConstants` and `shaders` (m_animationsPage), and the
    /// simple page the parts of the animation event pages
    /// (m_animationControllerPages).
    ConfigPage* m_animationsGeneralPage = nullptr;
    ConfigPage* m_animationsSimplePage = nullptr;
    /// The Workspaces pages, ConfigPages over their page data, with the parts
    /// `workspaces` (m_workspaces) and, on Named Workspaces, `scope`
    /// (m_monitorScope). Registered only in a build with dynamic workspaces.
    ConfigPage* m_workspacesBehaviorPage = nullptr;
    ConfigPage* m_workspacesNamedPage = nullptr;
    ConfigPage* m_workspacesShortcutsPage = nullptr;
    /// The pages of the shader domains, ConfigPages with their domain
    /// controller (part `shaders` or `overlays`), its set store (part
    /// `sets`) or the presets of the domain (parts `presets` and, for the
    /// decoration pages, `pointerPresets`) as parts. Only
    /// m_overlaysAssignmentsPage has an entry (overlaysAssignmentsPageEntries()).
    ConfigPage* m_animationsSetsPage = nullptr;
    ConfigPage* m_animationsShadersPage = nullptr;
    /// The animation event pages and Animations > Presets, by page id
    /// (animationControllerPageIds()): ConfigPages with the parts `shaders`
    /// (m_animationsPage) and `presets` (m_animationPresets). Only Windows has
    /// settings (animationsWindowsPageEntries()).
    QHash<QString, ConfigPage*> m_animationControllerPages;
    /// The decoration surface pages, by page id (the children of
    /// "decorations-surfaces" in pageGroupChildren()): ConfigPages with no
    /// settings and the parts `shaders` (m_decorationPage), `presets`
    /// (m_surfacePresets) and `pointerPresets` (m_pointerPresets).
    QHash<QString, ConfigPage*> m_decorationSurfacePages;
    ConfigPage* m_decorationSetsPage = nullptr;
    ConfigPage* m_decorationShadersPage = nullptr;
    ConfigPage* m_overlaysSetsPage = nullptr;
    ConfigPage* m_overlaysAssignmentsPage = nullptr;
    ConfigPage* m_overlaysShadersPage = nullptr;
    /// The Quick Shortcuts pages of snapping, tiling and scrolling: each a
    /// ConfigPage with no settings and a QuickLayoutSlots part of its mode.
    ConfigPage* m_snappingShortcutsPage = nullptr;
    ConfigPage* m_tilingShortcutsPage = nullptr;
    ConfigPage* m_scrollingShortcutsPage = nullptr;
    /// The Priority pages of snapping, tiling and scrolling: each a ConfigPage
    /// with no settings and a PlacementOrder part of its mode.
    ConfigPage* m_snappingOrderingPage = nullptr;
    ConfigPage* m_tilingOrderingPage = nullptr;
    ConfigPage* m_scrollingOrderingPage = nullptr;
    /// The order of each mode: the `order` part of its Priority page and of
    /// its library page. Each owns the order staged until Save.
    PlacementOrder* m_snappingOrder = nullptr;
    PlacementOrder* m_tilingOrder = nullptr;
    PlacementOrder* m_scrollingOrder = nullptr;
    /// The library pages of snapping, tiling and scrolling: each a ConfigPage
    /// with no settings and the parts `catalog`, `library`, `algorithms` and
    /// the `order` of its mode.
    ConfigPage* m_snappingLayoutsPage = nullptr;
    ConfigPage* m_tilingLibraryPage = nullptr;
    ConfigPage* m_scrollingTemplatesPage = nullptr;
    /// The actions on the layout stores: the `library` part.
    LayoutLibrary* m_layoutLibrary = nullptr;
    /// The algorithm list and previews: the `algorithms` part.
    AlgorithmCatalog* m_algorithmCatalog = nullptr;
    /// The trigger lists of the Snapping pages, their `triggers` part.
    SnappingTriggers* m_snappingTriggers = nullptr;
    /// The simple Snapping page, Snapping > Overlay and Snapping > Window: each
    /// a ConfigPage over m_settingsValues and its page data, with the
    /// m_snappingTriggers part.
    ConfigPage* m_snappingSimplePage = nullptr;
    ConfigPage* m_snappingOverlayBehaviorPage = nullptr;
    ConfigPage* m_snappingWindowBehaviorPage = nullptr;
    /// The trigger list of Tiling > Window, its `triggers` part.
    TilingTriggers* m_tilingTriggers = nullptr;
    /// Tiling > Window, a ConfigPage over m_settingsValues and its page data,
    /// with the m_tilingTriggers part, and the simple Tiling page, a
    /// ConfigPage for the two cards that it shares with Tiling > Window, with
    /// the parts `scope` and `overrides` (m_autotileOverrides).
    ConfigPage* m_tilingBehaviorPage = nullptr;
    ConfigPage* m_tilingSimplePage = nullptr;
    /// Tiling > Algorithm, a ConfigPage over m_settingsValues and its page
    /// data. It and the simple Tiling page have the parts `scope`
    /// (m_monitorScope), `overrides` (m_autotileOverrides) and `tuning`
    /// (m_algorithmTuning).
    ConfigPage* m_tilingAlgorithmPage = nullptr;
    /// The trigger lists of the Scrolling pages, their `triggers` part.
    ScrollingTriggers* m_scrollingTriggers = nullptr;
    /// Scrolling > Window and the simple Scrolling page: each a ConfigPage
    /// over m_settingsValues and its page data, with the m_scrollingTriggers
    /// part and the parts `scope` and `overrides` (m_scrollingOverrides). The
    /// simple page also has the part `scrollingConstants`.
    ConfigPage* m_scrollingWindowPage = nullptr;
    ConfigPage* m_scrollingSimplePage = nullptr;
    /// Snapping > Zone Selector and Scrolling > Strip Selector: each a
    /// ConfigPage over m_settingsValues and its page data, with the parts
    /// `scope` (m_monitorScope), `overrides` (the PerScreenOverrides of its
    /// selector) and `previewSizes`.
    ConfigPage* m_snappingZoneSelectorPage = nullptr;
    ConfigPage* m_scrollingZoneSelectorPage = nullptr;
    /// The per-screen autotile and scrolling overrides, the `overrides` part
    /// of the per-monitor pages of their mode.
    PerScreenOverrides* m_autotileOverrides = nullptr;
    PerScreenOverrides* m_scrollingOverrides = nullptr;
    /// Scrolling > Columns, a ConfigPage over m_settingsValues and its page
    /// data, with the parts `scope` (m_monitorScope), `overrides`
    /// (m_scrollingOverrides) and `scrollingConstants`.
    ConfigPage* m_scrollingColumnsPage = nullptr;
    /// Appearance > Decorations > General, a ConfigPage over m_settingsValues
    /// and its page data, with the parts `scope` (m_monitorScope) and
    /// `overrides` (m_autotileOverrides).
    ConfigPage* m_windowAppearancePage = nullptr;
    /// General: a ConfigPage over m_settingsValues and its page data
    /// (generalPageEntries()), with the part `general` (m_generalController:
    /// the startup snapshots, the GPU list, the slider bounds and the cava
    /// probe).
    GeneralPageController* m_generalController = nullptr;
    /// The Rendering section of the General page, the `rendering` part.
    HostRendering* m_hostRendering = nullptr;
    ConfigPage* m_generalPage = nullptr;
    /// Parented to m_owner so Qt manages lifetime. Every consumer is also a child
    /// of m_owner, and `~QObject` deletes children in INSERTION order
    /// (QObjectPrivate::deleteChildren walks the child list front to back — it
    /// is not a reverse walk). This registry is constructed before
    /// m_animationsPage, so it is destroyed BEFORE the page, and the page's
    /// non-owned pointer to it dangles for the remainder of the teardown. That
    /// is safe only because ~AnimationsPageController is `= default` and touches
    /// nothing through the pointer. Anything added to that dtor which reaches
    /// this registry is a use-after-free — construct the registry AFTER the page
    /// (or reparent it) before writing such a dtor.
    PhosphorAnimationShaders::AnimationShaderRegistry* m_animationShaderRegistry = nullptr;
    AnimationsPageController* m_animationsPage = nullptr;
    /// Settings-side mirror of the daemon's/compositor's surface-shader
    /// registry — drives the Decoration page's per-surface pack chains. Same
    /// parent / construction-order situation as `m_animationShaderRegistry`
    /// above: a QObject child of m_owner constructed before `m_decorationPage`,
    /// so insertion-order child deletion tears the registry down FIRST and the
    /// page's non-owned registry pointer dangles through its own destruction.
    /// Safe only while `~DecorationPageController` stays `= default`.
    PhosphorSurfaceShaders::SurfaceShaderRegistry* m_surfaceShaderRegistry = nullptr;
    DecorationPageController* m_decorationPage = nullptr;
    /// Settings-side mirror of the daemon's / compositor's pointer-pack
    /// registry — the pack family the `pointer` decoration surface draws from.
    /// Same parent / construction-order situation as the two registries above:
    /// a QObject child of m_owner constructed before the page controller that
    /// borrows it, so insertion-order child deletion tears the registry down
    /// FIRST and the page's non-owned registry pointer dangles through its own
    /// destruction. Safe only while that page's destructor stays `= default`.
    PhosphorPointerShaders::PointerShaderRegistry* m_pointerShaderRegistry = nullptr;
    /// Rules page sub-controller. Parented to m_owner; owns its
    /// RuleModel internally. Constructed after m_animationsPage so its
    /// dirty-tracking connection is wired in the same ctor block.
    RuleController* m_rulesPage = nullptr;
    /// Settings-side mirror of the daemon's overlay-shader registry — drives
    /// the Appearance → Overlays pages, both the read-only Library browser and
    /// the Layouts assignment page that writes the tree. Same parent /
    /// construction-order situation as `m_animationShaderRegistry` above.
    /// The companion `m_overlaysPage` is declared further down as
    /// a `std::unique_ptr<>` (after `m_localLayoutManager`) because that
    /// page borrows the layout registry — see the declaration-order
    /// invariant block below.
    PlasmaZones::ShaderRegistry* m_overlayShaderRegistry = nullptr;

    /// Preset store plus one QML-facing bridge per family, after the pack registries
    /// that seed it and before the pages that hand a bridge to QML. Each bridge
    /// BORROWS the store, hence unique_ptr: a raw child's ~QObject runs after reset.
    std::unique_ptr<PhosphorShaders::ShaderPresetStore> m_presetStore;
    std::unique_ptr<ShaderPresetBridge> m_animationPresets;
    std::unique_ptr<ShaderPresetBridge> m_surfacePresets;
    std::unique_ptr<ShaderPresetBridge> m_pointerPresets;
    std::unique_ptr<ShaderPresetBridge> m_overlayPresets;

    // Shared zone-shader live-preview feed for the overlay-shader browser
    // (T3.1). The backend borrows m_overlayShaderRegistry + m_settings; the
    // controller borrows the backend. Declared backend-before-controller so
    // reverse member destruction tears the controller down first;
    // m_overlaysPage (declared later) borrows the controller and is
    // destroyed before it.
    std::unique_ptr<RegistryShaderPreviewBackend> m_shaderPreviewBackend;
    std::unique_ptr<ShaderPreviewController> m_shaderPreviewController;

    DaemonController m_daemonController;
    ScreenHelper m_screenHelper;
    // Daemon-independent layout source, which LayoutStore reads.
    // PhosphorZones::LayoutRegistry opens its own assignments backend + scans the standard
    // layouts directory; the bundle's composite aggregates manual + autotile
    // entries so consumers query a single ILayoutSource and never branch on
    // id-prefix.
    //
    // ─── DECLARATION ORDER INVARIANT ─────────────────────────────────
    // m_localAlgorithmRegistry + m_localLayoutManager are borrowed by the
    // bundle's sources and by m_scriptLoader. Reverse-order member destruction
    // runs, in order: the borrowers declared after them (~m_overlaysPage,
    // ~m_algorithmTuning, ~m_layoutStore, ~m_algorithmService, which disconnects its
    // registry watchers); ~m_scriptLoader, which unregisters scripted algorithms
    // while the registry is still alive (a UAF the QObject-child pattern had,
    // where ~QObject ran after the unique_ptr reset); ~m_localSources, dropping
    // borrowed source pointers; then the three owners below.
    // Do not reorder without revisiting every borrower's destructor.
    std::unique_ptr<PhosphorTiles::AlgorithmRegistry> m_localAlgorithmRegistry;
    /// Local read view of the scrolling-template store (same files the
    /// daemon's authoritative store reads); borrowed by the bundle's template
    /// source AND by m_localLayoutManager (setScrollingTemplateStore in the
    /// ctor body), so it is declared BEFORE both of them: reverse-order member
    /// destruction has to tear the two borrowers down while the store they
    /// point at is still alive. Refreshed on the daemon's
    /// scrollingTemplatesChanged D-Bus signal.
    std::unique_ptr<PhosphorZones::ScrollingTemplateStore> m_localTemplateStore;
    std::unique_ptr<PhosphorZones::LayoutRegistry> m_localLayoutManager;
    PhosphorLayout::LayoutSourceBundle m_localSources;
    /// Owned here (not parented to m_owner) so destruction runs via the
    /// unique_ptr reset in reverse declaration order — BEFORE the
    /// m_localAlgorithmRegistry it borrows. A QObject-child parent would
    /// destroy the loader in ~QObject, which runs AFTER the registry
    /// unique_ptr, leaving the loader's destructor to call
    /// unregisterAlgorithm on a freed registry.
    std::unique_ptr<PhosphorTiles::ScriptedAlgorithmLoader> m_scriptLoader;

    /// Algorithm registry / loader surface — owns the scripted-algorithm
    /// lifecycle helpers (availableAlgorithms, import/export/duplicate/
    /// delete, createNewAlgorithm, etc.). Borrows the registry + loader
    /// above via raw pointers, so this unique_ptr MUST be declared AFTER
    /// them; reverse-order destruction tears the service down (which
    /// disconnects its watchers on the registry) BEFORE m_scriptLoader
    /// and m_localAlgorithmRegistry reset.
    std::unique_ptr<AlgorithmService> m_algorithmService;
    /// The layout list and the actions on the layout and template stores.
    /// Borrows m_localLayoutManager, m_localSources and m_localTemplateStore,
    /// so it is declared after them and destroyed first.
    std::unique_ptr<LayoutStore> m_layoutStore;

    /// The `tuning` part of the Tiling pages. Held by unique_ptr and placed
    /// AFTER m_localAlgorithmRegistry so reverse-order member destruction runs
    /// ~AlgorithmTuning (which holds a raw pointer to the registry) BEFORE the
    /// registry unique_ptr resets. The unique_ptr, NOT ~QObject, destroys it,
    /// so that ordering holds regardless of parent.
    std::unique_ptr<AlgorithmTuning> m_algorithmTuning;

    /// Appearance→Overlays page sub-controller. Same rationale as
    /// `m_algorithmTuning`: borrows `m_localLayoutManager` (the registry
    /// walked by `shaderEffectUsages` for the "Used in:" reverse-lookup), so it
    /// MUST be a `unique_ptr<>` declared AFTER that registry — the unique_ptr
    /// reset (member order), not ~QObject, drives its destruction before the
    /// borrowed registry resets. Constructed with parent m_owner so registerPage
    /// does not adopt it to the first-destroyed m_app (double-free on close).
    /// Borrows `m_overlayShaderRegistry` too, but that registry is a QObject
    /// child of m_owner and survives until ~QObject — fine.
    std::unique_ptr<OverlaysPageController> m_overlaysPage;

    /// The dynamic workspaces state, the `workspaces` part of the Workspaces
    /// pages (a QObject child). It owns whether the feature runs.
    NamedWorkspaces* m_workspaces = nullptr;
    // The staged (not-yet-saved) assignments and quick layout slots, owned
    // by StagingService. Flushed by save() in a specific order (persistence →
    // Settings::save → D-Bus). The staged orders are owned by the three
    // PlacementOrder parts, and the staged virtual screen splits by
    // VirtualScreenStaging.
    StagingService m_staging;

    // PhosphorControl integration — owns the PageRegistry the framework's
    // SettingsAppWindow chrome consumes. Constructed in buildApplicationController()
    // after every page controller exists (so adapter registrations carry stable
    // pointers).
    //
    // Declared as a unique_ptr (rather than QObject child of m_owner) AFTER the
    // page sub-controllers above so reverse-order member destruction tears down
    // m_app FIRST, while every page it tracks is still alive. Nothing here
    // dangles either way — the PageRegistry holds QPointer<PageController> and
    // ApplicationController null-compacts its domain list, and ~CompositionRoot
    // already destroys m_profilesPage with m_app up. The ordering is for
    // determinism: m_app unregisters its tracked domains against live objects
    // instead of leaving the teardown order to self-nulling handles.
    std::unique_ptr<PhosphorControl::ApplicationController> m_app;

    /// Profiles staging controller. Owns its ProfileStore internally, and
    /// that store holds closures over `m_rulesPage` (a RuleController&).
    ///
    /// Hence the `unique_ptr`, following the `m_overlaysPage` idiom: a
    /// member unique_ptr resets BEFORE ~QObject reaches the raw children, so
    /// this is destroyed while the RuleController it borrows is still alive.
    /// As a plain child it would have gone the other way — ~QObject deletes
    /// children in construction order, m_rulesPage first, leaving the store
    /// holding a dangling reference for the rest of teardown. Still
    /// constructed with parent m_owner, because registerDomain adopts a
    /// parentless domain to m_app, which is destroyed first and would
    /// double-free it.
    /// Registered via registerDomain so its active-pointer staging
    /// participates in the framework's Save/Discard, and attached to the
    /// "profiles" page (m_profilesConfigPage), which is why it is declared
    /// AFTER m_app: reverse member order then destroys this staging controller
    /// first, with m_app still up to unregister it.
    std::unique_ptr<ProfilePageController> m_profilesPage;

    void buildApplicationController();
};

} // namespace PlasmaZones
