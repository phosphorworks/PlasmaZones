# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# plasmazones_core: the code that more than one PlasmaZones program links (the
# daemon, the editor, the settings app, the tools and the tests). Its headers
# are included from src/ as "core/...", "common/..." and "config/...".

include(GenerateExportHeader)

# Core library sources
set(plasmazones_core_SRCS
    src/phosphor_qml_i18n.h
    src/phosphor_qml_i18n.cpp
    # wallpaperprovider moved to PhosphorShaders
    # ilayoutmanager / izonedetector shims removed. Consumers include
    # <PhosphorZones/IZoneLayoutRegistry.h> and
    # <PhosphorZones/IZoneDetector.h> directly. (There is no
    # PhosphorZones/ILayoutManager.h; that name survives only in prose.)
    # virtualscreenswapper.{h,cpp} lifted to phosphor-libs/libs/phosphor-screens/Swapper.h -
    # callers include <PhosphorScreens/Swapper.h> directly.
    # zone, layout, layoututils, zonedetector, zonehighlighter, LayoutRegistry,
    # AssignmentEntry, LayoutAssignmentKey live in phosphor-engine-libs/libs/phosphor-zones/ -
    # consumers include <PhosphorZones/...> directly and construct the registry
    # with a borrowed PhosphorRules::RuleStore* + the
    # ConfigKeys::layoutsSubdir() subdir.
    src/common/engineruntimenamespace.h
    src/common/translationcatalogs.h
    src/common/hostsettings.cpp
    src/common/plasmazoneslogging.cpp
    src/common/plasmazoneslogging.h
    src/common/hostsettings.h
    src/common/interfacefont.cpp
    src/common/interfacefont.h
    src/common/interfacefontsources.h
    src/common/interfacefontwidgets.h
    src/common/kwinperoutputdesktops.cpp
    src/common/kwinperoutputdesktops.h
    src/common/workspacesprerequisite.cpp
    src/common/watchpath.cpp
    src/common/workspacesprerequisite.h
    src/common/watchpath.h
    src/core/platform/supportreport.cpp
    src/core/platform/supportreport.h
    # layersurface moved to PhosphorWayland; shaderregistry/params moved to PhosphorShaders
    # Header-only: the environment the daemon's spawn sites hand the editor and
    # the settings app.
    # screen_resolver.{h,cpp} and screenmanager.{h,cpp} + screenmanager/
    # lifted to phosphor-libs/libs/phosphor-screens. Daemon consumers take
    # PhosphorScreens::ScreenManager* via constructor injection -
    # no service-locator intermediary.
    # shaderregistry.cpp + shaderincluderesolver moved to PhosphorShaders
    src/core/utils/modifierutils.cpp
    src/core/utils/modifierutils.h
    src/config/configmigration.cpp
    src/config/configmigration_imports.cpp
    src/config/configmigration.h
    src/config/configmigration_v2.cpp
    src/config/configmigration_v3.cpp
    src/config/configmigration_v4.cpp
    src/config/configmigration_v4detail.h
    src/config/configmigration_v4finalize.cpp
    src/config/configmigration_v4rules.cpp
    src/config/configmigration_v5.cpp
    src/config/configmigration_v6.cpp
    src/config/configmigration_v7.cpp
    src/config/configmigration_v8.cpp
    src/config/configmigration_v8overlay.cpp
    src/config/configmigration_v9.cpp
    src/config/configmigration_v10.cpp
    src/config/configmigration_v11.cpp
    src/config/configmigration_v12.cpp
    src/config/configmigrationutil.h
    src/config/legacyconfigkeys.h
    src/config/settingsvaluelabels.cpp
    src/config/settingsvaluelabels.h
    # snapnavigationtargets moved to phosphor-engine-libs/libs/phosphor-snap-engine/
    # TilingAlgorithm, TilingState, SplitTree, AlgorithmRegistry, scripted-algo
    # machinery live in phosphor-engine-libs/libs/phosphor-tiles/. Consumers include canonical
    # <PhosphorTiles/...> headers directly; no forwarding shims remain.
    # AutotileEngine + supporting files moved to phosphor-engine-libs/libs/phosphor-tile-engine/.
    # SnapEngine + SnapState + supporting files moved to phosphor-engine-libs/libs/phosphor-snap-engine/.
)

# Create core library
add_library(plasmazones_core SHARED ${plasmazones_core_SRCS})

# Generate export header
generate_export_header(plasmazones_core
    EXPORT_FILE_NAME plasmazones_export.h
    EXPORT_MACRO_NAME PLASMAZONES_EXPORT
)

# Layer-shell: implementation moved to PhosphorWayland library.
# The compatibility wrappers were removed with the move; nothing remains here.
# PhosphorWayland provides the QPA plugin, protocol code, and LayerSurface implementation.

# PhosphorShaders + PhosphorWayland headers are available via PUBLIC link dependencies

target_link_libraries(plasmazones_core
    PUBLIC
        # PlasmaZones' folder of the suite (initPlasmaZonesHost()) and the
        # translation loader that common/translationcatalogs.h calls. The
        # tests and executables name paths through it.
        PhosphorPaths::PhosphorPaths
        Qt6::Core
        Qt6::Quick
        Qt6::Gui
        Qt6::DBus
        # PhosphorAnimation PUBLIC because Settings::animationProfile()
        # exposes PhosphorAnimation::Profile in the header - consumers
        # that #include <settings.h> need the core library for the
        # return type (Phase 4 sub-commit 6).
        PhosphorAnimation::PhosphorAnimation
        PhosphorConfig::PhosphorConfig
        PhosphorEngine::PhosphorEngine
        PhosphorGeometry::PhosphorGeometry
        PhosphorWorkspaces::PhosphorWorkspaces
        PhosphorPlacement::PhosphorPlacement
        PhosphorTileEngine::PhosphorTileEngine
        PhosphorSnapEngine::PhosphorSnapEngine
        PhosphorScrollEngine::PhosphorScrollEngine
        PhosphorIdentity::PhosphorIdentity
        PhosphorLayoutApi::PhosphorLayoutApi
        PhosphorProtocol::PhosphorProtocol
        PhosphorScreens::PhosphorScreens
        PhosphorShaders::PhosphorShaders
        # The engine runtime's settings model (Settings, ISettings, ConfigDefaults,
        # the schema and the migration host), from phosphor-engine-libs. PUBLIC: every consumer of
        # plasmazones_core reads settings through it.
        PhosphorEngineRuntime::PhosphorEngineRuntime
        PhosphorWayland::PhosphorWayland
        PhosphorTiles::PhosphorTiles
        PhosphorZones::PhosphorZones
        # PhosphorCompositor: DecorationDefaults — the shared window-decoration
        # default constants ConfigDefaults delegates to (PUBLIC because
        # configdefaults.h includes the header).
        PhosphorCompositor::PhosphorCompositor
        # PhosphorSurface: DecorationProfileTree / DecorationProfile — the
        # per-surface decoration tree type. PUBLIC because the engine runtime's
        # ConfigDefaults.h, Settings.h and ISettings.h expose the type by value in
        # their public API (the decorationProfileTree accessors + the
        # ConfigDefaults baseline), so consumers linking plasmazones_core need
        # the include path + link edge.
        PhosphorSurface::PhosphorSurface
        # PhosphorRegistry: PathKeyedOverrides — the shared baseline + keyed
        # overrides container. PUBLIC because PhosphorEngineRuntime/OverlayShaderTree.h
        # includes the header and holds one BY VALUE as a member, so anything that
        # #includes that header needs the include path and the link edge.
        PhosphorRegistry::PhosphorRegistry
        # PhosphorRules: the unified LGPL rule engine. PUBLIC since
        # Phase 3 — the engine runtime's Settings owns a RuleStore for the
        # per-mode disable lists, the RuleService serves the store, and its
        # migrations build rules during the v3→v4 conversion,
        # so consumers of plasmazones_core need the include path + link edge.
        PhosphorRules::PhosphorRules
        # The rule action vocabulary of the engines and the compositor, which
        # every process registers at its composition root
        # (registerRuleVocabulary in core/rulevocabulary.h).
        PhosphorEngineRules::PhosphorEngineRules
        # Frozen-snapshot per-screen mode + disable/lock resolver. PUBLIC
        # because runtime classes compiled into plasmazones_core
        # (DragResolver, WindowTracker, SnapService) hold
        # `PhosphorContext::IContextResolver*` members; consumers linking
        # plasmazones_core need the include path + link edge to read those.
        PhosphorContextResolver::PhosphorContextResolver
    PRIVATE
        # PhosphorFsLoader: the messages about faulty settings files, which
        # the migration makes for the files that it moves away.
        PhosphorFsLoader::PhosphorFsLoader
        # PhosphorZoneRendering: setOverlayPackDataSubdir, which
        # initPlasmaZonesHost() (common/hostsettings.cpp) calls for every
        # PlasmaZones process.
        PhosphorZoneRendering::PhosphorZoneRendering
        Wayland::Client
        Qt6::Concurrent
        Qt6::WaylandClientPrivate
)

# Activities are not linked here: Plasma's activity backend lives in
# PhosphorWorkspaces::Plasma, which finds PlasmaActivities itself and keeps the
# link PRIVATE, and nothing in this target includes an activities header.

# kwinrc read and the consented write of PerOutputVirtualDesktops
# (common/kwinperoutputdesktops.cpp), the only KConfig user under plasmazones/:
# the daemon and the settings app reach it through this library and need no
# link of their own. Dynamic workspaces compile out of the
# PLASMAZONES_USE_KDE_FRAMEWORKS=OFF build, so the link exists only where the feature
# does. PRIVATE: no plasmazones_core header exposes a KConfig type.
if(PLASMAZONES_USE_KDE_FRAMEWORKS)
    target_link_libraries(plasmazones_core PRIVATE KF6::ConfigCore)
endif()

target_include_directories(plasmazones_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
        $<INSTALL_INTERFACE:include/plasmazones>
)

set_target_properties(plasmazones_core PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION 1
    EXPORT_NAME Core
)

# Precompiled headers for core library - dramatically reduces compile time
if(ENABLE_PCH)
    target_precompile_headers(plasmazones_core
        PRIVATE
            <QObject>
            <QString>
            <QList>
            <QVariant>
            <QRect>
            <QPoint>
            <QSize>
            <QDebug>
            <QJsonObject>
            <QJsonArray>
            <memory>
            <vector>
            <functional>
    )
endif()

# Beside the embedded Phosphor libraries it links, which it finds in its own
# directory.
set_target_properties(plasmazones_core PROPERTIES INSTALL_RPATH "$ORIGIN")
install(TARGETS plasmazones_core LIBRARY DESTINATION ${PLASMAZONES_PRIVATE_LIBDIR} NAMELINK_SKIP)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
