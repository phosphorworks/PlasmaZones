# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The tests of the settings app. They link only libs/ and the shared test
# support, so that they can move to the Facet repository with the app. The
# tests in module/ are the exception. They test the `plasmazones` module
# plugin and the host registrations of PlasmaZones (settings/placementhost),
# which stay in PlasmaZones.

include(${PLASMAZONES_TEST_SUPPORT_DIR}/cmake/PlasmaZonesTestSupport.cmake)
plasmazones_test_directory()

# The settings sources that the tests compile, the build tree for
# plasmazones_shaderpreview_export.h, and this folder for its own helpers/.
include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/settings/src
    ${PROJECT_BINARY_DIR}/settings
)

# The page-keys TU and what it links with: the page topology, the page data
# and the animation page scope. Every test that compiles the page keys takes
# this list, so a new dependency of the page keys reaches each of them.
set(PZ_TEST_PAGE_KEYS_SOURCES
    ${PROJECT_SOURCE_DIR}/settings/src/pages/pagetopology.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/pagekeys.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/pagedata.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/animationpagescope.cpp
)

# Ownership invariants for the per-page config manifest.
# Source lives under settings/ rather than config/, because it compiles the
# settings app's page-topology TU. It is grouped under this banner because
# what it asserts is config-key ownership, and there is no settings/ banner.
# Compiles the page-topology and page-keys TUs directly (the composition root
# lives in the settings executable, not a library) and only ever calls their
# static accessors, so no moc/vtable for the class itself is needed. The
# page-keys TU reads the workspace types and the animation page scope, and the
# test walks the PhosphorConfig schema, so those libraries are named rather
# than reached through plasmazones_core's PUBLIC link.
add_executable(test_page_owned_config_keys
    test_page_owned_config_keys.cpp
    ${PZ_TEST_PAGE_KEYS_SOURCES}
)
target_link_libraries(test_page_owned_config_keys PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
    PhosphorAnimation::PhosphorAnimation PhosphorControl::PhosphorControl PhosphorRules::PhosphorRules
    PhosphorWorkspaces::PhosphorWorkspaces PhosphorConfig::PhosphorConfig)
add_test(NAME test_page_owned_config_keys COMMAND test_page_owned_config_keys)

# PageRegistry owns the active page, the mode and the dirty marks. Compiled
# like the test above, with the registry and a real ApplicationController.
add_executable(test_page_registry
    services/test_page_registry.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pageadapter.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/pageregistry.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/externaleditscope.cpp
    ${PZ_TEST_PAGE_KEYS_SOURCES}
)
target_link_libraries(test_page_registry PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
    PhosphorControl::PhosphorControl PhosphorRules::PhosphorRules
    PhosphorWorkspaces::PhosphorWorkspaces PhosphorConfig::PhosphorConfig)
add_test(NAME test_page_registry COMMAND test_page_registry)

# The animation event pages and Animations > Presets: the list of their ids,
# the registration and the QML agree. Compiled like the test above.
add_executable(test_animation_controller_pages
    pages/test_animation_controller_pages.cpp
    ${PZ_TEST_PAGE_KEYS_SOURCES}
)
target_link_libraries(test_animation_controller_pages PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
    PhosphorAnimation::PhosphorAnimation PhosphorControl::PhosphorControl PhosphorRules::PhosphorRules
    PhosphorWorkspaces::PhosphorWorkspaces PhosphorConfig::PhosphorConfig)
target_compile_definitions(test_animation_controller_pages PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_animation_controller_pages COMMAND test_animation_controller_pages)

# The decoration surface pages: the group of their ids, the constructor, the
# registration and the QML agree. Compiled like the test above.
add_executable(test_decoration_surface_pages
    pages/test_decoration_surface_pages.cpp
    ${PZ_TEST_PAGE_KEYS_SOURCES}
)
target_link_libraries(test_decoration_surface_pages PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
    PhosphorControl::PhosphorControl PhosphorRules::PhosphorRules
    PhosphorWorkspaces::PhosphorWorkspaces PhosphorConfig::PhosphorConfig)
target_compile_definitions(test_decoration_surface_pages PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_decoration_surface_pages COMMAND test_decoration_surface_pages)

# Every edit signal of Settings reaches the dirty tracking of
# SettingsSession, the HostSettings keys included. The helper lives in the
# settings executable, so the test compiles it.
add_executable(test_settings_edits test_settings_edits.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/settingsedits.cpp)
target_link_libraries(test_settings_edits PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_settings_edits COMMAND test_settings_edits)

# The Rendering section of the General page: the GPU picker rows and the
# startup snapshots, over HostSettings.
add_executable(test_host_rendering pages/test_host_rendering.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/hostrendering.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/utils/gpudevicelist.cpp)
target_link_libraries(test_host_rendering PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_host_rendering COMMAND test_host_rendering)

# TriggerUtils lives in the plasmazones-settings executable, so the two
# behavior-controller suites below link it from this OBJECT library rather
# than each compiling it.
add_library(pz_test_trigger_utils OBJECT
    ${PROJECT_SOURCE_DIR}/settings/src/utils/triggerutils.cpp
)
target_link_libraries(pz_test_trigger_utils PUBLIC Qt6::Core plasmazones_core)

# Round-trip guard for the AlwaysActive sentinel handling shared by
# TriggerUtils and SnappingTriggers (#249). Pins the cap-aware
# merge that prevents the sentinel from being silently truncated when the
# user already holds MAX activation triggers - without this, the
# always-active toggle would quietly fail. Compiles the controller source
# directly because it lives in the plasmazones-settings executable rather than
# plasmazones_core, and links triggerutils from pz_test_trigger_utils.
add_executable(test_snapping_triggers
    pages/test_snapping_triggers.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/snappingtriggers.cpp
)
target_link_libraries(test_snapping_triggers PRIVATE pz_test_trigger_utils Qt6::Test Qt6::Core
    plasmazones_core)
add_test(NAME test_snapping_triggers COMMAND test_snapping_triggers)

# The scrolling twin, same compile-the-sources-directly reason as above.
add_executable(test_scrolling_triggers
    pages/test_scrolling_triggers.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/scrollingtriggers.cpp
)
target_link_libraries(test_scrolling_triggers PRIVATE pz_test_trigger_utils Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_scrolling_triggers COMMAND test_scrolling_triggers)

# The pages whose settings are data: each a ConfigPage over the Settings value
# source, bound to its page data. Each page test compiles the sources of a
# ConfigPage and of the page data, for the same reason as above.
set(_pz_config_page_srcs
    ${PROJECT_SOURCE_DIR}/settings/src/pages/choiceoptions.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/configpage.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/fontstyles.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/pagedata.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/scrollingconstants.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/animationconstants.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/settingsvaluesource.cpp
)
foreach(_pz_page_test test_editor_config_page test_scrolling_tabs_config_page test_snapping_behavior_config_pages
                     test_scrolling_window_config_pages test_tiling_window_config_pages
                     test_zone_selector_config_pages test_scrolling_columns_config_page
                     test_tiling_algorithm_config_page test_window_appearance_config_page
                     test_overlays_appearance_config_page test_shader_domain_config_pages
                     test_workspaces_config_pages test_animations_general_config_page
                     test_virtual_screens_config_page test_overview_config_page
                     test_general_config_page
                     test_animations_windows_config_page)
    add_executable(${_pz_page_test} pages/${_pz_page_test}.cpp ${_pz_config_page_srcs})
    target_link_libraries(${_pz_page_test} PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml plasmazones_core
        PhosphorControl::PhosphorControl)
    target_compile_definitions(${_pz_page_test} PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
    add_test(NAME ${_pz_page_test} COMMAND ${_pz_page_test})
endforeach()
# The selector pages are per-monitor: their test also covers the scope and
# overrides parts.
target_sources(test_zone_selector_config_pages PRIVATE
    ${PROJECT_SOURCE_DIR}/settings/src/pages/monitorscope.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/perscreenoverrides.cpp
)
target_sources(test_tiling_window_config_pages PRIVATE
    ${PROJECT_SOURCE_DIR}/settings/src/pages/perscreenoverrides.cpp
)
target_sources(test_virtual_screens_config_page PRIVATE
    ${PROJECT_SOURCE_DIR}/settings/src/pages/virtualscreenstaging.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/utils/virtualscreenutils.cpp
)
target_link_libraries(test_virtual_screens_config_page PRIVATE Qt6::DBus)
target_sources(test_workspaces_config_pages PRIVATE
    ${PROJECT_SOURCE_DIR}/settings/src/pages/namedworkspaces.cpp
)
foreach(_pz_page_test test_scrolling_columns_config_page test_tiling_algorithm_config_page)
    target_sources(${_pz_page_test} PRIVATE ${PROJECT_SOURCE_DIR}/settings/src/pages/perscreenoverrides.cpp)
endforeach()

# Pure string helpers behind AlgorithmService::createNewAlgorithm. Compiled
# directly because they live in the plasmazones-settings executable rather than
# plasmazones_core. Split by surface: the template splice / metadata rewrite
# here, the shapes it refuses in _rejects, the blank scaffold next door, and the
# copy-suffix naming in _copy_suffix. They share no fixture beyond a copyright line.
#
# All four targets link algorithmscaffold.cpp, which reads AutotileConstants.h's
# ScriptedDefaultMaxWindows and DefaultSplitRatio so a generated algorithm
# matches the engine's own fallbacks - header-only constants, no .so coupling
# beyond the include path. Linking PhosphorTiles rather than hand-listing paths
# lets its interface carry the transitive PhosphorLayoutApi include it needs.
add_library(pz_test_algorithm_scaffold OBJECT
    ${PROJECT_SOURCE_DIR}/settings/src/services/algorithmscaffold.cpp)
target_link_libraries(pz_test_algorithm_scaffold PUBLIC Qt6::Core PhosphorTiles::PhosphorTiles)

add_executable(test_algorithm_scaffold
    services/test_algorithm_scaffold.cpp
)
target_link_libraries(test_algorithm_scaffold PRIVATE Qt6::Test Qt6::Core PhosphorTiles::PhosphorTiles
    pz_test_algorithm_scaffold)
target_compile_definitions(test_algorithm_scaffold PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_algorithm_scaffold COMMAND test_algorithm_scaffold)

# The one AlgorithmService surface that feeds the scaffold's
# already-sanitized-caller contract from the translation catalog: the duplicate
# name suffix. Drives the real service against a real loader + registry over an
# isolated XDG root, so it needs the service and scaffold TUs (both live in the
# plasmazones-settings executable) plus PhosphorTiles for the Luau loader.
add_executable(test_algorithm_copy_suffix
    services/test_algorithm_copy_suffix.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/algorithmservice.cpp
)
target_link_libraries(test_algorithm_copy_suffix PRIVATE Qt6::Test Qt6::Core plasmazones_core
    PhosphorTiles::PhosphorTiles pz_test_algorithm_scaffold)
add_test(NAME test_algorithm_copy_suffix COMMAND test_algorithm_copy_suffix)

add_executable(test_algorithm_scaffold_rejects
    services/test_algorithm_scaffold_rejects.cpp
)
target_link_libraries(test_algorithm_scaffold_rejects PRIVATE Qt6::Test Qt6::Core PhosphorTiles::PhosphorTiles
    pz_test_algorithm_scaffold)
add_test(NAME test_algorithm_scaffold_rejects COMMAND test_algorithm_scaffold_rejects)

add_executable(test_algorithm_blank_scaffold
    services/test_algorithm_blank_scaffold.cpp
)
target_link_libraries(test_algorithm_blank_scaffold PRIVATE Qt6::Test Qt6::Core PhosphorTiles::PhosphorTiles
    pz_test_algorithm_scaffold)
add_test(NAME test_algorithm_blank_scaffold COMMAND test_algorithm_blank_scaffold)

# clampName is header-only in libs/plasmazones-core/src/core/types/constants.h, so there is no source
# to compile in beyond the test itself. plasmazones_core supplies LayoutAdaptor
# (plasmazones/src/dbus/layoutadaptor/layoutadaptor.cpp), whose duplicateLayout clamp the
# test drives, and carries the include chain constants.h pulls (PhosphorEngine,
# PhosphorLayoutApi, PhosphorZones). PhosphorZones is named for the
# LayoutRegistry and Layout symbols the duplicate cases construct — duplicateNameSuffix() alone would need
# no link, being inline in the header. Qt6::DBus is LayoutAdaptor's own base
# class (QDBusAbstractAdaptor); the test calls the slot directly, never a bus.
add_executable(test_layoutadaptor_nameclamp
    test_layoutadaptor_nameclamp.cpp
)
target_link_libraries(test_layoutadaptor_nameclamp PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core
    PhosphorZones::PhosphorZones)
add_test(NAME test_layoutadaptor_nameclamp COMMAND test_layoutadaptor_nameclamp)

add_executable(test_algorithm_tuning
    pages/test_algorithm_tuning.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/algorithmtuning.cpp
)
target_link_libraries(test_algorithm_tuning PRIVATE Qt6::Test Qt6::Core plasmazones_core
    PhosphorRules::PhosphorRules)
target_compile_definitions(test_algorithm_tuning PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_algorithm_tuning COMMAND test_algorithm_tuning)

# The shader-set store and the files it reads and installs, which the
# animations, decoration and overlays page controllers all construct. Built
# once (see pz_test_fake_screens at the top of this file); every test that
# links one of those controllers links this too.
add_library(pz_test_shader_sets OBJECT
    ${PROJECT_SOURCE_DIR}/settings/src/stores/shadersetstore.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/utils/animationfileutils.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/shaderpackinstaller.cpp
)
target_link_libraries(pz_test_shader_sets PUBLIC Qt6::Core plasmazones_core)

# Animations-controller sources shared by the animations test executables
# below (page controller, preview controller, QML contracts, profile-store sync,
# motion sets, presets, shader overrides and writes, suppression mirror, stale
# params). One library so a new controller source file cannot silently miss one
# of them; each links it together with pz_test_shader_sets.
add_library(pz_test_animations_ctrl OBJECT
    ${PROJECT_SOURCE_DIR}/settings/src/pages/animationspagecontroller.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/animationpreviewcontroller.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/animationspagecontroller_shaders.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/animationspagecontroller_overrides.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/animationspagecontroller_groupwrites.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/animationspagecontroller_paths.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/stores/animationpresetlibrary.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/motionsetdomain.cpp
)
target_link_libraries(pz_test_animations_ctrl
    PUBLIC
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
        plasmazones_mesh_sim  # AnimationPreviewController's wobble lattice
)

# Phase 0 of the animation-settings UI rework: AnimationsPageController
# round-trips per-event override files in `<userProfilesDir>/<path>.json`,
# walks the ProfilePaths inheritance chain for resolvedProfile(), and
# surfaces the built-in taxonomy as section-grouped lists for the QML
# drilldown. Links the controller sources through pz_test_animations_ctrl
# (they live in the plasmazones-settings executable, not plasmazones_core).
# No animationpagescope.cpp and no P_SOURCE_DIR: the slots that needed either
# moved to test_animations_qml_contracts.
add_executable(test_animations_page_controller
    pages/test_animations_page_controller.cpp
)
target_link_libraries(test_animations_page_controller PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_link_libraries(test_animations_page_controller
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_animations_page_controller COMMAND test_animations_page_controller)

# AnimationPreviewController's per-frame drive (driveFrameClock) against a
# real PhosphorRendering::ShaderEffect item, off-window: the iTimeDelta cap,
# the 0-first iFrame counter, and its resets on configure and item change.
add_executable(test_animation_preview_controller
    pages/test_animation_preview_controller.cpp
)
target_link_libraries(test_animation_preview_controller PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_link_libraries(test_animation_preview_controller
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        PhosphorRendering::PhosphorRendering
        plasmazones_core
)
add_test(NAME test_animation_preview_controller COMMAND test_animation_preview_controller)

# The stock-animation suppression mirror, split out of the sibling above
# when it crossed the 1150-line hard ceiling.
add_executable(test_animations_suppression_mirror
    pages/test_animations_suppression_mirror.cpp
)
target_link_libraries(test_animations_suppression_mirror PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_link_libraries(test_animations_suppression_mirror
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_animations_suppression_mirror COMMAND test_animations_suppression_mirror)

# Companion test executable: the contracts between the animations QML and its
# controller, pinned by parsing the QML source. Separate from the sibling
# because these are the only animations slots that need P_SOURCE_DIR to read
# the source tree.
add_executable(test_animations_qml_contracts
    pages/test_animations_qml_contracts.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/animationpagescope.cpp
)
target_link_libraries(test_animations_qml_contracts PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_compile_definitions(test_animations_qml_contracts
    PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
)
target_link_libraries(test_animations_qml_contracts
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_animations_qml_contracts COMMAND test_animations_qml_contracts)

# Companion test executable: how inheritance resolution stays honest against
# the debounced-watcher-fed PhosphorProfileRegistry. Split out of
# test_animations_page_controller.cpp.
# No animationpagescope.cpp: nothing in these slots or in pz_test_animations_ctrl
# references AnimationPageScope. Only test_animations_qml_contracts needs it.
add_executable(test_animations_profile_store_sync
    pages/test_animations_profile_store_sync.cpp
)
target_link_libraries(test_animations_profile_store_sync PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_link_libraries(test_animations_profile_store_sync
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_animations_profile_store_sync COMMAND test_animations_profile_store_sync)

# Companion test executable: the group-write API an event card applies across
# its whole write-path group (the per-field merge, the per-field clear, the
# divergence measure, the shader-leg group queries). These rules lived as JS
# loops in AnimationEventCard.qml until they moved to the controller, where they
# can be driven directly instead of scraped out of the QML source.
add_executable(test_animations_group_writes
    pages/test_animations_group_writes.cpp
)
target_link_libraries(test_animations_group_writes PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_link_libraries(test_animations_group_writes
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_animations_group_writes COMMAND test_animations_group_writes)

add_executable(test_animations_group_write_bounds
    pages/test_animations_group_write_bounds.cpp
)
target_link_libraries(test_animations_group_write_bounds PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_link_libraries(test_animations_group_write_bounds
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_animations_group_write_bounds COMMAND test_animations_group_write_bounds)

# Companion test executable: motion-set + pending-changes coverage.
add_executable(test_animations_motion_sets
    pages/test_animations_motion_sets.cpp
)
target_link_libraries(test_animations_motion_sets PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_link_libraries(test_animations_motion_sets
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
)
# The shader-half round-trip tests use AnimationsControllerFixture, whose
# PopulatedControllerFixture::dataDir() names the bundled pack tree.
target_compile_definitions(test_animations_motion_sets PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_animations_motion_sets COMMAND test_animations_motion_sets)

# Companion test executable: the user-preset library (AnimationPresetLibrary).
# Split from test_animations_motion_sets because presets and sets are separate
# sub-services of the controller.
add_executable(test_animations_presets
    pages/test_animations_presets.cpp
)
target_link_libraries(test_animations_presets PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_link_libraries(test_animations_presets
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_animations_presets COMMAND test_animations_presets)

# Companion test executable: shader-override end-to-end coverage.
add_executable(test_animations_shader_overrides
    pages/test_animations_shader_overrides.cpp
)
target_link_libraries(test_animations_shader_overrides PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_link_libraries(test_animations_shader_overrides
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
)
target_compile_definitions(test_animations_shader_overrides PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_animations_shader_overrides COMMAND test_animations_shader_overrides)

# Params-only shader writer + the group readers that answer what a path owns.
# Its own suite rather than part of test_animations_shader_overrides, because
# this is a coherent slice (pack-versus-parameters) on its own.
add_executable(test_animations_shader_param_writes
    pages/test_animations_shader_param_writes.cpp
)
target_link_libraries(test_animations_shader_param_writes PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_link_libraries(test_animations_shader_param_writes
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
)
target_compile_definitions(test_animations_shader_param_writes PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_animations_shader_param_writes COMMAND test_animations_shader_param_writes)

# The orphaned-parameter surface. Its own TU rather than more slots in the
# param-writes file above: every slot here needs the POPULATED registry (the
# predicate refuses to judge without one), which is a different fixture from
# the one that file is built around.
add_executable(test_animations_stale_params
    pages/test_animations_stale_params.cpp
)
target_link_libraries(test_animations_stale_params PRIVATE pz_test_animations_ctrl pz_test_shader_sets)
target_link_libraries(test_animations_stale_params
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
        PhosphorAudio::PhosphorAudio  # AnimationPreviewController's CAVA provider
        PhosphorControl::PhosphorControl
        plasmazones_core
)
target_compile_definitions(test_animations_stale_params PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_animations_stale_params COMMAND test_animations_stale_params)

# Decoration page (per-surface DecorationProfileTree editor): reader /
# mutator coverage for DecorationPageController — chain resolution,
# override engage/clear, per-pack parameter merge/prune, subtree ops and
# profilesChanged reload propagation. Compiles the controller sources
# directly (they live in the plasmazones-settings executable, not
# plasmazones_core); the split _paths / _browser / _sets TUs carry
# parentChain(), the shader-browser bridge and the set-store wiring.
#
# The two preview controllers, each also tested on its own below
# (test_decorationpreviewcontroller, test_pointer_qml_contracts).
add_library(pz_test_decoration_preview OBJECT
    ${PROJECT_SOURCE_DIR}/settings/src/pages/decorationpreviewcontroller.cpp)
target_link_libraries(pz_test_decoration_preview
    PUBLIC
        Qt6::Core
        Qt6::Gui
        PhosphorSurface::PhosphorSurface
        PhosphorAudio::PhosphorAudio  # its CAVA provider
        PhosphorShaders::PhosphorShaders  # its wallpaperPath / loadWallpaperImage calls
        plasmazones_core
)
add_library(pz_test_pointer_preview OBJECT
    ${PROJECT_SOURCE_DIR}/settings/src/pages/pointerpreviewcontroller.cpp)
target_link_libraries(pz_test_pointer_preview
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        PhosphorPointer::PhosphorPointer
        PhosphorRendering::PhosphorRendering
        PhosphorShaders::PhosphorShaders
        plasmazones_core
)

# The decoration page controller, shared by test_decorationpagecontroller,
# test_decoration_sets and test_decoration_sets_validation below, so a new
# controller TU can't silently miss one of the three. Each of them also links
# pz_test_shader_sets and both preview libraries above: the page controller
# constructs a decoration preview controller in its ctor, and a pointer one
# since the pointer became another decoration surface, so omitting either is
# a link error in each of the three, not a silent degradation.
add_library(pz_test_decoration_ctrl OBJECT
    ${PROJECT_SOURCE_DIR}/settings/src/pages/decorationpagecontroller.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/decorationpagecontroller_paths.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/decorationpagecontroller_browser.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/decorationpagecontroller_sets.cpp
)
target_link_libraries(pz_test_decoration_ctrl
    PUBLIC
        Qt6::Core
        Qt6::Gui
        PhosphorSurface::PhosphorSurface
        PhosphorPointer::PhosphorPointer  # the controller serves the pointer surface too
        PhosphorAudio::PhosphorAudio
        PhosphorShaders::PhosphorShaders
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_executable(test_decorationpagecontroller
    pages/test_decorationpagecontroller.cpp
)
target_link_libraries(test_decorationpagecontroller PRIVATE pz_test_decoration_ctrl pz_test_decoration_preview
                                                            pz_test_pointer_preview pz_test_shader_sets)
target_link_libraries(test_decorationpagecontroller
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorSurface::PhosphorSurface
        PhosphorPointer::PhosphorPointer  # the controller serves the pointer surface too
        PhosphorAudio::PhosphorAudio  # DecorationPreviewController's CAVA provider
        PhosphorShaders::PhosphorShaders  # its wallpaperPath / loadWallpaperImage calls
        PhosphorControl::PhosphorControl
        plasmazones_core
)
# P_SOURCE_DIR: the previewKind slot pins the controller's route token against
# the QML that compares literally against it. The QML side falls back to the
# zone pane when the token does not match, so a drift is silent otherwise.
target_compile_definitions(test_decorationpagecontroller PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_decorationpagecontroller COMMAND test_decorationpagecontroller)

# The overlays page controller, shared by test_overlays_page_controller,
# test_overlays_qml_contracts and test_overlays_sets below, so a new
# controller TU can't silently miss one of the three. Each of them also links
# pz_test_shader_sets: the ctor builds the set store, and installShaderPack
# forwards into the shared installer, so omitting it is a link error, not a
# silent degradation, even though the suites do not exercise the installer.
add_library(pz_test_overlays_ctrl OBJECT
    ${PROJECT_SOURCE_DIR}/settings/src/pages/overlayspagecontroller.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/overlayspagecontroller_sets.cpp
)
target_link_libraries(pz_test_overlays_ctrl
    PUBLIC
        Qt6::Core
        Qt6::Gui
        PhosphorShaders::PhosphorShaders  # ShaderRegistry base the ctor connects to
        PhosphorAudio::PhosphorAudio  # shaderpreviewcontroller.h -> ishaderpreviewbackend.h include chain
        PhosphorControl::PhosphorControl
        plasmazones_core
)

add_executable(test_overlays_page_controller
    pages/test_overlays_page_controller.cpp
)
target_link_libraries(test_overlays_page_controller PRIVATE pz_test_overlays_ctrl pz_test_shader_sets)
target_link_libraries(test_overlays_page_controller
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        # Named, not left to the coincidental link: two slots build a real
        # LayoutRegistry (with the RuleStore its ctor needs) because a null
        # registry makes every label identical and the sort vacuous.
        PhosphorZones::PhosphorZones
        PhosphorRules::PhosphorRules
        PhosphorShaders::PhosphorShaders  # ShaderRegistry base the ctor connects to
        PhosphorAudio::PhosphorAudio  # shaderpreviewcontroller.h -> ishaderpreviewbackend.h include chain
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_overlays_page_controller COMMAND test_overlays_page_controller)

# Contracts between the Appearance -> Overlays QML and its controller, pinned
# by parsing the QML source. Needs P_SOURCE_DIR to read the source tree, which
# is what keeps it out of the controller suite above.
add_executable(test_overlays_qml_contracts
    pages/test_overlays_qml_contracts.cpp
)
target_link_libraries(test_overlays_qml_contracts PRIVATE pz_test_overlays_ctrl pz_test_shader_sets)
target_compile_definitions(test_overlays_qml_contracts PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
target_link_libraries(test_overlays_qml_contracts
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorShaders::PhosphorShaders
        PhosphorAudio::PhosphorAudio
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_overlays_qml_contracts COMMAND test_overlays_qml_contracts)

# Overlay sets — the domain closures over the shared ShaderSetStore. Needs a
# real LayoutRegistry (and so PhosphorRules, which its ctor takes a store from)
# because the layout-applicability rule is the whole point of the suite.
add_executable(test_overlays_sets
    pages/test_overlays_sets.cpp
)
target_link_libraries(test_overlays_sets PRIVATE pz_test_overlays_ctrl pz_test_shader_sets)
target_link_libraries(test_overlays_sets
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorShaders::PhosphorShaders
        PhosphorAudio::PhosphorAudio
        PhosphorControl::PhosphorControl
        PhosphorRules::PhosphorRules
        plasmazones_core
)
add_test(NAME test_overlays_sets COMMAND test_overlays_sets)

# Data surface behind the settings app's live decoration preview: chain
# composition, the extended-FBO padding request, and the degraded paths a
# browsing user can reach (unknown pack, no registry). Links only the preview
# controller — it has no page-controller dependency.
add_executable(test_decorationpreviewcontroller
    pages/test_decorationpreviewcontroller.cpp
)
target_link_libraries(test_decorationpreviewcontroller PRIVATE pz_test_decoration_preview)
target_link_libraries(test_decorationpreviewcontroller
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorSurface::PhosphorSurface
        PhosphorAudio::PhosphorAudio
        PhosphorShaders::PhosphorShaders  # its wallpaperPath / loadWallpaperImage calls
        plasmazones_core
)
# P_SOURCE_DIR: the QML-contract slot scrapes the decoration preview QML for
# `previewController.*` names and checks each against the controller's
# metaobject. The animations route has the same guard for its `bridge.*`
# surface, but it only ever instantiates AnimationsPageController, so it cannot
# speak for this route's controllers.
target_compile_definitions(test_decorationpreviewcontroller PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_decorationpreviewcontroller COMMAND test_decorationpreviewcontroller)

# The pointer route's counterpart to the guard above. The decoration sweep
# deliberately excludes the pointer preview QML (its previewController is a
# PointerPreviewController, a different class), so without this the pointer
# preview's QML calls would go unchecked — the exact gap that sweep exists to
# close.
add_executable(test_pointer_qml_contracts
    pages/test_pointer_qml_contracts.cpp
)
target_link_libraries(test_pointer_qml_contracts PRIVATE pz_test_pointer_preview)
target_link_libraries(test_pointer_qml_contracts
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        PhosphorPointer::PhosphorPointer
        PhosphorRendering::PhosphorRendering
        PhosphorShaders::PhosphorShaders
        plasmazones_core
)
target_include_directories(test_pointer_qml_contracts PRIVATE ${PROJECT_SOURCE_DIR}/settings/src)
target_compile_definitions(test_pointer_qml_contracts PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_pointer_qml_contracts COMMAND test_pointer_qml_contracts)

# Companion test executable: decoration-set CRUD over the shared
# ShaderSetStore (save / list / apply / remove / update / export / import,
# the active-flag containment semantics, and the format-version gate). Mirrors
# the motion side's test_animations_motion_sets.
add_executable(test_decoration_sets
    stores/test_decoration_sets.cpp
)
target_link_libraries(test_decoration_sets PRIVATE pz_test_decoration_ctrl pz_test_decoration_preview
                                                   pz_test_pointer_preview pz_test_shader_sets)
target_link_libraries(test_decoration_sets
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorSurface::PhosphorSurface
        PhosphorPointer::PhosphorPointer  # the controller serves the pointer surface too
        PhosphorAudio::PhosphorAudio  # DecorationPreviewController's CAVA provider
        PhosphorShaders::PhosphorShaders  # its wallpaperPath / loadWallpaperImage calls
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_decoration_sets COMMAND test_decoration_sets)

# The refusal half of the decoration-set suite. It shares the sandbox guard and
# the payload builders in helpers/DecorationSetHelpers.h with the round-trip
# half.
add_executable(test_decoration_sets_validation
    stores/test_decoration_sets_validation.cpp
)
target_link_libraries(test_decoration_sets_validation PRIVATE pz_test_decoration_ctrl pz_test_decoration_preview
                                                              pz_test_pointer_preview pz_test_shader_sets)
target_link_libraries(test_decoration_sets_validation
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorSurface::PhosphorSurface
        PhosphorPointer::PhosphorPointer  # the controller serves the pointer surface too
        PhosphorAudio::PhosphorAudio  # DecorationPreviewController's CAVA provider
        PhosphorShaders::PhosphorShaders  # its wallpaperPath / loadWallpaperImage calls
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_decoration_sets_validation COMMAND test_decoration_sets_validation)

# The WRITE half of the shader-preset feature: ShaderPresetBridge, the
# `presetBridge` every pack editor binds. The library half (parse, resolve,
# loader, store) is covered by phosphor-shaders' own test_shaderpresets. Compiles
# the bridge source directly rather than pulling in the settings app, so no
# controller is constructed. plasmazones_core still comes in, for PhosphorI18n and
# the logging categories the bridge uses; the test never builds a config store.
add_executable(test_shaderpresetbridge
    stores/test_shaderpresetbridge.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/stores/shaderpresetbridge.cpp
)
target_link_libraries(test_shaderpresetbridge
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorShaders::PhosphorShaders
        plasmazones_core
)
# P_SOURCE_DIR for the presetBridge QML-reachability guard, which scrapes the
# settings QML tree the way the decoration preview's previewController guard
# scrapes its own.
target_compile_definitions(test_shaderpresetbridge PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_shaderpresetbridge COMMAND test_shaderpresetbridge)

# Settings profiles: the ProfileStore delta / inheritance-resolution engine
# behind ProfilePageController::bridge. Driven with stub config closures, so it
# links only the store itself (no PhosphorConfig::Store needed).
add_executable(test_profilestore
    stores/test_profilestore.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/stores/profilestore.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/stores/profilestore_diff.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/stores/profilestore_revert.cpp
)
target_link_libraries(test_profilestore
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        plasmazones_core
        PhosphorRules::PhosphorRules
)
add_test(NAME test_profilestore COMMAND test_profilestore)

# Rules page (Phase 4 of the window-rule refactor): RuleModel
# derives SectionRole / summaries from a rule's shape; RuleController
# stages CRUD by UUID and builds the monitor overview. Compiles the model /
# controller sources directly (they live in the plasmazones-settings
# executable, not plasmazones_core). The two libraries are declared ONCE here
# and shared by every rules-page test target below, so a TU added to the
# controller's multi-file class definition cannot be forgotten in one copy.
# A controller test links both: the controller is built on the model.
add_library(pz_test_rule_model OBJECT
    ${PROJECT_SOURCE_DIR}/settings/src/rules/rulemodel.cpp
    # Label tables + summaries, split from rulemodel.cpp for file-size; the
    # match-side labels split again into rulemodel_matchlabels.cpp.
    ${PROJECT_SOURCE_DIR}/settings/src/rules/rulemodel_labels.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/rules/rulemodel_matchlabels.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/rules/rulemodel_fieldtables.cpp
    # rulemodel's action summary shares its boolean polarity phrasing with
    # the editor via RuleAuthoring::boolActionStateLabel.
    ${PROJECT_SOURCE_DIR}/settings/src/rules/ruleauthoring.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/rules/ruleauthoring_actiondescriptions.cpp
    # Per-param labels, hints, schema, and defaultPayloadFor, split from
    # ruleauthoring_actions.cpp for file-size.
    ${PROJECT_SOURCE_DIR}/settings/src/rules/ruleauthoring_actionparams.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/rules/ruleauthoring_actions.cpp
)
target_link_libraries(pz_test_rule_model PUBLIC Qt6::Core PhosphorRules::PhosphorRules plasmazones_core)
add_library(pz_test_rule_controller OBJECT
    ${PROJECT_SOURCE_DIR}/settings/src/rules/rulecontroller.cpp
    # Read-only / projection methods (sections, rulesSnapshot, monitorOverview,
    # author surfaces, validation). The controller's class definition spans
    # this TU and rulecontroller.cpp.
    ${PROJECT_SOURCE_DIR}/settings/src/rules/rulecontroller_views.cpp
    # Label-lookup setters + wiring-completion gate. The controller's class
    # definition spans this TU and rulecontroller.cpp.
    ${PROJECT_SOURCE_DIR}/settings/src/rules/rulecontroller_lookups.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/rules/rulecontroller_baseline.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/rules/ruletemplates.cpp
)
target_link_libraries(pz_test_rule_controller
    PUBLIC
        Qt6::Core
        Qt6::DBus
        PhosphorRules::PhosphorRules
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_executable(test_rule_model
    rules/test_rule_model.cpp
)
target_link_libraries(test_rule_model PRIVATE pz_test_rule_model)
target_link_libraries(test_rule_model
    PRIVATE
        Qt6::Test
        Qt6::Core
        PhosphorRules::PhosphorRules
        plasmazones_core
)
add_test(NAME test_rule_model COMMAND test_rule_model)

add_executable(test_rule_controller
    rules/test_rule_controller.cpp
)
target_link_libraries(test_rule_controller PRIVATE pz_test_rule_controller pz_test_rule_model)
target_link_libraries(test_rule_controller
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::DBus
        PhosphorRules::PhosphorRules
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_rule_controller COMMAND test_rule_controller)

# The label functions behind the rule list's summaries.
add_executable(test_rule_lookups
    rules/test_rule_lookups.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/rules/rulelookups.cpp
)
target_link_libraries(test_rule_lookups PRIVATE Qt6::Test Qt6::Core PhosphorRules::PhosphorRules plasmazones_core)
add_test(NAME test_rule_lookups COMMAND test_rule_lookups)

# The last pages read app-wide slices and helpers as parts, and no QML file
# reads the settingsController context property.
add_executable(test_page_slices
    pages/test_page_slices.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/shortcutrecorder.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/namedworkspaces.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/appstate.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/settingstransfer.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/whatsnewhistory.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/pageregistry.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/externaleditscope.cpp
    ${PZ_TEST_PAGE_KEYS_SOURCES}
)
target_link_libraries(test_page_slices PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::DBus plasmazones_core
    PhosphorFsLoader::PhosphorFsLoader PhosphorShortcuts::PhosphorShortcuts PhosphorRules::PhosphorRules
    PhosphorControl::PhosphorControl PhosphorWorkspaces::PhosphorWorkspaces PhosphorConfig::PhosphorConfig)
target_compile_definitions(test_page_slices PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_page_slices COMMAND test_page_slices)

# PlacementOrder, the staged priority order of one placement mode.
add_executable(test_placement_order
    pages/test_placement_order.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/placementorder.cpp
)
target_link_libraries(test_placement_order PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_placement_order COMMAND test_placement_order)

# LayoutStore and what links with it: the KZones importer and the rule
# authoring labels that its ActiveLayout match options use.
set(PZ_TEST_LAYOUT_STORE_SOURCES
    ${PROJECT_SOURCE_DIR}/settings/src/services/layoutstore.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/utils/kzonesimporter.cpp
)
set(PZ_TEST_LAYOUT_STORE_LIBS Qt6::Test Qt6::Core Qt6::Gui Qt6::DBus plasmazones_core PhosphorZones::PhosphorZones
    PhosphorTiles::PhosphorTiles PhosphorRules::PhosphorRules pz_test_rule_model)

# ScreenAssignments owns the screen states and stages assignments. It reads
# the desktops from SettingsCatalog, which reads LayoutStore.
set(PZ_TEST_SCREEN_ASSIGNMENTS_SOURCES
    ${PROJECT_SOURCE_DIR}/settings/src/pages/screenassignments.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/settingscatalog.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/screenstatescache.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/stagingservice.cpp
    ${PZ_TEST_LAYOUT_STORE_SOURCES}
)
target_sources(test_overview_config_page PRIVATE ${PZ_TEST_SCREEN_ASSIGNMENTS_SOURCES})
target_link_libraries(test_overview_config_page PRIVATE ${PZ_TEST_LAYOUT_STORE_LIBS})

# The library pages and the layout context menu read the layout library as
# parts: LayoutLibrary, AlgorithmCatalog and the order of their mode. The
# parts read LayoutStore and AlgorithmService.
add_executable(test_layout_library_parts
    pages/test_layout_library_parts.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/layoutlibrary.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/algorithmcatalog.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/placementorder.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/algorithmservice.cpp
    # isLibraryPage, and what the page keys link with.
    ${PZ_TEST_PAGE_KEYS_SOURCES}
    ${PZ_TEST_LAYOUT_STORE_SOURCES}
)
target_link_libraries(test_layout_library_parts PRIVATE ${PZ_TEST_LAYOUT_STORE_LIBS} pz_test_algorithm_scaffold
    PhosphorControl::PhosphorControl PhosphorWorkspaces::PhosphorWorkspaces PhosphorConfig::PhosphorConfig)
target_compile_definitions(test_layout_library_parts PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_layout_library_parts COMMAND test_layout_library_parts)

# SettingsCatalog owns the virtual desktops and the activities: the state
# from the daemon's replies, and the order of its signals.
add_executable(test_settings_catalog
    pages/test_settings_catalog.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/settingscatalog.cpp
    ${PZ_TEST_LAYOUT_STORE_SOURCES}
)
target_link_libraries(test_settings_catalog PRIVATE ${PZ_TEST_LAYOUT_STORE_LIBS})
add_test(NAME test_settings_catalog COMMAND test_settings_catalog)

# SettingsSession owns the load, the save and the dirty tracking: what an
# edit marks, and what a load, a save, a factory reset and an external change
# do to the marks, over real services and no daemon.
add_executable(test_settings_session
    services/test_settings_session.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/settingssession.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/settingssession_pagestate.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/settingssession_pagereset.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/settingsedits.cpp
    ${PZ_TEST_PAGE_KEYS_SOURCES}
    ${PROJECT_SOURCE_DIR}/settings/src/services/pageregistry.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/externaleditscope.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/stagingservice.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/settingscatalog.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/namedworkspaces.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/placementorder.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/virtualscreenstaging.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/utils/virtualscreenutils.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/utils/screenhelper.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/utils/screenprovider.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/decorationpagescope.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/profilepagecontroller.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/stores/profilestore.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/stores/profilestore_diff.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/stores/profilestore_revert.cpp
    ${_pz_config_page_srcs}
    ${PZ_TEST_LAYOUT_STORE_SOURCES}
)
target_link_libraries(test_settings_session PRIVATE ${PZ_TEST_LAYOUT_STORE_LIBS} pz_test_animations_ctrl
    pz_test_shader_sets pz_test_rule_controller Qt6::Qml PhosphorControl::PhosphorControl
    PhosphorWorkspaces::PhosphorWorkspaces PhosphorConfig::PhosphorConfig)
add_test(NAME test_settings_session COMMAND test_settings_session)

# LayoutStore owns the layout list: its transitions, the sort, the
# ActiveLayout match options and a local load over a real registry.
add_executable(test_layout_store
    services/test_layout_store.cpp
    ${PZ_TEST_LAYOUT_STORE_SOURCES}
)
target_link_libraries(test_layout_store PRIVATE ${PZ_TEST_LAYOUT_STORE_LIBS})
add_test(NAME test_layout_store COMMAND test_layout_store)

# The Rules page reads its catalogs and helpers as the parts of RuleController.
add_executable(test_rules_page_parts
    pages/test_rules_page_parts.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/runningwindows.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/rules/rulepickeroptions.cpp
)
target_link_libraries(test_rules_page_parts PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
target_compile_definitions(test_rules_page_parts PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_rules_page_parts COMMAND test_rules_page_parts)

# The app-wide state (AppState and its slices), the FileUrl and WindowGeometry
# singletons, and the shell QML that reads them.
add_executable(test_app_state
    test_app_state.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/appstate.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/settingstransfer.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/whatsnewhistory.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/fileurl.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/windowgeometry.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/pageregistry.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/services/externaleditscope.cpp
    ${PZ_TEST_PAGE_KEYS_SOURCES}
)
target_link_libraries(test_app_state PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::DBus plasmazones_core
    PhosphorFsLoader::PhosphorFsLoader PhosphorRules::PhosphorRules PhosphorControl::PhosphorControl
    PhosphorWorkspaces::PhosphorWorkspaces PhosphorConfig::PhosphorConfig)
target_compile_definitions(test_app_state PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_app_state COMMAND test_app_state)

# SettingsTransfer, the whole-config export and import, against an isolated
# config home and no daemon.
add_executable(test_settings_transfer
    test_settings_transfer.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/settingstransfer.cpp
)
target_link_libraries(test_settings_transfer PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core
    PhosphorRules::PhosphorRules)
add_test(NAME test_settings_transfer COMMAND test_settings_transfer)

# The Profiles page: the dirty mark and Apply and Discard of the staged
# active profile, with the page and its staging controller registered as the
# app registers them, and the shared catalog part.
add_executable(test_profiles_page_staging
    pages/test_profiles_page_staging.cpp
    ${_pz_config_page_srcs}
    ${PROJECT_SOURCE_DIR}/settings/src/pages/profilepagecontroller.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/stores/profilestore.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/stores/profilestore_diff.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/stores/profilestore_revert.cpp
)
target_link_libraries(test_profiles_page_staging PRIVATE pz_test_rule_controller pz_test_rule_model)
target_link_libraries(test_profiles_page_staging
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::DBus
        PhosphorRules::PhosphorRules
        PhosphorControl::PhosphorControl
        plasmazones_core
)
target_compile_definitions(test_profiles_page_staging PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_profiles_page_staging COMMAND test_profiles_page_staging)

# Overview half of the controller suite (monitorOverview projections and the
# curve-label resolver bridge). Same libraries as test_rule_controller; the
# controller's class definition spans several TUs.
add_executable(test_rule_controller_overview
    rules/test_rule_controller_overview.cpp
)
target_link_libraries(test_rule_controller_overview PRIVATE pz_test_rule_controller pz_test_rule_model)
target_link_libraries(test_rule_controller_overview
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::DBus
        PhosphorRules::PhosphorRules
        PhosphorControl::PhosphorControl
        plasmazones_core
)
# rulesSnapshotFeedsEveryRuleRowRequiredProperty scrapes RuleRow.qml from the
# source tree to check the snapshot carries every property the row requires.
target_compile_definitions(test_rule_controller_overview PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_rule_controller_overview COMMAND test_rule_controller_overview)

# Vocabulary half of the controller suite (engine-mode picker tokens, input
# hints, templates, action domains, default payload seeding), split from
# test_rule_controller_overview for file-size.
add_executable(test_rule_controller_vocabulary
    rules/test_rule_controller_vocabulary.cpp
)
target_link_libraries(test_rule_controller_vocabulary PRIVATE pz_test_rule_controller pz_test_rule_model)
target_link_libraries(test_rule_controller_vocabulary
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::DBus
        PhosphorRules::PhosphorRules
        PhosphorControl::PhosphorControl
        plasmazones_core
)
add_test(NAME test_rule_controller_vocabulary COMMAND test_rule_controller_vocabulary)

# The option lists the rule editor's pickers are built from
# (rules/rulepickeroptions.cpp): the Zone condition's zones and the parsed
# running-windows rows.
add_executable(test_rule_picker_options
    rules/test_rule_picker_options.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/rules/rulepickeroptions.cpp
)
target_link_libraries(test_rule_picker_options
    PRIVATE
        Qt6::Test
        Qt6::Core
        plasmazones_core
)
add_test(NAME test_rule_picker_options COMMAND test_rule_picker_options)

# Decoration page→root scoping helpers (decorationpagescope.{h,cpp}): the pure
# dispatch/prefix/diff logic behind the composition root's per-page decoration
# Reset/Discard/dirty branches, compiled directly (it lives in the
# plasmazones-settings executable). Pure QString + DecorationProfileTree — no
# controller construction needed.
add_executable(test_decoration_page_scope
    pages/test_decoration_page_scope.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/decorationpagescope.cpp
)

target_link_libraries(test_decoration_page_scope
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorSurface::PhosphorSurface
)
add_test(NAME test_decoration_page_scope COMMAND test_decoration_page_scope)

# Animation page→event-root scoping — the same split, same rationale (pure
# QString + ShaderProfileTree, no controller construction). Pins the one
# include/exclude carve-out in the taxonomy (Window Motion vs Dragging), and
# that the condensed simple page scopes to its own cards rather than the whole
# tree.
add_executable(test_animation_page_scope
    pages/test_animation_page_scope.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/animationpagescope.cpp
)
target_link_libraries(test_animation_page_scope
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        PhosphorAnimation::PhosphorAnimation
)
add_test(NAME test_animation_page_scope COMMAND test_animation_page_scope)

# The settings app's cached getScreenStates answer: coalescing, request
# numbering, the failed-call arm and publish-on-difference. The helper has no
# D-Bus dependency, so the test drives it directly.
add_executable(test_screen_states_cache
    test_screen_states_cache.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pages/screenstatescache.h
    ${PROJECT_SOURCE_DIR}/settings/src/pages/screenstatescache.cpp
)
target_link_libraries(test_screen_states_cache
    PRIVATE
        Qt6::Test
        Qt6::Core
)
add_test(NAME test_screen_states_cache COMMAND test_screen_states_cache)

# The compiled catalogs of the parts of the settings app (settings/cmake/SettingsCatalogs.cmake),
# read from the build tree, where lrelease writes them.
if(TARGET plasmazones_settings_translations AND TARGET plasmazones_translations)
    add_executable(test_settings_catalogs test_settings_catalogs.cpp)
    target_compile_definitions(test_settings_catalogs PRIVATE "P_QM_DIR=\"${PROJECT_BINARY_DIR}\"")
    target_link_libraries(test_settings_catalogs PRIVATE Qt6::Test Qt6::Core)
    add_dependencies(test_settings_catalogs plasmazones_settings_translations plasmazones_translations)
    add_test(NAME test_settings_catalogs COMMAND test_settings_catalogs)
endif()

# What the global search finds and where it lands, seeded as main.cpp seeds it.
# The labels come from the metadata of the modules, which the module object
# libraries of the app build in as resources.
add_executable(test_search_index test_search_index.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/pageadapter.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/app/modulelabels.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/search/searchcatalog.cpp)
target_include_directories(test_search_index PRIVATE ${PROJECT_SOURCE_DIR}/settings/src)
target_link_libraries(test_search_index PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorControl::PhosphorControl)
foreach(_pz_module IN LISTS PLASMAZONES_SETTINGS_MODULES)
    target_link_libraries(test_search_index PRIVATE plasmazones_settings_module_${_pz_module})
endforeach()
add_test(NAME test_search_index COMMAND test_search_index)

# Search-catalog advanced-only flags vs the QML that declares the tier. Reads
# both trees as TEXT (no Qt Quick engine, no page construction), so it needs
# only the source dir — see the file comment for why the flag has to be
# mirrored at all.
add_executable(test_search_catalog_tiers
    test_search_catalog_tiers.cpp
)
target_compile_definitions(test_search_catalog_tiers PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
target_link_libraries(test_search_catalog_tiers
    PRIVATE
        Qt6::Test
        Qt6::Core
)
add_test(NAME test_search_catalog_tiers COMMAND test_search_catalog_tiers)

# decorationpagecontroller_sets.cpp carries the same GCC-only LTO
# suppression it gets in ../CMakeLists.txt (see the full
# rationale there): source-file properties are directory-scoped, so the
# settings app's suppression does not reach pz_test_decoration_ctrl, which
# compiles it here, and a Release+LTO build would re-emit the GCC 16
# std::optional maybe-uninitialized false positive from the test build.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(${PROJECT_SOURCE_DIR}/settings/src/pages/decorationpagecontroller_sets.cpp PROPERTIES
        COMPILE_OPTIONS "-fno-lto;-Wno-maybe-uninitialized")
endif()

# The combo boxes that replace the popup of the desktop style, loaded from the
# source tree under that style. The test skips itself when the style is not
# installed.
find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Qml Quick QuickControls2)
add_executable(test_combo_popup_delegates components/test_combo_popup_delegates.cpp)
target_link_libraries(test_combo_popup_delegates PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick
    Qt6::QuickControls2)
target_compile_definitions(test_combo_popup_delegates PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_combo_popup_delegates COMMAND test_combo_popup_delegates)

# The menus with rows from an Instantiator (FilterMenuButton, LayoutContextMenu),
# from the source tree and built in an asynchronous Loader: their rows follow
# their models in order.
add_executable(test_menu_order components/test_menu_order.cpp)
target_link_libraries(test_menu_order PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick
    Qt6::QuickControls2)
target_compile_definitions(test_menu_order PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_menu_order COMMAND test_menu_order)

# AccessibleExpansion, which gives the expanded state of a row to the
# accessibility tree where Qt has it, and loads with no warning where it does
# not.
add_executable(test_accessible_expansion
    components/test_accessible_expansion.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/accessibleexpansion.cpp
)
target_link_libraries(test_accessible_expansion PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick)
add_test(NAME test_accessible_expansion COMMAND test_accessible_expansion)

# The page check of the app: every QML file compiles and every page shows in
# both modes with no QML warning, on the Qt of the CI job. A QML file that uses
# a type or a property that this Qt does not have fails here, and only on that
# Qt (PlasmaZones#100). The test name is not the name of its target, so the
# sweep below does not reach it, and it gets the isolation here. The platform
# is offscreen, so no window opens on the desktop of the user.
#
# The check also shows each page in a window 940 px and 1600 px wide, with
# every row and section expanded, and fails on a text or a control that
# reaches past the edge of the area that shows it. So that the decoration
# pages show pack rows with their parameter editors, the test gets the pinned
# shader packs as a system data dir, laid out as the install lays them out,
# and a config that gives four surfaces a chain of packs.
set(_pz_page_check_data "${CMAKE_CURRENT_BINARY_DIR}/page-check-data")
file(MAKE_DIRECTORY "${_pz_page_check_data}/phosphor-works/shaders")
foreach(_pz_pair IN ITEMS "${PHOSPHOR_SURFACE_PACKS_DATA_SUBDIR}|${PHOSPHOR_SURFACE_PACKS_DIR}"
                          "${PHOSPHOR_ANIMATION_PACKS_DATA_SUBDIR}|${PHOSPHOR_ANIMATION_PACKS_DIR}"
                          "${PHOSPHOR_OVERLAY_PACKS_DATA_SUBDIR}|${PHOSPHOR_OVERLAY_PACKS_DIR}"
                          "${PHOSPHOR_POINTER_PACKS_DATA_SUBDIR}|${PHOSPHOR_POINTER_PACKS_DIR}"
                          "${PHOSPHOR_CURVES_DATA_SUBDIR}|${PHOSPHOR_CURVES_DIR}")
    string(REPLACE "|" ";" _pz_pair "${_pz_pair}")
    list(GET _pz_pair 0 _pz_subdir)
    list(GET _pz_pair 1 _pz_source)
    file(CREATE_LINK "${_pz_source}" "${_pz_page_check_data}/${_pz_subdir}" SYMBOLIC)
endforeach()
# The sandbox of the target (test-xdg/plasmazones-settings), which only this
# test uses. The check saves no setting, and each configure writes the file
# again, so each run starts from this config.
file(WRITE "${CMAKE_BINARY_DIR}/test-xdg/plasmazones-settings/config/phosphor-works/plasmazones/config.json" [=[
{
    "Decorations": {
        "DecorationProfileTree": {
            "baseline": {},
            "overrides": [
                {"path": "window", "profile": {"chain": ["phosphor-glass", "border-phosphor"], "parameters": {}}},
                {"path": "osd", "profile": {"chain": ["phosphor-glass", "border-gradient"], "parameters": {}}},
                {"path": "popup.zoneSelector", "profile": {"chain": ["blur", "border"], "parameters": {}}},
                {"path": "pointer", "profile": {"chain": ["phosphor-trail", "click-ripple"], "parameters": {}}}
            ]
        }
    },
    "_version": 10
}
]=])
add_test(NAME test_settings_page_check COMMAND plasmazones-settings --check-pages)
set_tests_properties(test_settings_page_check PROPERTIES TIMEOUT 900)
phosphor_apply_test_isolation(plasmazones-settings test_settings_page_check)
# QT_FORCE_STDERR_LOGGING: without a terminal, Qt sends the messages to the
# journal, and a page check that fails before its report shows nothing.
# QML_DISABLE_DISK_CACHE: each run compiles every QML file from source, also
# the precompiled ones. The cache directory of the test sandbox stays between
# runs, so without it only the first run compiles. Compiling every page from
# source showed QTBUG-152364 in local runs (PhosphorPaths/QmlRuntime.h). The
# settings app turns the bug off itself, so here the check catches a removal
# of that call only some of the time.
phosphor_append_test_environment(test_settings_page_check "QT_QPA_PLATFORM=offscreen"
                                 "XDG_DATA_DIRS=${_pz_page_check_data}" "QT_FORCE_STDERR_LOGGING=1"
                                 "QML_DISABLE_DISK_CACHE=1")

# The host tier (settings/host): the deep-link address of the command line,
# the navigation, and the deep-link adaptor on the private bus. It links the
# host, phosphor-control, phosphor-dbus and Qt, and no source of the app.
add_executable(test_settings_host host/test_settings_host.cpp)
target_link_libraries(test_settings_host PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_settings_host
    PhosphorControl::PhosphorControl PhosphorDBus::PhosphorDBus)
add_test(NAME test_settings_host COMMAND test_settings_host)

# The host firewall (settings/host/cmake/SettingsHostFirewall.cmake) on a
# fixture with the shape of the app (host/firewall-fixture). Each case
# configures the fixture with one link or include directory. A case that
# breaks the rule must fail the configure with the firewall's message, and the
# clean cases must configure. The configure of this tree applies the same rule
# to the real host.
set(_pz_host_firewall_cases
    # case                 expected output
    clean                  ""
    packages_clean         ""
    qml_module_link        "Firewall settings-host: fixture_host reaches FakeQmlShared, which matches none of the allowed patterns"
    packages_other_link    "Firewall settings-host: fixture_host reaches OtherPkg::Lib, which matches none of the allowed patterns"
    app_link               "Firewall settings-host: fixture_host reaches app_core, which matches none of the allowed patterns"
    page_link              "Firewall settings-host: fixture_host reaches app_pages, which matches none of the allowed patterns.*fixture_host -> app_pages"
    library_link           "Firewall settings-host: fixture_host reaches PhosphorFakeEngine, which matches none of the allowed patterns"
    app_include            "Firewall settings-host: fixture_host compiles with the include directory .*/app-include, which is a directory of the app"
    app_include_inherited  "Firewall settings-host: fixture_host compiles with the include directory .*/app-include, which is a directory of the app"
)
while(_pz_host_firewall_cases)
    list(POP_FRONT _pz_host_firewall_cases _pz_case _pz_expected)
    set(_pz_test test_settings_host_firewall_${_pz_case})
    add_test(NAME ${_pz_test}
        COMMAND ${CMAKE_COMMAND} -E env --unset=CMAKE_PREFIX_PATH
            ${CMAKE_COMMAND} --fresh -S "${CMAKE_CURRENT_SOURCE_DIR}/host/firewall-fixture"
                -B "${CMAKE_CURRENT_BINARY_DIR}/host-firewall/${_pz_case}" -G "${CMAKE_GENERATOR}"
                "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}" "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
                "-DPHOSPHOR_LIBS_CMAKE_DIR=${PHOSPHOR_LIBS_CMAKE_DIR}"
                "-DSETTINGS_HOST_CMAKE_DIR=${PROJECT_SOURCE_DIR}/settings/host/cmake"
                "-DFIXTURE_CASE=${_pz_case}")
    if(_pz_expected)
        # CMake wraps the lines of an error message at a space.
        string(REPLACE " " "[ \n]+" _pz_expected "${_pz_expected}")
        set_tests_properties(${_pz_test} PROPERTIES PASS_REGULAR_EXPRESSION "${_pz_expected}")
    else()
        set_tests_properties(${_pz_test} PROPERTIES FAIL_REGULAR_EXPRESSION "Firewall")
    endif()
    set_tests_properties(${_pz_test} PROPERTIES LABELS firewall)
    phosphor_apply_command_test_isolation(${_pz_test})
endwhile()

# The `plasmazones` control module plugin, and what the app gives the
# settings modules through the host contracts of the engine runtime. The
# module tests load the plugin of this build and the `placement` plugin of
# the engine-libs tree. Both are staged under the build tree, which allows the
# loading of a library where /tmp may not.
set(PZ_MODULE_STAGING_DIR ${CMAKE_CURRENT_BINARY_DIR}/module-staging)
file(MAKE_DIRECTORY ${PZ_MODULE_STAGING_DIR})
foreach(_pz_test test_plasmazones_module_testhost test_plasmazones_module_domains)
    add_executable(${_pz_test} module/${_pz_test}.cpp module/PlasmaZonesModuleHarness.cpp
        module/PlasmaZonesModuleHarness.h)
    target_include_directories(${_pz_test} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/module)
    target_link_libraries(${_pz_test} PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
        plasmazones_placement_host PhosphorControl::PhosphorControl PhosphorControl::PhosphorControlTest
        PhosphorRegistry::PhosphorRegistry Qt6::Qml Qt6::Quick)
    add_dependencies(${_pz_test} plasmazones_control_module PhosphorPlacementSettingsModule)
    # The QML of the module imports org.phosphor.control, which imports
    # org.phosphor.animation. The test loads both from qml_install/.
    foreach(_pz_qml_shared IN ITEMS PhosphorControlQmlSharedplugin PhosphorAnimationQmlSharedplugin)
        if(TARGET ${_pz_qml_shared})
            add_dependencies(${_pz_test} ${_pz_qml_shared})
        endif()
    endforeach()
    target_compile_definitions(${_pz_test} PRIVATE
        "P_PLASMAZONES_MODULE_PLUGIN=\"$<TARGET_FILE:plasmazones_control_module>\""
        "P_PLACEMENT_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementSettingsModule>\""
        "P_MODULE_STAGING_DIR=\"${PZ_MODULE_STAGING_DIR}\""
        # The shared QML modules of the build, such as org.phosphor.control,
        # where the settings app loads them from in the build tree.
        "P_QML_IMPORT_DIR=\"${CMAKE_BINARY_DIR}/qml_install\"")
    add_test(NAME ${_pz_test} COMMAND ${_pz_test})
endforeach()
add_executable(test_plasmazones_host_registrations module/test_plasmazones_host_registrations.cpp)
target_link_libraries(test_plasmazones_host_registrations PRIVATE Qt6::Test Qt6::Core plasmazones_core
    plasmazones_placement_host)
add_test(NAME test_plasmazones_host_registrations COMMAND test_plasmazones_host_registrations)

# ─── ABOVE THIS LINE: ADD NEW TESTS ───
# The isolation reads the TESTS of this folder, so a test registered below it
# runs on the user's session bus and in the user's XDG folders. The root
# CMakeLists.txt stops the configure when that happens.
phosphor_apply_directory_test_isolation()
plasmazones_finish_test_directory()
