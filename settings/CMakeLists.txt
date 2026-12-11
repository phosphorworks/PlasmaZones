# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# plasmazones-settings, the settings app: src/ (with the plasmazones_shaderpreview
# library in src/shaderpreview/), its QML module in qml/, and its desktop entry
# and AppStream metadata in data/. Kirigami, no KDE System Settings dependency.
# Everything the program needs is in this folder, apart from plasmazones_core
# and plasmazones_mesh_sim in libs/ and the What's New data of plasmazones/data/.

find_package(KF6Kirigami REQUIRED)

# Suppress -Wmissing-include-dirs for Qt-managed AUTOMOC scratch dirs.
# KDECompilerSettings enables the warning globally, and qt_add_qml_module
# adds `<target>_autogen/include` to each generated sub-target's -I list;
# the no-Q_OBJECT sub-targets (qmltyperegistration, resource init) leave
# that dir empty or — after `--clean-first` — missing, so cc1plus fires
# before AUTOMOC recreates it. DIRECTORY level so every implicitly-named
# sub-target inherits it.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

include(GenerateExportHeader)

# ═══════════════════════════════════════════════════════════════════════════════
# Layer Shell Qt Plugin - now provided by PhosphorWayland library
# ═══════════════════════════════════════════════════════════════════════════════
# The QPA plugin (phosphorwayland-qpa) is built and installed by phosphor-libs/libs/phosphor-wayland/CMakeLists.txt.
# PhosphorWayland::registerLayerShellPlugin() sets
# QT_WAYLAND_SHELL_INTEGRATION=phosphorwayland. There is no PlasmaZones::
# forwarder; callers use the PhosphorWayland symbol directly.

# plasmazones_shaderpreview: shared zone-shader live-preview feed. Used by the
# settings app (which injects its own IShaderPreviewBackend). The daemon does NOT
# link it because it hosts no preview, not to keep dependencies out: every one of
# this target's PUBLIC deps (plasmazones_core, PhosphorZoneRendering,
# PhosphorAudio, Qt6::Gui) already reaches plasmazonesd below, CAVA included,
# since the daemon runs its own CavaSpectrumProvider. The first three are named
# on it directly. Qt6::Gui is not named, and arrives two ways: through Qt6::Quick,
# and one hop from the Qt6::GuiPrivate the daemon links further down.
set(plasmazones_shaderpreview_SRCS
    src/shaderpreview/ishaderpreviewbackend.h
    src/shaderpreview/shaderpreviewcontroller.h
    src/shaderpreview/shaderpreviewcontroller.cpp
)

add_library(plasmazones_shaderpreview SHARED ${plasmazones_shaderpreview_SRCS})

generate_export_header(plasmazones_shaderpreview
    EXPORT_FILE_NAME plasmazones_shaderpreview_export.h
    EXPORT_MACRO_NAME PLASMAZONES_SHADERPREVIEW_EXPORT
)

target_link_libraries(plasmazones_shaderpreview
    PUBLIC
        plasmazones_core  # brings PhosphorShaders + PhosphorZones PUBLIC
        PhosphorZoneRendering::PhosphorZoneRendering  # ZoneLabelTextureBuilder + ZoneShaderItem (phosphor-libs)
        PhosphorAudio::PhosphorAudio  # CAVA spectrum provider
        Qt6::Gui
)

target_include_directories(plasmazones_shaderpreview
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
        $<INSTALL_INTERFACE:include/plasmazones>
)

set_target_properties(plasmazones_shaderpreview PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION 1
)

# Beside the embedded Phosphor libraries it links, which it finds in its own
# directory.
set_target_properties(plasmazones_shaderpreview PROPERTIES INSTALL_RPATH "$ORIGIN")
install(TARGETS plasmazones_shaderpreview LIBRARY DESTINATION ${PLASMAZONES_PRIVATE_LIBDIR} NAMELINK_SKIP)

# The host tier: the window's navigation, the ModuleHost, the deep links, the
# single-instance claim and the translations, behind a firewall that keeps it
# free of the app (host/CMakeLists.txt). The app links it beside its pages.
add_subdirectory(host)

set(plasmazones_settings_SRCS
    src/main.cpp
    src/search/searchcatalog.h
    src/search/searchcatalog.cpp
    src/search/searchproviders.h
    src/search/searchproviders.cpp
    src/utils/registryshaderpreviewbackend.h
    src/app/compositionroot.h
    src/app/compositionroot.cpp
    # Page construction and registration with the ApplicationController.
    src/app/compositionroot_pages.cpp
    src/app/modulelabels.h
    src/app/modulelabels.cpp
    # The page check that the test suite runs (--check-pages).
    src/app/pagecheck.h
    src/app/pagecheck.cpp
    # The session: load, save, defaults, the dirty tracking and the value
    # truth of each page, Reset and Discard of a page, and the prune of
    # removed desktops and activities.
    src/services/settingssession.h
    src/services/settingssession.cpp
    src/services/settingssession_pagestate.cpp
    src/services/settingssession_pagereset.cpp
    # Page-class predicates + shared-domain key lists both halves need (was an
    # anonymous namespace in pagestate; internal linkage cannot span two TUs).
    src/pages/pagekeys.h
    src/pages/pagekeys.cpp
    # The dynamic-workspaces surface: feature gate, cap banner, named list,
    # workspace-name rule and the chord-recorder helpers.
    # The connection of every edit signal of Settings to dirty tracking.
    src/services/settingsedits.h
    src/services/settingsedits.cpp
    # The cached getScreenStates answer and its refresh bookkeeping (coalescing,
    # request numbering, keep-last-on-error), split out so it unit-tests
    # without D-Bus.
    src/pages/screenstatescache.h
    src/pages/screenstatescache.cpp
    # Pure page→root scoping helpers for the animation and decoration domains
    # (root dispatch, prefix match, scoped tree diff), split from pagestate so
    # they unit-test without the whole settings-app object graph.
    src/pages/animationpagescope.h
    src/pages/animationpagescope.cpp
    src/pages/decorationpagescope.h
    src/pages/decorationpagescope.cpp
    # RAII begin/endExternalEdit wrapper.
    src/services/externaleditscope.h
    src/services/externaleditscope.cpp
    # The active page, the mode and the dirty marks, over the static page
    # topology.
    src/services/pageregistry.h
    src/services/pageregistry.cpp
    src/pages/pagetopology.h
    src/pages/pagetopology.cpp
    # Per-page sub-controllers: child QObjects of the composition root,
    # exposing the Q_PROPERTY surface for a single settings page each.
    src/pages/animationspagecontroller.h
    src/pages/animationspagecontroller.cpp
    # Internal header carrying the inline effect/parameter/profile→QVariantMap
    # helpers shared across the five AnimationsPageController TUs. Inline
    # definitions make cross-TU linkage independent of unity-build merging.
    src/pages/animations_controller_detail.h
    # AnimationsPageController shader-leg methods compile into the same
    # target — same class, separate TU, no API change.
    src/pages/animationspagecontroller_shaders.cpp
    # AnimationsPageController override-CRUD methods (userProfilesDir,
    # hasOverride / rawProfile / resolvedProfile / setOverride /
    # clearOverride).
    src/pages/animationspagecontroller_overrides.cpp
    # AnimationsPageController group-write methods — the per-field merge, the
    # per-field clear, the shader-leg group mutators and the divergence measure
    # an event card applies across its whole write-path group.
    src/pages/animationspagecontroller_groupwrites.cpp
    # AnimationsPageController path-discovery helpers, small per-Q_INVOKABLE
    # methods (sectionForPath / eventLabel / parentChain).
    src/pages/animationspagecontroller_paths.cpp
    # Shared validate+copy primitive for installing shader packs.
    # Consumed by AnimationsPageController + OverlaysPageController.
    # Centralizes the symlink-rejection + metadata.json safety checks.
    src/services/shaderpackinstaller.h
    src/services/shaderpackinstaller.cpp
    # Preset library — a sub-service hosted by AnimationsPageController as a
    # child QObject.
    src/stores/animationpresetlibrary.h
    src/stores/animationpresetlibrary.cpp
    # Shared set store (motion, decoration and overlay sets) and the motion-set
    # domain closures that specialize it.
    src/stores/shaderpresetbridge.h
    src/stores/shaderpresetbridge.cpp
    src/stores/shadersetstore.h
    src/stores/shadersetstore.cpp
    src/services/motionsetdomain.h
    src/services/motionsetdomain.cpp
    src/utils/animationfileutils.h
    src/utils/animationfileutils.cpp
    # Settings profiles: persistence/CRUD/inheritance store + its page controller.
    src/stores/profilestore.h
    src/stores/profilestore.cpp
    src/stores/profilestore_diff.cpp
    src/stores/profilestore_revert.cpp
    src/pages/profilepagecontroller.h
    src/pages/profilepagecontroller.cpp
    src/pages/configpage.h
    src/pages/configpage.cpp
    src/pages/pagedata.h
    src/pages/pagedata.cpp
    src/pages/settingsvaluesource.h
    src/pages/settingsvaluesource.cpp
    src/pages/choiceoptions.h
    src/pages/choiceoptions.cpp
    src/pages/fontstyles.h
    src/pages/fontstyles.cpp
    src/pages/scrollingconstants.h
    src/pages/scrollingconstants.cpp
    src/pages/animationconstants.h
    src/pages/animationconstants.cpp
    src/pages/placementorder.h
    src/pages/placementorder.cpp
    src/pages/monitorscope.h
    src/pages/monitorscope.cpp
    src/pages/virtualscreenstaging.h
    src/pages/virtualscreenstaging.cpp
    src/pages/settingscatalog.h
    src/pages/settingscatalog.cpp
    # The app-wide state as slices, and the two QML singletons of stateless
    # helpers (file URLs and the window geometry).
    src/appstate/appstate.h
    src/appstate/isettingssession.h
    src/appstate/appstate.cpp
    src/appstate/settingstransfer.h
    src/appstate/settingstransfer.cpp
    src/appstate/whatsnewhistory.h
    src/appstate/whatsnewhistory.cpp
    src/appstate/fileurl.h
    src/appstate/fileurl.cpp
    src/appstate/windowgeometry.h
    src/appstate/windowgeometry.cpp
    # The accessible expanded state of the expandable rows, on the Qt
    # versions that have it.
    src/appstate/accessibleexpansion.h
    src/appstate/accessibleexpansion.cpp
    src/pages/screenassignments.h
    src/pages/screenassignments.cpp
    src/pages/runningwindows.h
    src/pages/runningwindows.cpp
    src/pages/layoutlibrary.h
    src/pages/layoutlibrary.cpp
    src/pages/algorithmcatalog.h
    src/pages/algorithmcatalog.cpp
    src/pages/shortcutrecorder.h
    src/pages/shortcutrecorder.cpp
    src/pages/perscreenoverrides.h
    src/pages/perscreenoverrides.cpp
    src/pages/namedworkspaces.h
    src/pages/namedworkspaces.cpp
    src/pages/quicklayoutslots.h
    src/pages/quicklayoutslots.cpp
    src/pages/generalpagecontroller.h
    src/pages/generalpagecontroller.cpp
    src/pages/hostrendering.h
    src/pages/hostrendering.cpp
    src/pages/snappingtriggers.h
    src/pages/snappingtriggers.cpp
    src/pages/overlayspagecontroller.h
    src/pages/overlayspagecontroller.cpp
    src/pages/overlayspagecontroller_sets.cpp
    # Decoration drill-down page — PER-SURFACE chains of decoration shader
    # packs, resolved through a
    # DecorationProfileTree (baseline + walk-up inheritance). Parallel to
    # AnimationsPageController's tree model but with no per-event staging;
    # mutations write straight to the Settings decorationProfileTree.
    src/pages/decorationpagecontroller.h
    src/pages/decorationpagecontroller.cpp
    src/pages/decorationpreviewcontroller.h
    src/pages/decorationpreviewcontroller.cpp
    src/pages/animationpreviewcontroller.h
    src/pages/animationpreviewcontroller.cpp
    # Surface-taxonomy helper (parentChain) in a sibling TU. Same class,
    # separate TU.
    src/pages/decorationpagecontroller_paths.cpp
    src/pages/decorationpagecontroller_browser.cpp
    src/pages/decorationpagecontroller_sets.cpp
    # Pointer preview — drives a simulated pointer through the shipped
    # PointerHistory sampler for the pointer surface's preview canvas.
    src/pages/pointerpreviewcontroller.h
    src/pages/pointerpreviewcontroller.cpp
    # Internal header carrying the inline effect/parameter/profile→QVariantMap
    # helpers. Consumed only by decorationpagecontroller.cpp; kept separate to
    # hold the conversion helpers out of the controller TU.
    src/pages/decoration_controller_detail.h
    src/pages/algorithmtuning.h
    src/pages/algorithmtuning.cpp
    src/pages/tilingtriggers.h
    src/pages/tilingtriggers.cpp
    src/pages/scrollingtriggers.h
    src/pages/scrollingtriggers.cpp
    # PhosphorControl integration scaffold. PageAdapter wraps existing
    # plain-QObject page controllers so they can be registered with
    # PhosphorControl::PageRegistry without changing each controller's
    # inheritance. SettingsStagingDomain bridges SettingsSession's
    # central needsSave/save()/load() to the framework's StagingDomain
    # contract. Both are scaffolding for the in-progress settings/src
    # migration onto phosphor-libs/libs/phosphor-control.
    src/pageadapter.h
    src/pageadapter.cpp
    src/services/settingsstagingdomain.h
    src/services/settingsstagingdomain.cpp
    # Rules page — the unified rule surface. RuleController
    # owns one RuleModel (QAbstractListModel) and talks to the
    # daemon's org.phosphor_works.Placement.Rules adaptor.
    src/rules/rulemodel.h
    src/rules/rulemodel.cpp
    # Label composition + summaries, split from rulemodel.cpp for file-size.
    src/rules/rulemodel_labels.cpp
    src/rules/rulemodel_matchlabels.cpp
    # The static section / match-field name tables, split from
    # rulemodel_labels.cpp when that file in turn reached the size ceiling.
    src/rules/rulemodel_fieldtables.cpp
    src/rules/rulecontroller.h
    src/rules/rulecontroller.cpp
    # Read-only / projection methods of RuleController — sections,
    # rulesSnapshot, monitorOverview, ruleScreenIds, author surfaces
    # (matchFields/operatorsForField/actionTypes/defaultPayloadFor),
    # validation entry points. Same class, separate TU, no API change.
    src/rules/rulecontroller_views.cpp
    # RuleController's label-lookup and provider setters plus the QML
    # curve-label resolver. Thin pass-throughs into RuleModel.
    src/rules/rulecontroller_lookups.cpp
    # RuleController per-page dirty split + managed-baseline reset/discard.
    src/rules/rulecontroller_baseline.cpp
    # RuleController authoring metadata + templates — pure read-only helpers.
    # The controller's Q_INVOKABLE entry points (matchFields, operatorsForField,
    # actionTypes, newEmptyRule, ruleTemplates, newRuleFromTemplate) delegate
    # here.
    src/rules/ruleauthoring.h
    src/rules/ruleauthoring_p.h
    src/rules/ruleauthoring.cpp
    src/rules/ruleauthoring_actiondescriptions.cpp
    src/rules/ruleauthoring_actionparams.cpp
    src/rules/ruleauthoring_actions.cpp
    src/rules/ruletemplates.h
    src/rules/ruletemplates.cpp
    # Option lists built from live state for the rule editor's pickers (the
    # Zone condition's zones, the running-windows rows). Free functions, so
    # test_rule_picker_options compiles them without the controller.
    src/rules/rulepickeroptions.h
    src/rules/rulepickeroptions.cpp
    src/rules/rulelookups.h
    src/rules/rulelookups.cpp
    src/rules/rulelookups_install.cpp
    # QAbstractItemModel adapter that exposes a rule's match expression
    # to QtQuick.Controls.TreeView for read-only preview. Registered as a
    # QML type via the qt_add_qml_module call below.
    src/rules/matchexpressiontreemodel.h
    src/rules/matchexpressiontreemodel.cpp
    # Shared helpers used by multiple sub-controllers.
    src/utils/triggerutils.h
    src/utils/triggerutils.cpp
    src/utils/virtualscreenutils.h
    src/utils/virtualscreenutils.cpp
    # Service and utility modules.
    src/services/stagingservice.h
    src/services/stagingservice.cpp
    src/services/algorithmscaffold.h
    src/services/algorithmscaffold.cpp
    src/services/algorithmservice.h
    src/services/algorithmservice.cpp
    src/services/layoutstore.h
    src/services/layoutstore.cpp
    # DaemonController — daemon lifecycle management (start/stop/status)
    src/daemoncontroller.h
    src/daemoncontroller.cpp
    # LayoutPreview ↔ JSON/QVariantMap: provided by plasmazones_core
    # (was duplicated here previously; consolidated to avoid ODR drift).
    # Qt-only utilities (standalone-only, no KDE Framework deps)
    src/utils/screenhelper.h
    src/utils/screenhelper.cpp
    src/utils/screenprovider.h
    src/utils/screenprovider.cpp
    src/utils/gpudevicelist.h
    src/utils/gpudevicelist.cpp
    src/utils/dbusutils.h
)

add_executable(plasmazones-settings ${plasmazones_settings_SRCS})

# plasmazones_placement_host holds what PlasmaZones gives the placement
# settings module (PhosphorEngineRuntime::PlacementSettingsHost):
#  - The wobble lattice of the move preview.
#  - The prerequisite of dynamic workspaces.
#  - The layout import from KZones.
# The settings app and the tests of the modules link it.
# Not in the host tier (host/), which links only phosphor-libs and Qt.
add_library(plasmazones_placement_host STATIC
    placementhost/plasmazonesplacementhost.cpp
    placementhost/plasmazonesplacementhost.h
    src/utils/kzonesimporter.cpp
    src/utils/kzonesimporter.h
)
target_include_directories(plasmazones_placement_host
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/placementhost
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(plasmazones_placement_host
    PUBLIC
        plasmazones_core
    PRIVATE
        plasmazones_mesh_sim
        PhosphorRules::PhosphorRules
        PhosphorZones::PhosphorZones
        Qt6::Core
        Qt6::DBus
)

# The modules of the settings app. The metadata of each module
# (modules/<module>.json) names its pages, gives their keywords and lists its
# search entries. phosphor_add_control_module_metadata() validates it, adds
# the translations from the catalogs of the module
# (control-module-<module>_<lang>.ts) and builds the result into the app as
# the resource that ModuleLabels reads. A target holds the metadata of one
# module, so each module has an object library of its own. UNFINISHED: the
# catalogs ship their unfinished translations (lrelease runs without
# -nounfinished), so the labels use them too, as the code strings do.
set(PLASMAZONES_SETTINGS_MODULES placement plasmazones)
foreach(_pz_module IN LISTS PLASMAZONES_SETTINGS_MODULES)
    file(GLOB _pz_module_ts CONFIGURE_DEPENDS
        "${PROJECT_SOURCE_DIR}/plasmazones/data/translations/control-module-${_pz_module}_*.ts")
    # The English catalog is the source template, with no translations.
    list(FILTER _pz_module_ts EXCLUDE REGEX "_en\\.ts$")
    add_library(plasmazones_settings_module_${_pz_module} OBJECT)
    target_link_libraries(plasmazones_settings_module_${_pz_module} PRIVATE Qt6::Core)
    phosphor_add_control_module_metadata(plasmazones_settings_module_${_pz_module}
        METADATA ${CMAKE_CURRENT_SOURCE_DIR}/modules/${_pz_module}.json
        TS_FILES ${_pz_module_ts}
        UNFINISHED
        RESOURCE /org/plasmazones/settings/modules/${_pz_module}.json)
    target_link_libraries(plasmazones-settings PRIVATE plasmazones_settings_module_${_pz_module})
endforeach()

# The QML compiler of the app and of the plugin reads the types of each
# shared module that it imports. It reads them from where they are built
# (qml_install/). With an installed phosphor-libs, its modules' types are in
# its static import directory.
set(_pz_settings_qml_import_paths "${CMAKE_BINARY_DIR}/qml_install")
if(PHOSPHOR_LIBS_INSTALLED)
    list(APPEND _pz_settings_qml_import_paths "${PhosphorControl_STATIC_QML_IMPORT_PATH}")
endif()

# The `plasmazones` control module plugin (modules/plasmazones/).
add_subdirectory(modules/plasmazones)

# The catalog of each part of the settings app, and update-ts for them.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/SettingsCatalogs.cmake)

# update-ts refreshes the catalog of each part of the settings app
# (settings/cmake/SettingsCatalogs.cmake) from the sources of that part: the C++, the QML
# through the stubs of tools/qml-i18n-stubs.py, and for a module the strings
# of its metadata (MODULE_STRINGS_FILE, context PhosphorControlModule). One
# lupdate run for each catalog, so -no-obsolete drops only what the part no
# longer uses. See cmake/PhosphorTranslations.cmake for the main catalog.
find_package(Qt6LinguistTools QUIET)
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Qt6LinguistTools_FOUND AND Python3_Interpreter_FOUND AND TARGET update-ts)
    set(_pz_ts_dir "${PROJECT_SOURCE_DIR}/plasmazones/data/translations")
    set(_pz_stub_dir "${_pz_ts_dir}/.qml-stubs")
    set(_pz_update "")
    foreach(_pz_part IN ITEMS placement plasmazones host)
        if(_pz_part STREQUAL "host")
            set(_pz_catalog facet)
            # The chrome of phosphor-control is the window of the app shell.
            file(GLOB_RECURSE _pz_part_extra CONFIGURE_DEPENDS
                "${phosphor-libs_SOURCE_DIR}/libs/phosphor-control/src/*.cpp"
                "${phosphor-libs_SOURCE_DIR}/libs/phosphor-control/qml/*.qml")
        else()
            set(_pz_catalog control-module-${_pz_part})
            get_target_property(_pz_part_extra plasmazones_settings_module_${_pz_part} MODULE_STRINGS_FILE)
            # The strings of the metadata of the plugin of the module too.
            if(_pz_part STREQUAL "plasmazones")
                get_target_property(_pz_plugin_strings plasmazones_control_module MODULE_STRINGS_FILE)
                list(APPEND _pz_part_extra ${_pz_plugin_strings})
            endif()
        endif()
        set(_pz_part_cpp "")
        set(_pz_part_qml "")
        foreach(_pz_file IN LISTS PLASMAZONES_SETTINGS_I18N_${_pz_part})
            if(_pz_file MATCHES "\\.qml$")
                list(APPEND _pz_part_qml "${CMAKE_CURRENT_SOURCE_DIR}/${_pz_file}")
            else()
                list(APPEND _pz_part_cpp "${CMAKE_CURRENT_SOURCE_DIR}/${_pz_file}")
            endif()
        endforeach()
        file(GLOB _pz_part_ts CONFIGURE_DEPENDS "${_pz_ts_dir}/${_pz_catalog}_*.ts")
        # lupdate writes work copies. update-ts, which runs after this target,
        # merges the real message changes of every catalog back with
        # tools/ts-update.py (cmake/PhosphorTranslations.cmake says why).
        phosphor_ts_work_files(_pz_part_work ${_pz_part_ts})
        set(_pz_list "${_pz_stub_dir}/settings-${_pz_part}.txt")
        list(APPEND _pz_update
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/qml-i18n-stubs.py
                --source-root ${PROJECT_SOURCE_DIR} --out-dir ${_pz_stub_dir} --list ${_pz_list} ${_pz_part_qml}
            COMMAND ${Python3_EXECUTABLE} ${PHOSPHOR_TS_UPDATE_TOOL} prepare --work-dir ${PHOSPHOR_TS_WORK_DIR}
                ${_pz_part_ts}
            COMMAND Qt6::lupdate -no-obsolete
                -I ${PROJECT_SOURCE_DIR}/libs/plasmazones-core/src
                -I ${CMAKE_CURRENT_SOURCE_DIR}/src
                -I ${CMAKE_CURRENT_SOURCE_DIR}/host/src
                -I ${phosphor-libs_SOURCE_DIR}/libs/phosphor-control/include
                ${_pz_part_cpp} ${_pz_part_extra} "@${_pz_list}"
                -ts ${_pz_part_work})
    endforeach()
    add_custom_target(update-ts-settings
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${_pz_stub_dir}
        ${_pz_update}
        COMMENT "Updating the catalogs of the settings app from its sources (lupdate)"
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        VERBATIM)
    foreach(_pz_module IN LISTS PLASMAZONES_SETTINGS_MODULES)
        add_dependencies(update-ts-settings plasmazones_settings_module_${_pz_module}_module_metadata)
    endforeach()
    add_dependencies(update-ts-settings plasmazones_control_module_module_metadata)
    add_dependencies(update-ts update-ts-settings)
endif()

# GCC 16 LTO false positive: stageEntries() builds a QList of entries whose
# DecorationProfile holds std::optional members. A disengaged optional's payload
# bytes are legitimately uninitialized and only ever read behind the engaged
# flag, but GCC's link-time IPA maybe-uninitialized pass loses that guard across
# the QList append/reallocation inline chain and warns against the Qt headers
# (qswap.h / qshareddata_impl.h / bits/move.h). The warnings surface at the
# ltrans stage, so in-source diagnostic pragmas cannot reach them (the reported
# location is outside the pragma region) and whether they fire varies with LTO
# partitioning. Deterministic, file-scoped treatment: keep this one TU out of
# LTO so its functions are never re-analyzed at link, and silence the same
# false positive class in its own compile.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # pages/-qualified: source-file properties key on the resolved path, so the
    # bare basename attached the property to a phantom file after the v3.3
    # reorg moved the controllers under pages/ and this block was a silent
    # no-op.
    set_source_files_properties(src/pages/decorationpagecontroller_sets.cpp PROPERTIES
        COMPILE_OPTIONS "-fno-lto;-Wno-maybe-uninitialized")
endif()

target_include_directories(plasmazones-settings PRIVATE
    ${PROJECT_BINARY_DIR}/generated
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    # qt_add_qml_module's generated type registration includes QML_ELEMENT
    # headers by bare basename (__has_include(<rulemodel.h>)), so the
    # directory holding those sources must be an include dir.
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rules
    ${CMAKE_CURRENT_SOURCE_DIR}/src/appstate
)

# The QML of the settings is in settings/qml/, beside src/ as Afterglow
# keeps afterglow/qml/. Each file keeps the resource path that it had when it
# was in this directory (qml/<file>), so qrc URLs, the qmldir and the
# page registry do not change.
set(_pz_settings_qml ${CMAKE_CURRENT_SOURCE_DIR}/qml)
file(GLOB_RECURSE _pz_settings_qml_files RELATIVE ${_pz_settings_qml} CONFIGURE_DEPENDS ${_pz_settings_qml}/*.qml ${_pz_settings_qml}/*.js)
foreach(_pz_qml_file IN LISTS _pz_settings_qml_files)
    set_source_files_properties(${_pz_settings_qml}/${_pz_qml_file} PROPERTIES QT_RESOURCE_ALIAS qml/${_pz_qml_file})
endforeach()

# Mark CurvePresets.qml as a QML singleton BEFORE the qt_add_qml_module
# call below. `qt_add_qml_module`'s auto-detection of `pragma Singleton`
# is unreliable on Qt 6.11 with our generator setup: the qmldir entry
# came out as a plain `CurvePresets 1.0 qml/pages/animations/CurvePresets.qml` — no
# `singleton` keyword — and consumers ended up accessing the QML *type*
# instead of the singleton instance ("TypeError: Property 'X' of object
# CurvePresets is not a function" at first AnimationEventCard /
# CurveEditorDialog load). Setting QT_QML_SINGLETON_TYPE on the source
# file forces qt_add_qml_module to write the `singleton` keyword. This
# MUST come before qt_add_qml_module — the function reads the property
# at registration time, not at link time.
set_source_files_properties(${_pz_settings_qml}/pages/animations/CurvePresets.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# TriggerLabels is a singleton for the same reason: the trigger bit tables are
# shared between the trigger editor and the profile diff.
set_source_files_properties(${_pz_settings_qml}/components/TriggerLabels.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# PreviewCanvas is a singleton for the same reason: the fixed composition size
# is shared by the decoration, pointer and animation preview panes and by their
# hosts, none of which can be handed it before they lay themselves out.
set_source_files_properties(${_pz_settings_qml}/pages/shaders/PreviewCanvas.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(plasmazones-settings
    URI org.plasmazones.settings
    VERSION 1.0
    IMPORT_PATH ${_pz_settings_qml_import_paths}
    RESOURCE_PREFIX /qt/qml
    SOURCES
        # C++ types exposed to QML via QML_ELEMENT — qt_add_qml_module
        # needs the source listed here (separately from the executable's
        # SOURCES above) so the moc-generated qmltyperegistration picks up
        # the macro and emits the type in plasmazones-settings.qmltypes.
        src/rules/matchexpressiontreemodel.h
        src/rules/matchexpressiontreemodel.cpp
        # RuleModel — exposed as `RuleModel` (uncreatable) so
        # QML can reference its `Section` enum (e.g.
        # `RuleModel.Animation`) and `Roles` enum (e.g.
        # `RuleModel.SectionRole`) without QML hardcoding the
        # integer values.
        src/rules/rulemodel.h
        src/rules/rulemodel.cpp
        # FileUrl and WindowGeometry — singletons of stateless helpers, so
        # no page needs an object for them.
        src/appstate/fileurl.h
        src/appstate/fileurl.cpp
        src/appstate/windowgeometry.h
        src/appstate/windowgeometry.cpp
        # AccessibleExpansion, which the expandable rows declare.
        src/appstate/accessibleexpansion.h
        src/appstate/accessibleexpansion.cpp
    QML_FILES
        ${_pz_settings_qml}/Main.qml
        ${_pz_settings_qml}/dialogs/ConfirmDialogs.qml
        ${_pz_settings_qml}/components/Toast.qml
        ${_pz_settings_qml}/dialogs/KeyboardShortcutOverlay.qml
        ${_pz_settings_qml}/components/GlobalSearchField.qml
        ${_pz_settings_qml}/GeneralPage.qml
        ${_pz_settings_qml}/RenderingCard.qml
        # Snapping, organized by subject (Overlay / Zone Selector / Window),
        # each with a Behavior page. The overlay's own appearance and its
        # shader assignments moved out to Appearance → Overlays (grouped
        # further down). The window border / title-bar appearance AND the
        # unified gaps are shared across modes and live on the top-level
        # WindowAppearancePage.
        ${_pz_settings_qml}/pages/snapping/SnappingOverlayBehaviorPage.qml
        ${_pz_settings_qml}/pages/snapping/SnappingZoneSelectorPage.qml
        ${_pz_settings_qml}/pages/snapping/SnappingWindowBehaviorPage.qml
        ${_pz_settings_qml}/pages/tiling/TilingBehaviorPage.qml
        ${_pz_settings_qml}/pages/tiling/TilingAlgorithmPage.qml
        ${_pz_settings_qml}/pages/tiling/TilingSimplePage.qml
        ${_pz_settings_qml}/pages/snapping/SnappingSimplePage.qml
        ${_pz_settings_qml}/components/GlobalTimingDefaultsCard.qml
        ${_pz_settings_qml}/pages/animations/AnimationWindowFilterCard.qml
        ${_pz_settings_qml}/pages/snapping/SnappingWindowHandlingCard.qml
        ${_pz_settings_qml}/pages/snapping/SnappingFocusCard.qml
        ${_pz_settings_qml}/pages/snapping/SnappingZoneSpanCard.qml
        ${_pz_settings_qml}/pages/snapping/SnappingDragTriggerRow.qml
        ${_pz_settings_qml}/pages/tiling/TilingWindowHandlingCard.qml
        ${_pz_settings_qml}/pages/tiling/TilingFocusCard.qml
        # Scrolling: the condensed simple page, the advanced leaves
        # (Columns / Tabs / Window / Strip Selector), the Configuration
        # leaves (template priority + the quick-shortcuts page binding
        # templates to the quick digits), and the cards the two surfaces
        # host (the drag re-insert trio is advanced-only; Window handling,
        # Strip direction and Focus are shared with the simple page).
        ${_pz_settings_qml}/pages/scrolling/ScrollingZoneSelectorPage.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingSimplePage.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingColumnsPage.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingTabsPage.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingWindowPage.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingOrderingPage.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingQuickShortcutsPage.qml
        ${_pz_settings_qml}/pages/scrolling/PresetListEditor.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingWindowHandlingCard.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingDragInsertCard.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingEdgeScrollCard.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingDropIndicatorCard.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingFocusCard.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingStripDirectionCard.qml
        # Shared, mode-neutral page: the baseline window-appearance editor, which
        # also hosts the unified inner/outer gap controls.
        ${_pz_settings_qml}/pages/decoration/WindowAppearancePage.qml
        ${_pz_settings_qml}/EditorPage.qml
        # Per-mode library pages — thin hosts fixing the shared
        # LayoutBrowserPage to one view (snapping layouts / tiling
        # algorithms / scrolling templates).
        ${_pz_settings_qml}/pages/layouts/LayoutBrowserPage.qml
        ${_pz_settings_qml}/pages/snapping/SnappingLayoutsPage.qml
        ${_pz_settings_qml}/pages/tiling/TilingLibraryPage.qml
        ${_pz_settings_qml}/pages/scrolling/ScrollingTemplatesPage.qml
        ${_pz_settings_qml}/pages/snapping/SnappingQuickShortcutsPage.qml
        ${_pz_settings_qml}/OrderingPage.qml
        ${_pz_settings_qml}/pages/snapping/SnappingOrderingPage.qml
        ${_pz_settings_qml}/pages/tiling/TilingQuickShortcutsPage.qml
        ${_pz_settings_qml}/pages/tiling/TilingOrderingPage.qml
        # Rules — the unified rule page replacing the five legacy
        # assignment / app-rule surfaces. Every component (including the
        # recursively-instantiated MatchExpressionEditor) MUST be listed.
        ${_pz_settings_qml}/pages/rules/RulesPage.qml
        # Settings profiles: tree list page, expandable row, new-profile dialog.
        ${_pz_settings_qml}/pages/profiles/ProfilesPage.qml
        ${_pz_settings_qml}/pages/profiles/ProfileRow.qml
        ${_pz_settings_qml}/pages/profiles/ProfileComboBox.qml
        ${_pz_settings_qml}/pages/profiles/ProfileSwitcherHeader.qml
        ${_pz_settings_qml}/components/SectionHeaderPill.qml
        ${_pz_settings_qml}/pages/profiles/ProfileDiffView.qml
        ${_pz_settings_qml}/js/ProfileDiffTree.js
        ${_pz_settings_qml}/pages/profiles/ProfileSignature.qml
        ${_pz_settings_qml}/pages/profiles/NewProfileDialog.qml
        ${_pz_settings_qml}/pages/screens/MonitorOverview.qml
        ${_pz_settings_qml}/pages/screens/MonitorOverviewTile.qml
        ${_pz_settings_qml}/components/ExpandableRowDelegate.qml
        ${_pz_settings_qml}/components/ExpandChevron.qml
        ${_pz_settings_qml}/components/ReorderableColumn.qml
        ${_pz_settings_qml}/pages/rules/RuleRow.qml
        ${_pz_settings_qml}/pages/rules/RuleSectionList.qml
        ${_pz_settings_qml}/pages/rules/RuleEditorSheet.qml
        ${_pz_settings_qml}/pages/rules/RuleEditorBody.qml
        ${_pz_settings_qml}/pages/rules/RuleEditorStatusBar.qml
        ${_pz_settings_qml}/pages/rules/AddRuleWizard.qml
        ${_pz_settings_qml}/dialogs/DiscardChangesDialog.qml
        ${_pz_settings_qml}/pages/rules/RuleStartPicker.qml
        ${_pz_settings_qml}/pages/rules/RuleStartTile.qml
        ${_pz_settings_qml}/pages/rules/MatchExpressionEditor.qml
        ${_pz_settings_qml}/pages/rules/MatchExpressionView.qml
        ${_pz_settings_qml}/pages/rules/ActionListView.qml
        ${_pz_settings_qml}/pages/rules/MatchLeafEditor.qml
        ${_pz_settings_qml}/pages/rules/ActionListEditor.qml
        ${_pz_settings_qml}/pages/rules/ActionRow.qml
        ${_pz_settings_qml}/pages/rules/ActionParamEditors.qml
        ${_pz_settings_qml}/pages/rules/ActionParamPickers.qml
        ${_pz_settings_qml}/pages/rules/ActionPresetEditor.qml
        ${_pz_settings_qml}/pages/rules/ActionShaderParamsEditor.qml
        ${_pz_settings_qml}/pages/animations/InertAnimationEventChip.qml
        ${_pz_settings_qml}/pages/animations/StockAnimationConflictChip.qml
        ${_pz_settings_qml}/AboutPage.qml
        ${_pz_settings_qml}/WhatsNewPage.qml
        ${_pz_settings_qml}/pages/screens/MonitorModePreviews.qml
        ${_pz_settings_qml}/pages/screens/MonitorStatePage.qml
        ${_pz_settings_qml}/pages/screens/VirtualScreensPage.qml
        ${_pz_settings_qml}/pages/screens/VirtualScreenPreview.qml
        ${_pz_settings_qml}/pages/workspaces/WorkspacesBehaviorPage.qml
        ${_pz_settings_qml}/pages/workspaces/KWinDesktopShortcutsRow.qml
        ${_pz_settings_qml}/pages/workspaces/KWinPerOutputConsentMessage.qml
        ${_pz_settings_qml}/pages/workspaces/NamedWorkspacesPage.qml
        ${_pz_settings_qml}/pages/workspaces/NamedWorkspaceRow.qml
        ${_pz_settings_qml}/pages/workspaces/WorkspacesShortcutsPage.qml
        # Sub-components (copied from KCM)
        ${_pz_settings_qml}/pages/layouts/QuickLayoutSlotsCard.qml
        ${_pz_settings_qml}/dialogs/WindowPickerDialog.qml
        ${_pz_settings_qml}/pages/layouts/LayoutComboBox.qml
        ${_pz_settings_qml}/pages/layouts/LayoutContextMenu.qml
        ${_pz_settings_qml}/components/WideComboBox.qml
        ${_pz_settings_qml}/components/MatchValueCombo.qml
        ${_pz_settings_qml}/dialogs/FontPickerDialog.qml
        ${_pz_settings_qml}/components/ColorButton.qml
        ${_pz_settings_qml}/components/InputCapture.qml
        ${_pz_settings_qml}/components/ModifierAndMouseCheckBoxes.qml
        ${_pz_settings_qml}/dialogs/PositionPicker.qml
        ${_pz_settings_qml}/pages/tiling/AlgorithmPreview.qml
        ${_pz_settings_qml}/pages/tiling/AlgorithmPreviewCard.qml
        ${_pz_settings_qml}/pages/layouts/LayoutThumbnail.qml
        ${_pz_settings_qml}/pages/screens/PerScreenOverrideHelper.qml
        ${_pz_settings_qml}/pages/screens/DisplayMap.qml
        ${_pz_settings_qml}/pages/screens/MonitorScopeChip.qml
        ${_pz_settings_qml}/pages/screens/ScopedSettingsCard.qml
        ${_pz_settings_qml}/pages/layouts/LayoutGridDelegate.qml
        ${_pz_settings_qml}/pages/layouts/LayoutManageCard.qml
        ${_pz_settings_qml}/pages/layouts/KZonesImportLabels.qml
        ${_pz_settings_qml}/pages/layouts/LayoutFilterBar.qml
        ${_pz_settings_qml}/js/LayoutFilterLogic.js
        # Shared group/sort infrastructure (Layouts + Rules pages)
        ${_pz_settings_qml}/components/GroupSortBar.qml
        ${_pz_settings_qml}/js/GroupSortLogic.js
        # Shared theme-font construction (whole-group `font:` bindings)
        ${_pz_settings_qml}/js/FontUtils.js
        ${_pz_settings_qml}/pages/screens/ZoneSelectorSection.qml
        ${_pz_settings_qml}/pages/screens/ZoneSelectorPositionCard.qml
        ${_pz_settings_qml}/pages/screens/ZoneSelectorPreviewSizeCard.qml
        ${_pz_settings_qml}/pages/screens/ScrollingZoneSelectorSection.qml
        ${_pz_settings_qml}/pages/animations/EasingPreview.qml
        # Animations page — Phase 1+2 salvage from PR #291. Standalone
        # widgets + JS helpers; sub-pages and per-event cards land in
        # later phases. Phase 2 widgets (CurveThumbnail, SpringPreview,
        # CurveEditorDialog) bind to (omega, zeta) per
        # `PhosphorAnimation::Spring`. CurvePresets is a singleton
        # consumed by every Animations sub-page and the editor dialog.
        ${_pz_settings_qml}/pages/animations/AnimatedBoxTrack.qml
        ${_pz_settings_qml}/pages/animations/AnimationEventCard.qml
        ${_pz_settings_qml}/pages/animations/AnimationEventCardWriters.qml
        ${_pz_settings_qml}/pages/animations/AnimationEventCardShaderIo.qml
        ${_pz_settings_qml}/pages/animations/AnimationEventCardTimingIo.qml
        ${_pz_settings_qml}/pages/animations/AnimationEventCardBanners.qml
        ${_pz_settings_qml}/pages/animations/AnimationEventCardList.qml
        ${_pz_settings_qml}/pages/animations/AnimationProfileEditor.qml
        ${_pz_settings_qml}/pages/animations/AnimationsWindowsPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsWindowMotionPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsWindowDraggingPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsOsdsPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsOverlaysPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsDesktopsPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsShellPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsScrollingPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsEditorPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsSidePanelsPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsWidgetsPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsGeneralPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsSimplePage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsMotionSetsPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsPresetsPage.qml
        ${_pz_settings_qml}/pages/animations/AnimationsShadersPage.qml
        # Appearance → Overlays: how the zone overlay looks, which shader each
        # layout draws, and the Library holding the pack browser and saved sets.
        ${_pz_settings_qml}/pages/overlays/OverlaysAppearancePage.qml
        ${_pz_settings_qml}/pages/overlays/OverlaysLibraryPage.qml
        ${_pz_settings_qml}/pages/overlays/OverlaysAssignmentsPage.qml
        ${_pz_settings_qml}/pages/overlays/OverlayShaderAssignmentCard.qml
        ${_pz_settings_qml}/pages/overlays/OverlaySetsPage.qml
        # Decoration drill-down — per-surface override cards (Windows / OSDs /
        # Popups / Shell), each driving a ChainEditor (ordered decoration-pack
        # list with per-pack params) and border/titlebar field overrides via
        # DecorationPageController.
        ${_pz_settings_qml}/pages/decoration/DecorationSetsPage.qml
        ${_pz_settings_qml}/pages/decoration/DecorationShadersPage.qml
        ${_pz_settings_qml}/pages/decoration/DecorationWindowsPage.qml
        ${_pz_settings_qml}/pages/decoration/DecorationOsdsPage.qml
        ${_pz_settings_qml}/pages/decoration/DecorationPopupsPage.qml
        ${_pz_settings_qml}/pages/decoration/DecorationShellPage.qml
        ${_pz_settings_qml}/pages/decoration/DecorationPointerPage.qml
        ${_pz_settings_qml}/pages/decoration/DecorationSurfaceCardList.qml
        ${_pz_settings_qml}/pages/decoration/DecorationSurfaceCard.qml
        ${_pz_settings_qml}/pages/tiling/ChainEditor.qml
        # Pack-agnostic shader-browser components — shared by the
        # animation-shader, snapping-overlay-shader and decoration-shader
        # pages. All three are thin wrappers that pass the right controller
        # bridge.
        ${_pz_settings_qml}/pages/shaders/ShaderBrowserPage.qml
        ${_pz_settings_qml}/pages/shaders/ShaderBrowserCard.qml
        # Domain-agnostic sets page + rich set card — shared by the Sets pages
        # under Animations, Decorations and Overlays. All three are thin
        # wrappers that pass the right ShaderSetStore bridge plus their
        # domain copy.
        ${_pz_settings_qml}/pages/shaders/ShaderSetsPage.qml
        ${_pz_settings_qml}/pages/shaders/ShaderSetCard.qml
        # Shared drag-and-drop import band (shader packs, layouts /
        # algorithms, sets).
        ${_pz_settings_qml}/components/FileDropZone.qml
        ${_pz_settings_qml}/pages/shaders/ImportDropCard.qml
        # Shared row badge (neutral metadata + highlighted state).
        ${_pz_settings_qml}/components/MetadataChip.qml
        ${_pz_settings_qml}/components/FilterMenuButton.qml
        # Stay-open checkable menu item used by FilterMenuButton, the one
        # checkbox-filter-menu implementation (Layouts via LayoutFilterBar's
        # invisible instances, Rules + shader browser directly).
        ${_pz_settings_qml}/components/StayOpenMenuItem.qml
        ${_pz_settings_qml}/pages/shaders/PreviewCanvas.qml
        ${_pz_settings_qml}/pages/shaders/PackPreview.qml
        ${_pz_settings_qml}/pages/shaders/PackEditorBody.qml
        ${_pz_settings_qml}/pages/shaders/PresetRow.qml
        ${_pz_settings_qml}/pages/shaders/DecorationChainPreview.qml
        ${_pz_settings_qml}/pages/shaders/DecorationPreviewPane.qml
        ${_pz_settings_qml}/pages/shaders/AnimationPreviewPane.qml
        ${_pz_settings_qml}/pages/shaders/PointerPreviewCanvas.qml
        ${_pz_settings_qml}/pages/shaders/PointerPreviewPane.qml
        ${_pz_settings_qml}/pages/shaders/PointerPackNotices.qml
        ${_pz_settings_qml}/pages/shaders/ShaderBrowserDetailDialog.qml
        ${_pz_settings_qml}/pages/animations/CurveEditorDialog.qml
        ${_pz_settings_qml}/pages/animations/CurvePresets.qml
        ${_pz_settings_qml}/components/TriggerLabels.qml
        ${_pz_settings_qml}/pages/animations/CurveThumbnail.qml
        ${_pz_settings_qml}/pages/animations/SpringPreview.qml
        ${_pz_settings_qml}/js/EasingCurve.js
        ${_pz_settings_qml}/js/SpringPhysics.js
        ${_pz_settings_qml}/components/SettingsCard.qml
        ${_pz_settings_qml}/pages/layouts/GapsSettingsCard.qml
        ${_pz_settings_qml}/components/WindowFilterCard.qml
        ${_pz_settings_qml}/pages/decoration/OsdCard.qml
        ${_pz_settings_qml}/components/ShortcutCaptureField.qml
        ${_pz_settings_qml}/components/ModifierComboBox.qml
        ${_pz_settings_qml}/components/ConfigComboBox.qml
        ${_pz_settings_qml}/components/ConfigIntPercentSlider.qml
        ${_pz_settings_qml}/components/ConfigModifierComboBox.qml
        ${_pz_settings_qml}/components/ConfigPercentSlider.qml
        ${_pz_settings_qml}/components/ConfigShortcutField.qml
        ${_pz_settings_qml}/components/ConfigSpinBox.qml
        ${_pz_settings_qml}/components/ConfigSwitch.qml
        ${_pz_settings_qml}/components/ConfigTriggerGraceRow.qml
        ${_pz_settings_qml}/components/SettingsSlider.qml
        ${_pz_settings_qml}/components/SettingsSpinBox.qml
        ${_pz_settings_qml}/components/SettingsToggleRow.qml
        ${_pz_settings_qml}/components/SettingsSwitch.qml
        ${_pz_settings_qml}/components/SettingsRow.qml
        ${_pz_settings_qml}/components/SettingsSeparator.qml
        ${_pz_settings_qml}/components/TriggerGraceRow.qml
        ${_pz_settings_qml}/components/SettingsFlickable.qml
        ${_pz_settings_qml}/js/AlgorithmCapabilities.js
        ${_pz_settings_qml}/js/SearchAnchorHelpers.js
        ${_pz_settings_qml}/js/MenuInsert.js
        ${_pz_settings_qml}/js/PresetList.js
        ${_pz_settings_qml}/components/SettingsButtonGroup.qml
        # The sentinel-fallback color surface: the inner control (swatch,
        # hex, reset) plus the SettingsRow wrapper the settings pages host.
        ${_pz_settings_qml}/components/ThemeFallbackColorControl.qml
        ${_pz_settings_qml}/components/ThemeFallbackColorRow.qml
        ${_pz_settings_qml}/pages/layouts/NewLayoutDialog.qml
        ${_pz_settings_qml}/pages/tiling/NewAlgorithmDialog.qml
        ${_pz_settings_qml}/pages/wizard/WizardStepIndicator.qml
        ${_pz_settings_qml}/pages/wizard/WizardFooter.qml
        ${_pz_settings_qml}/pages/wizard/WizardTemplateCard.qml
        ${_pz_settings_qml}/pages/wizard/WizardPreviewBadge.qml
        ${_pz_settings_qml}/pages/wizard/WizardConfigCard.qml
        ${_pz_settings_qml}/pages/wizard/WizardPreviewFrame.qml
        ${_pz_settings_qml}/js/WizardUtils.js
        ${_pz_settings_qml}/js/MatchWireValue.js
        ${_pz_settings_qml}/js/ExportFileName.js
    NO_PLUGIN
)

# Embed What's New data + its JSON Schema (the committed
# data/schemas/whatsnew.schema.json, single source of truth shared with CI).
# whatsnew.json lands at :/whatsnew.json and the schema at
# :/schemas/whatsnew.schema.json, so loadWhatsNewHistory() can validate it on load.
qt_add_resources(plasmazones-settings "whatsnew_data"
    PREFIX "/"
    BASE "${PROJECT_SOURCE_DIR}/plasmazones/data"
    FILES
        ${PROJECT_SOURCE_DIR}/plasmazones/data/whatsnew.json
        ${PROJECT_SOURCE_DIR}/plasmazones/data/schemas/whatsnew.schema.json
)

target_link_libraries(plasmazones-settings
    PRIVATE
        plasmazones_settings_host  # the host tier (host/)
        plasmazones_placement_host  # what PlasmaZones gives the placement module, and KZones
        plasmazones_core
        PhosphorZoneRendering::PhosphorZoneRendering
        PhosphorRendering::PhosphorRendering  # ShaderEffect, the raw item the animation and
                                              # pointer previews instantiate (main.cpp and the
                                              # two preview controllers include it directly)
        plasmazones_shaderpreview  # shared ShaderPreviewController feed (T3.1)
        plasmazones_mesh_sim  # the wobble-lattice integrator that the KWin effect runs too
        PhosphorAudio::PhosphorAudio  # CavaSpectrumProvider, used directly by the
                                      # decoration preview controller (it also arrives
                                      # transitively, but this is a direct dependency)
        PhosphorShaders::PhosphorShaders  # ShaderRegistry::wallpaperPath / loadWallpaperImage,
                                          # called directly by the decoration preview
                                          # controller — same case as PhosphorAudio above
        PhosphorWorkspaces::PhosphorWorkspaces  # WorkspaceReconciler::DefaultDesktopCap, which the
                                                # workspaces cap banner and the Named page's position
                                                # bound read (pages/namedworkspaces.cpp). A
                                                # header constant: the link is for the include path
        PhosphorShortcuts::PhosphorShortcuts  # GlobalShortcutBlock: the in-page chord recorders
                                              # suspend global shortcuts while they capture
        PhosphorFsLoader::PhosphorFsLoader  # SchemaValidator — validates whatsnew.json on load
        PhosphorAnimation::PhosphorAnimation  # motion runtime
        # The backing library of the shared org.phosphor.animation module:
        # main.cpp sets the default curve registry and clock manager in it,
        # and the module that the QML engine loads reads the same copy.
        PhosphorAnimation::PhosphorAnimationQmlShared
        PhosphorSurface::PhosphorSurface  # SurfaceShaderRegistry/Effect (Decoration page)
        PhosphorPointer::PhosphorPointer  # PointerShaderRegistry/Effect + the
                                          # PointerHistory sampler and the UBO tail
                                          # extension (pointer surface + preview)
        PhosphorControl::PhosphorControl  # ApplicationController, PageController, IStagingDomain
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::DBus
        Qt6::Widgets
        KF6::Kirigami
)

# The shared QML modules of the settings app. The app links none of them: the
# engine loads each one from the import directory in PlasmaZones' private
# library directory (main.cpp adds it), so the process has one copy of each,
# which a control module loaded as a plugin can import by URI too. A linked
# module would be a second copy of its types. The app links the backing
# library of org.phosphor.animation only, for its C++ API. phosphor-libs' own
# modules come from the system's QML path when PlasmaZones links an installed
# phosphor-libs (the Nix package).
set(_pz_settings_shared_qml_modules Phosphor.Components org.phosphor.zonerendering)
if(NOT PHOSPHOR_LIBS_INSTALLED)
    list(APPEND _pz_settings_shared_qml_modules org.phosphor.control org.phosphor.animation org.phosphor.surface)
endif()
# Built before the app, so that the compiler of the app's QML finds their
# types (IMPORT_PATH above), and a build-tree run finds them in qml_install/.
foreach(_pz_qml_shared IN ITEMS PhosphorComponentsQmlShared PhosphorZoneRenderingQmlShared
                                PhosphorControlQmlShared PhosphorAnimationQmlShared
                                PhosphorSurfaceQuickQmlShared)
    if(TARGET ${_pz_qml_shared})
        add_dependencies(plasmazones-settings ${_pz_qml_shared}plugin)
    endif()
endforeach()
# The import directory, relative to the program, for main.cpp.
phosphor_embedded_dirs(QMLDIR _pz_settings_qmldir)
foreach(_pz_dir_var IN ITEMS KDE_INSTALL_BINDIR _pz_settings_qmldir)
    if(IS_ABSOLUTE "${${_pz_dir_var}}")
        set(${_pz_dir_var}_full "${${_pz_dir_var}}")
    else()
        set(${_pz_dir_var}_full "${CMAKE_INSTALL_PREFIX}/${${_pz_dir_var}}")
    endif()
endforeach()
file(RELATIVE_PATH _pz_settings_qmldir_relative "${KDE_INSTALL_BINDIR_full}" "${_pz_settings_qmldir_full}")
target_compile_definitions(plasmazones-settings PRIVATE
    PLASMAZONES_SETTINGS_QML_IMPORT_DIR="${_pz_settings_qmldir_relative}")
# The same place in the build tree links to the directory where the shared
# modules are built, so the program also runs from the build tree. The link is
# made only inside the build tree.
get_target_property(_pz_settings_output_dir plasmazones-settings RUNTIME_OUTPUT_DIRECTORY)
if(NOT _pz_settings_output_dir)
    set(_pz_settings_output_dir "${CMAKE_CURRENT_BINARY_DIR}")
endif()
set(_pz_settings_build_qmldir "${_pz_settings_output_dir}/${_pz_settings_qmldir_relative}")
cmake_path(NORMAL_PATH _pz_settings_build_qmldir)
cmake_path(IS_PREFIX CMAKE_BINARY_DIR "${_pz_settings_build_qmldir}" NORMALIZE _pz_settings_build_qmldir_inside)
if(_pz_settings_build_qmldir_inside)
    cmake_path(GET _pz_settings_build_qmldir PARENT_PATH _pz_settings_build_qmldir_parent)
    add_custom_command(TARGET plasmazones-settings POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_pz_settings_build_qmldir_parent}"
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${_pz_settings_build_qmldir}"
        COMMAND ${CMAKE_COMMAND} -E create_symlink "${CMAKE_BINARY_DIR}/qml_install" "${_pz_settings_build_qmldir}"
        VERBATIM)
else()
    message(STATUS "plasmazones-settings: no import directory in the build tree. "
                   "Set QML_IMPORT_PATH to ${CMAKE_BINARY_DIR}/qml_install to run it from there.")
endif()

install(TARGETS plasmazones-settings DESTINATION ${KDE_INSTALL_BINDIR})
# The embedded Phosphor libraries that it links are installed with it, and the
# shared QML modules in the import directory.
phosphor_install_embedded(FOR plasmazones-settings QML_MODULES ${_pz_settings_shared_qml_modules})
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/data/org.phosphor_works.Facet.desktop DESTINATION ${KDE_INSTALL_APPDIR})
# AppStream metainfo: so Discover, GNOME Software and the KDE store list the
# settings app with its summary, screenshots and content rating.
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/data/org.phosphor_works.Facet.metainfo.xml
        DESTINATION ${KDE_INSTALL_METAINFODIR})

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
