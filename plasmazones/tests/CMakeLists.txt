# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The tests of plasmazonesd and the tests that cross programs: the engine
# runtime as the daemon hosts it, the runtime services, the KWin effect's pure
# helpers, the data and the contracts between the programs. The settings app
# and plasmazones_core have their tests in their own folders.

include(${PLASMAZONES_TEST_SUPPORT_DIR}/cmake/PlasmaZonesTestSupport.cmake)
plasmazones_test_directory()

# Include paths: this directory, for the helpers/ that only these tests use,
# and the daemon's plasmazones/src. A target names only the extra roots that
# it needs (the effect tree, a library's tests directory).
include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/plasmazones/src
)

# Sources several test executables compile, built ONCE as OBJECT libraries.
#
# Most of these live in an executable (plasmazonesd) or a test helper directory,
# so a test cannot link a library for them and used to list the .cpp itself,
# which compiled it again in every test that did. Linking an OBJECT library
# puts the same object files into the test, so what the test runs is unchanged,
# but each is compiled once per build instead of once per test.
#
# Two rules that differ from an ordinary library:
#   * The objects go only into a target that names the OBJECT library in its
#     own target_link_libraries. Nothing passes them on transitively, so a test
#     that needs two of these names both.
#   * Every test that links one compiled its sources with the same flags. The
#     only definitions that differed were P_SOURCE_DIR and Qt's per-test
#     QT_TESTCASE_* / module macros, and none of the shared sources reads them.
#     A test that needs a source built differently keeps listing it itself.
#
# pz_test_fake_screens, declared here, serves every test that needs real output
# geometry behind a ScreenManager, whichever area it covers. The others are
# declared beside the source lists they replace, further down: the daemon's
# ShortcutManager and UnifiedLayoutController, the settings app's controllers,
# stores and helpers, and the shader-pack validators.
add_library(pz_test_fake_screens OBJECT
    ${phosphor-libs_SOURCE_DIR}/libs/phosphor-screens/tests/FakePhysicalScreenSource.cpp)
# PUBLIC: the tests include FakePhysicalScreenSource.h from their own sources.
target_include_directories(pz_test_fake_screens PUBLIC ${phosphor-libs_SOURCE_DIR}/libs/phosphor-screens/tests)
target_link_libraries(pz_test_fake_screens PUBLIC Qt6::Core Qt6::Gui plasmazones_core)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - Window Identity Tests
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_window_identity core/windowtracking/test_window_identity.cpp)
p_add_test(test_window_registry core/windowtracking/test_window_registry.cpp)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - Window Tracking Tests (snap/unsnap, floating)
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_window_tracking_snap core/windowtracking/test_window_tracking_snap.cpp)
p_add_test(test_window_tracking_float core/windowtracking/test_window_tracking_float.cpp)
p_add_test(test_window_placement_store core/windowtracking/test_window_placement_store.cpp)
p_add_test(test_window_placement_store_collapse core/windowtracking/test_window_placement_store_collapse.cpp)
# The per-desktop zone map of a snap slot: merge on record, forget, renumber
# on desktop removal, the save / load round trip and the restorable-content
# predicates. Its own suite, beside the store suite.
p_add_test(test_window_placement_store_desktops core/windowtracking/test_window_placement_store_desktops.cpp)
# The live-sibling contract of take() / peekLiveSibling and the open-claim
# release and re-key rules (#1106), in its own suite like the desktops suite
# above.
p_add_test(test_window_placement_store_siblings core/windowtracking/test_window_placement_store_siblings.cpp)
target_link_libraries(test_window_placement_store_siblings PRIVATE PhosphorEngine::PhosphorEngine
                                                                  PhosphorIdentity::PhosphorIdentity)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - Session Persistence Tests
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_session_persistence core/session/test_session_persistence.cpp)
p_add_test(test_session_persistence_layout core/session/test_session_persistence_layout.cpp)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - QML i18n Context Substitution Tests
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_localized_context_substitution core/test_localized_context_substitution.cpp)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - Window Tracking Service Tests (lifecycle, session, queries)
# ═══════════════════════════════════════════════════════════════════════════════
# Needs the FakePhysicalScreenSource: the mis-keyed free-geometry guard only engages
# with real output geometry behind the ScreenManager (it fails open otherwise).
add_executable(test_wts_lifecycle core/windowtracking/test_wts_lifecycle.cpp)
target_link_libraries(test_wts_lifecycle PRIVATE pz_test_fake_screens)
target_link_libraries(test_wts_lifecycle PRIVATE Qt6::Test Qt6::Core Qt6::DBus Qt6::Gui plasmazones_core)
add_test(NAME test_wts_lifecycle COMMAND test_wts_lifecycle)

add_executable(test_wts_session core/windowtracking/test_wts_session.cpp)
target_link_libraries(test_wts_session PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_wts_session COMMAND test_wts_session)

# Links the FakePhysicalScreenSource: the zone-geometry screen-resolution cases need
# a tracked multi-output topology that resolves an empty screen id to a primary.
add_executable(test_wts_queries core/windowtracking/test_wts_queries.cpp)
target_link_libraries(test_wts_queries PRIVATE pz_test_fake_screens)
target_link_libraries(test_wts_queries PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_wts_queries COMMAND test_wts_queries)

add_executable(test_daemongeometryresolver_inset core/geometry/test_daemongeometryresolver_inset.cpp)
target_link_libraries(test_daemongeometryresolver_inset PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_daemongeometryresolver_inset COMMAND test_daemongeometryresolver_inset)

add_executable(test_wts_clearfloat core/windowtracking/test_wts_clearfloat.cpp)
target_link_libraries(test_wts_clearfloat PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_wts_clearfloat COMMAND test_wts_clearfloat)

add_executable(test_wts_virtual_migration core/windowtracking/test_wts_virtual_migration.cpp)
target_link_libraries(test_wts_virtual_migration PRIVATE pz_test_fake_screens)
# Qt6::Gui named explicitly, matching test_wts_lifecycle: both targets link
# FakePhysicalScreenSource, which uses QScreen. It resolved transitively through
# plasmazones_core before, so the two targets disagreed about a dependency they
# share.
target_link_libraries(test_wts_virtual_migration PRIVATE Qt6::Test Qt6::Core Qt6::DBus Qt6::Gui plasmazones_core)
add_test(NAME test_wts_virtual_migration COMMAND test_wts_virtual_migration)

# Links the FakePhysicalScreenSource: one case stages HDMI-1 as a live output.
add_executable(test_wts_crossmode_float core/windowtracking/test_wts_crossmode_float.cpp)
target_link_libraries(test_wts_crossmode_float PRIVATE pz_test_fake_screens)
target_link_libraries(test_wts_crossmode_float PRIVATE Qt6::Test Qt6::Core Qt6::DBus Qt6::Gui plasmazones_core)
add_test(NAME test_wts_crossmode_float COMMAND test_wts_crossmode_float)

add_executable(test_wts_registry_integration core/windowtracking/test_wts_registry_integration.cpp)
# Qt6::Gui explicitly: the instant-restore cache case asserts a resolved zone
# rect, which needs QTEST_MAIN to expand to QGuiApplication (primaryScreen).
target_link_libraries(test_wts_registry_integration PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::DBus plasmazones_core)
add_test(NAME test_wts_registry_integration COMMAND test_wts_registry_integration)

# The free-geometry rescue and the per-monitor measures need real output
# geometry behind the ScreenManager (FakePhysicalScreenSource), as above.
add_executable(test_wts_free_geometry_screens core/windowtracking/test_wts_free_geometry_screens.cpp)
target_link_libraries(test_wts_free_geometry_screens PRIVATE pz_test_fake_screens)
target_link_libraries(test_wts_free_geometry_screens PRIVATE Qt6::Test Qt6::Core Qt6::DBus Qt6::Gui plasmazones_core)
add_test(NAME test_wts_free_geometry_screens COMMAND test_wts_free_geometry_screens)

add_executable(test_wts_desktop_context core/windowtracking/test_wts_desktop_context.cpp)
target_link_libraries(test_wts_desktop_context PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wts_desktop_context COMMAND test_wts_desktop_context)

add_executable(test_wts_vs_memberships core/windowtracking/test_wts_vs_memberships.cpp)
target_link_libraries(test_wts_vs_memberships PRIVATE pz_test_fake_screens)
target_link_libraries(test_wts_vs_memberships PRIVATE Qt6::Test Qt6::Core Qt6::DBus Qt6::Gui plasmazones_core PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wts_vs_memberships COMMAND test_wts_vs_memberships)

# DirtyMask invariants for delta-persistence (Phase 3 of refactor/dbus-performance).
add_executable(test_wts_dirty_mask core/windowtracking/test_wts_dirty_mask.cpp)
target_link_libraries(test_wts_dirty_mask PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_wts_dirty_mask COMMAND test_wts_dirty_mask)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - SnapEngine Tests
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_snap_engine core/snap/test_snap_engine.cpp helpers/SnapEngineTestFixture.h)
target_link_libraries(test_snap_engine PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core
                                               PhosphorSnapEngine::PhosphorSnapEngine)
add_test(NAME test_snap_engine COMMAND test_snap_engine)

add_executable(test_snap_layer_switch core/snap/test_snap_layer_switch.cpp helpers/SnapEngineTestFixture.h)
target_link_libraries(test_snap_layer_switch PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core
                                                     PhosphorSnapEngine::PhosphorSnapEngine)
add_test(NAME test_snap_layer_switch COMMAND test_snap_layer_switch)

# Pure SnapState coverage of the layer-side focus memories (noteFocused
# classification, every clear-on-layer-change site, migration semantics,
# clear()/isEmpty()). No engine, no fixture.
add_executable(test_snap_state_focus_memory core/snap/test_snap_state_focus_memory.cpp)
target_link_libraries(test_snap_state_focus_memory PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_snap_state_focus_memory COMMAND test_snap_state_focus_memory)

# Restore-resolution half of the SnapEngine suite (capture placement, window
# restore, fallback unfloat geometry, snap-to-empty gating). The fixture header
# is listed as a source so AUTOMOC scans its Q_OBJECT classes.
add_executable(test_snap_engine_restore core/snap/test_snap_engine_restore.cpp helpers/SnapEngineTestFixture.h)
target_link_libraries(test_snap_engine_restore PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core
                                                       PhosphorSnapEngine::PhosphorSnapEngine)
add_test(NAME test_snap_engine_restore COMMAND test_snap_engine_restore)
add_executable(test_snap_restore_layout_context core/snap/test_snap_restore_layout_context.cpp helpers/SnapEngineTestFixture.h)
target_link_libraries(test_snap_restore_layout_context PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core
                                                               PhosphorSnapEngine::PhosphorSnapEngine)
add_test(NAME test_snap_restore_layout_context COMMAND test_snap_restore_layout_context)
# The reopen contract on the snap engine: a window is restored only on the
# screen it opens on, and a window that left its recorded screen is released.
add_executable(test_snap_engine_reopen_contract core/snap/test_snap_engine_reopen_contract.cpp
               helpers/SnapEngineTestFixture.h)
target_link_libraries(test_snap_engine_reopen_contract PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core
                                                               PhosphorSnapEngine::PhosphorSnapEngine)
add_test(NAME test_snap_engine_reopen_contract COMMAND test_snap_engine_reopen_contract)
# Free-size restore on the float terminals (#1106). Its own target, beside
# test_snap_engine_restore. Needs the
# FakePhysicalScreenSource: the screen-containment gate and the size clamp only
# engage with real output geometry behind the ScreenManager.
add_executable(test_snap_engine_free_size core/snap/test_snap_engine_free_size.cpp helpers/SnapEngineTestFixture.h)
target_link_libraries(test_snap_engine_free_size PRIVATE pz_test_fake_screens)
target_link_libraries(test_snap_engine_free_size PRIVATE Qt6::Test Qt6::Core Qt6::DBus Qt6::Gui plasmazones_core
                                                         PhosphorSnapEngine::PhosphorSnapEngine
                                                         PhosphorPlacement::PhosphorPlacement)
add_test(NAME test_snap_engine_free_size COMMAND test_snap_engine_free_size)

# Exclusion half of the SnapEngine suite (exclude wiring, size exclusion,
# entry-zone crossing).
add_executable(test_snap_engine_exclude core/snap/test_snap_engine_exclude.cpp helpers/SnapEngineTestFixture.h)
target_link_libraries(test_snap_engine_exclude PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core
                                                       PhosphorSnapEngine::PhosphorSnapEngine)
add_test(NAME test_snap_engine_exclude COMMAND test_snap_engine_exclude)

# End-to-end per-monitor snap acceptance (Discussion #724): cross-monitor unfloat
# determinism, threaded-screen authority, per-screen independence, migration completeness.
add_executable(test_snap_per_monitor core/snap/test_snap_per_monitor.cpp)
target_link_libraries(test_snap_per_monitor PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_snap_per_monitor COMMAND test_snap_per_monitor)

# The snap walks read the (screen, desktop, activity) each store is filed
# under (F127): another activity's window is not resnapped, counted, seeded
# or pruned in the activity in view.
add_executable(test_wts_activity_scope core/windowtracking/test_wts_activity_scope.cpp)
target_link_libraries(test_wts_activity_scope PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core
                      PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wts_activity_scope COMMAND test_wts_activity_scope)

# The snap engine's per-desktop membership arm: adoption grants a store of
# its own on the desktop in view, the persisted per-desktop zone map, the
# close / release / restore paths over every member store, the carry into
# another desktop's layout, and the re-apply on a desktop or activity switch,
# including the return from a tiling or scrolling desktop or activity to a
# window shown in both (#1151). Also the span a layout-switch resnap keeps,
# the declined managed restore's forget, the re-file of an adopted membership
# on a split, and the member-only reads of the resnap and the rotation. Same
# fixture shape as test_snap_per_monitor (QTEST_MAIN so zone geometry resolves).
add_executable(test_snap_desktop_membership core/snap/test_snap_desktop_membership.cpp)
target_link_libraries(test_snap_desktop_membership PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_snap_desktop_membership COMMAND test_snap_desktop_membership)

# The engine's system placements obey what the user switched off (F445) and
# the re-apply puts back only zones the layout in view holds (F982).
add_executable(test_snap_carry_gates core/snap/test_snap_carry_gates.cpp)
target_link_libraries(test_snap_carry_gates PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core
                      PhosphorRules::PhosphorRules)
add_test(NAME test_snap_carry_gates COMMAND test_snap_carry_gates)

# The desktop carry: kept zones and floats, span policy, no-slot destinations,
# the pending carry of a move to an activity not in view (L18.S.3, S.5, S.6).
add_executable(test_snap_desktop_carry core/snap/test_snap_desktop_carry.cpp)
target_link_libraries(test_snap_desktop_carry PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_snap_desktop_carry COMMAND test_snap_desktop_carry)

# What a window leaving a desktop or activity takes with it: the record's
# snap slot on a move to a desktop snap does not run, and the desktop and
# activity prunes of a window still open there.
add_executable(test_snap_desktop_leave core/snap/test_snap_desktop_leave.cpp)
target_link_libraries(test_snap_desktop_leave PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_snap_desktop_leave COMMAND test_snap_desktop_leave)

# The snap evacuee park: parkOutput, the prune's float announcements, readoptParked.
add_executable(test_snap_evacuee_park core/snap/test_snap_evacuee_park.cpp)
target_link_libraries(test_snap_evacuee_park PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_snap_evacuee_park COMMAND test_snap_evacuee_park)

# resolveFallbackUnfloatGeometry on-success coverage. QTEST_MAIN (not GUILESS) so a
# QGuiApplication + offscreen primary screen exists and zoneGeometry() resolves —
# the geometry-dependent path test_snap_engine.cpp (guiless) cannot reach.
add_executable(test_snap_unfloat_fallback core/snap/test_snap_unfloat_fallback.cpp)
# Qt6::Gui is explicit (not transitive via plasmazones_core) so QTEST_MAIN
# resolves to QGuiApplication — the offscreen primary screen it provides is what
# makes zoneGeometry() resolve. Relying on the transitive pull would silently
# degrade to QCoreApplication (null primaryScreen) if core dropped Gui PUBLIC.
target_link_libraries(test_snap_unfloat_fallback PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::DBus plasmazones_core)
add_test(NAME test_snap_unfloat_fallback COMMAND test_snap_unfloat_fallback)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - PlacementEngineBase Tests (LGPL shared engine base: settings injection + base prune)
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_placement_engine_base core/test_placement_engine_base.cpp)
# The scroll engine's tracker stub (header-only over PhosphorEngine) drives the
# shared free-size restore without any engine fixture; PhosphorIdentity for the
# builders' probe helper.
target_include_directories(test_placement_engine_base PRIVATE ${phosphor-mode-scrolling_SOURCE_DIR}/libs/phosphor-scroll-engine/tests)
target_link_libraries(test_placement_engine_base PRIVATE Qt6::Test Qt6::Core PhosphorEngine::PhosphorEngine
                                                         PhosphorIdentity::PhosphorIdentity)
add_test(NAME test_placement_engine_base COMMAND test_placement_engine_base)

# ═══════════════════════════════════════════════════════════════════════════════
# autotile/ - Tiling Algorithm Tests (split by algorithm family)
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_tiling_algo_masterstack autotile/algorithms/test_tiling_algo_masterstack.cpp)
target_compile_definitions(test_tiling_algo_masterstack PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_tiling_algo_spiral_monocle autotile/algorithms/test_tiling_algo_spiral_monocle.cpp)
target_compile_definitions(test_tiling_algo_spiral_monocle PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_tiling_algo_grid_threecolumn autotile/algorithms/test_tiling_algo_grid_threecolumn.cpp)
target_compile_definitions(test_tiling_algo_grid_threecolumn PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_tiling_algo_wide_centered autotile/algorithms/test_tiling_algo_wide_centered.cpp)
target_compile_definitions(test_tiling_algo_wide_centered PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_tiling_algo_cascade_stair_spread autotile/algorithms/test_tiling_algo_cascade_stair_spread.cpp)
target_compile_definitions(test_tiling_algo_cascade_stair_spread PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_tiling_algo_lshape autotile/algorithms/test_tiling_algo_lshape.cpp)
target_compile_definitions(test_tiling_algo_lshape PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_tiling_algo_deck_zen autotile/algorithms/test_tiling_algo_deck_zen.cpp)
target_compile_definitions(test_tiling_algo_deck_zen PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_tiling_algo_edge_cases autotile/algorithms/test_tiling_algo_edge_cases.cpp)
target_compile_definitions(test_tiling_algo_edge_cases PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_tiling_algo_bsp autotile/algorithms/test_tiling_algo_bsp.cpp)
target_compile_definitions(test_tiling_algo_bsp PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - PhosphorLayoutApi LayoutSourceBundle + FactoryContext
# ═══════════════════════════════════════════════════════════════════════════════
# Covers the PR #343 plugin-discovery API directly: FactoryContext
# set/get, bundle lifecycle, duplicate-name handling, priority sort, and
# the ~LayoutSourceBundle "no spurious emit" guarantee.
p_add_test(test_layout_source_bundle core/layout/test_layout_source_bundle.cpp)
p_add_test(test_layout_preview_serialize core/layout/test_layout_preview_serialize.cpp)
p_add_test(test_unified_layout_order core/layout/test_unified_layout_order.cpp)

# ═══════════════════════════════════════════════════════════════════════════════
# autotile/ - Algorithm Registry Tests
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_algorithm_registry autotile/algorithms/test_algorithm_registry.cpp)
target_compile_definitions(test_algorithm_registry PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_algorithm_registry_custom autotile/algorithms/test_algorithm_registry_custom.cpp)
target_compile_definitions(test_algorithm_registry_custom PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_split_tree autotile/state/test_split_tree.cpp)
target_compile_definitions(test_split_tree PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_scripted_algorithm_loader autotile/algorithms/test_scripted_algorithm_loader.cpp)

# ═══════════════════════════════════════════════════════════════════════════════
# scripting/ - PhosphorScripting (embedded Luau host)
# ═══════════════════════════════════════════════════════════════════════════════
# Manual target: a library unit test that links only PhosphorScripting, not the
# app core (plasmazones_core).
add_executable(test_luau_engine scripting/test_luau_engine.cpp)
target_link_libraries(test_luau_engine PRIVATE Qt6::Test Qt6::Core PhosphorScripting::PhosphorScripting)
add_test(NAME test_luau_engine COMMAND test_luau_engine)

# Shared pluau helpers (guardArea/stripLayout/clamp/…): loads the real pluau.luau
# prelude into a sandboxed VM and exercises each helper directly.
add_executable(test_pluau_helpers scripting/test_pluau_helpers.cpp)
target_compile_definitions(test_pluau_helpers PRIVATE "PHOSPHOR_SOURCE_DIR=\"${phosphor-engine-libs_SOURCE_DIR}\"")
target_link_libraries(test_pluau_helpers PRIVATE Qt6::Test Qt6::Core PhosphorScripting::PhosphorScripting)
add_test(NAME test_pluau_helpers COMMAND test_pluau_helpers)

add_executable(test_luau_tile_algorithm scripting/test_luau_tile_algorithm.cpp)
target_compile_definitions(test_luau_tile_algorithm PRIVATE "P_LUAU_TEST_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/scripting\"")
target_link_libraries(test_luau_tile_algorithm PRIVATE Qt6::Test Qt6::Core PhosphorTiles::PhosphorTiles)
add_test(NAME test_luau_tile_algorithm COMMAND test_luau_tile_algorithm)

# Golden parity harness: ported Luau algorithms vs the committed golden fixture
# (originally captured from the JS engine's byte-identical output).
add_executable(test_luau_parity scripting/test_luau_parity.cpp)
target_compile_definitions(test_luau_parity PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
target_link_libraries(test_luau_parity PRIVATE Qt6::Test Qt6::Core PhosphorTiles::PhosphorTiles)
add_test(NAME test_luau_parity COMMAND test_luau_parity)

# Aligned resize-aware grid: loads the real bundled algorithm and proves the
# interactive-resize scripting hook + persistent state bag work end-to-end.
add_executable(test_luau_aligned_grid scripting/test_luau_aligned_grid.cpp)
target_compile_definitions(test_luau_aligned_grid PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
target_link_libraries(test_luau_aligned_grid PRIVATE Qt6::Test Qt6::Core PhosphorTiles::PhosphorTiles)
add_test(NAME test_luau_aligned_grid COMMAND test_luau_aligned_grid)

add_executable(test_luau_ratio_reflow scripting/test_luau_ratio_reflow.cpp)
target_compile_definitions(test_luau_ratio_reflow PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
target_link_libraries(test_luau_ratio_reflow PRIVATE Qt6::Test Qt6::Core PhosphorTiles::PhosphorTiles)
add_test(NAME test_luau_ratio_reflow COMMAND test_luau_ratio_reflow)

add_executable(test_luau_theater scripting/test_luau_theater.cpp)
target_compile_definitions(test_luau_theater PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
target_link_libraries(test_luau_theater PRIVATE Qt6::Test Qt6::Core PhosphorTiles::PhosphorTiles)
add_test(NAME test_luau_theater COMMAND test_luau_theater)

add_executable(test_luau_split_schemes scripting/test_luau_split_schemes.cpp)
target_compile_definitions(test_luau_split_schemes PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
target_link_libraries(test_luau_split_schemes PRIVATE Qt6::Test Qt6::Core PhosphorTiles::PhosphorTiles)
add_test(NAME test_luau_split_schemes COMMAND test_luau_split_schemes)

# ═══════════════════════════════════════════════════════════════════════════════
# autotile/ - Autotile Engine Tests (core, master, minsize, overflow)
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_autotile_engine_core autotile/engine/test_autotile_engine_core.cpp)
target_link_libraries(test_autotile_engine_core PRIVATE PhosphorTileEngine::PhosphorTileEngine)
target_compile_definitions(test_autotile_engine_core PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_autotile_engine_master autotile/engine/test_autotile_engine_master.cpp)
target_link_libraries(test_autotile_engine_master PRIVATE PhosphorTileEngine::PhosphorTileEngine)
target_compile_definitions(test_autotile_engine_master PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
# helpers/AutotileFakes.h declares a Q_OBJECT fake — listing it as a source is
# what makes AUTOMOC generate its metaobject (a merely #included header is not
# scanned), and the IAutotileSettings qobject_cast needs it.
target_sources(test_autotile_engine_master PRIVATE helpers/AutotileFakes.h)
target_sources(test_autotile_engine_core PRIVATE helpers/AutotileFakes.h)
p_add_test(test_autotile_engine_minsize autotile/engine/test_autotile_engine_minsize.cpp)
target_link_libraries(test_autotile_engine_minsize PRIVATE PhosphorTileEngine::PhosphorTileEngine)
p_add_test(test_autotile_engine_overflow autotile/engine/test_autotile_engine_overflow.cpp)
target_link_libraries(test_autotile_engine_overflow PRIVATE PhosphorTileEngine::PhosphorTileEngine)
p_add_test(test_autotile_engine_retry autotile/engine/test_autotile_engine_retry.cpp)
target_link_libraries(test_autotile_engine_retry PRIVATE PhosphorTileEngine::PhosphorTileEngine)
p_add_test(test_autotile_engine_order_cycling autotile/engine/test_autotile_engine_order_cycling.cpp)
target_link_libraries(test_autotile_engine_order_cycling PRIVATE PhosphorTileEngine::PhosphorTileEngine)
target_compile_definitions(test_autotile_engine_order_cycling PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_autotile_engine_class_mutation autotile/engine/test_autotile_engine_class_mutation.cpp)
target_link_libraries(test_autotile_engine_class_mutation PRIVATE PhosphorTileEngine::PhosphorTileEngine)
p_add_test(test_autotile_drag_insert autotile/behavior/test_autotile_drag_insert.cpp)
target_link_libraries(test_autotile_drag_insert PRIVATE PhosphorTileEngine::PhosphorTileEngine)
target_compile_definitions(test_autotile_drag_insert PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_autotile_layer_switch autotile/behavior/test_autotile_layer_switch.cpp)
target_link_libraries(test_autotile_layer_switch PRIVATE PhosphorTileEngine::PhosphorTileEngine)
p_add_test(test_autotile_handoff autotile/behavior/test_autotile_handoff.cpp)
target_link_libraries(test_autotile_handoff PRIVATE PhosphorTileEngine::PhosphorTileEngine)
target_compile_definitions(test_autotile_handoff PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
# Producer-side validator guard - ensures the JSON emitted by
# AutotileEngine::applyTiling round-trips through TileRequestEntry
# parsing and passes validationError(). Would have caught PR #326 C1.
p_add_test(test_autotile_tile_request_validation autotile/behavior/test_autotile_tile_request_validation.cpp)
target_link_libraries(test_autotile_tile_request_validation PRIVATE PhosphorTileEngine::PhosphorTileEngine)
target_link_libraries(test_autotile_tile_request_validation PRIVATE PhosphorCompositor::PhosphorCompositor)

# ═══════════════════════════════════════════════════════════════════════════════
# autotile/ - Autotile + Virtual Screen Integration Tests
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_autotile_per_screen_desktop autotile/behavior/test_autotile_per_screen_desktop.cpp)
target_link_libraries(test_autotile_per_screen_desktop PRIVATE PhosphorTileEngine::PhosphorTileEngine)
p_add_test(test_autotile_screen_rename autotile/state/test_autotile_screen_rename.cpp)
target_link_libraries(test_autotile_screen_rename PRIVATE PhosphorTileEngine::PhosphorTileEngine)

# Accepting a virtual screen ID needs the manager to resolve real virtual
# geometry, which needs a backing physical screen — link the
# FakePhysicalScreenSource (like the cross-surface navigation tests).
add_executable(test_autotile_virtual
               autotile/behavior/test_autotile_virtual.cpp)
target_link_libraries(test_autotile_virtual PRIVATE pz_test_fake_screens)
target_link_libraries(test_autotile_virtual PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                    PhosphorTileEngine::PhosphorTileEngine)
add_test(NAME test_autotile_virtual COMMAND test_autotile_virtual)
target_compile_definitions(test_autotile_virtual PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")

# ═══════════════════════════════════════════════════════════════════════════════
# autotile/ - Autotile Engine Extended Tests (startup, float, algoswitch,
#             script-state stash, overflow)
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_autotile_ext_startup_float autotile/behavior/test_autotile_ext_startup_float.cpp)
# Names the libraries whose types it constructs (engine, service, registry).
target_link_libraries(test_autotile_ext_startup_float PRIVATE PhosphorTileEngine::PhosphorTileEngine
                                                              PhosphorPlacement::PhosphorPlacement
                                                              PhosphorZones::PhosphorZones)
p_add_test(test_autotile_ext_algoswitch autotile/behavior/test_autotile_ext_algoswitch.cpp)
target_link_libraries(test_autotile_ext_algoswitch PRIVATE PhosphorTileEngine::PhosphorTileEngine)
target_compile_definitions(test_autotile_ext_algoswitch PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
p_add_test(test_autotile_script_state_stash autotile/state/test_autotile_script_state_stash.cpp)
target_link_libraries(test_autotile_script_state_stash PRIVATE PhosphorTileEngine::PhosphorTileEngine)
target_compile_definitions(test_autotile_script_state_stash PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
# The split-tree case needs a screen with real geometry: the restore hangs off
# recalculateLayout, which bails before it without one. Same fake provider
# test_autotile_virtual uses.
target_link_libraries(test_autotile_script_state_stash PRIVATE pz_test_fake_screens)
# The tiling engine's per-desktop membership arm: adopt on switch, the
# per-window release, and the close / handoff paths over every member state.
p_add_test(test_autotile_desktop_membership autotile/state/test_autotile_desktop_membership.cpp)
target_link_libraries(test_autotile_desktop_membership PRIVATE PhosphorTileEngine::PhosphorTileEngine)
target_sources(test_autotile_desktop_membership PRIVATE helpers/AutotileFakes.h)
p_add_test(test_autotile_ext_overflow autotile/behavior/test_autotile_ext_overflow.cpp)
target_link_libraries(test_autotile_ext_overflow PRIVATE PhosphorTileEngine::PhosphorTileEngine)

# ═══════════════════════════════════════════════════════════════════════════════
# autotile/ - Tiling State Tests (windows, config, serialization)
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_tiling_state_windows autotile/state/test_tiling_state_windows.cpp)
p_add_test(test_tiling_state_config autotile/state/test_tiling_state_config.cpp)
p_add_test(test_tiling_state_core autotile/state/test_tiling_state_core.cpp)

# ═══════════════════════════════════════════════════════════════════════════════
# autotile/ - Overflow Manager Tests
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_overflow_manager autotile/engine/test_overflow_manager.cpp)
target_link_libraries(test_overflow_manager PRIVATE PhosphorTileEngine::PhosphorTileEngine)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - Geometry Utils Tests (minsizes, overlaps, BSP)
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_geometry_utils_minsizes core/geometry/test_geometry_utils_minsizes.cpp)
p_add_test(test_geometry_utils_overlaps core/geometry/test_geometry_utils_overlaps.cpp)
p_add_test(test_geometry_utils_bsp core/geometry/test_geometry_utils_bsp.cpp)
p_add_test(test_geometry_utils_clamp core/geometry/test_geometry_utils_clamp.cpp)
p_add_test(test_geometry_utils_serialization core/geometry/test_geometry_utils_serialization.cpp)
p_add_test(test_spatial_adjacency core/zones/test_spatial_adjacency.cpp)
p_add_test(test_virtualscreen_swapper core/screens/test_virtualscreen_swapper.cpp)
p_add_test(test_screen_mode_router core/screens/test_screen_mode_router.cpp)
# Constructs real Snap/Autotile/Scroll engines: the dependencies are
# contractual, not the coincidental transitive pull through
# plasmazones_core (same rationale as test_span_targets).
target_link_libraries(test_screen_mode_router PRIVATE PhosphorSnapEngine::PhosphorSnapEngine
                                                      PhosphorTileEngine::PhosphorTileEngine
                                                      PhosphorScrollEngine::PhosphorScrollEngine)

# ═══════════════════════════════════════════════════════════════════════════════
# config/ - Settings Tests (core, validation, per-screen)
# ═══════════════════════════════════════════════════════════════════════════════
# Explicit Qt6::Gui: the pinned-color round-trip and reload tests compare
# palette-resolved zone colors (the resolved getters read
# QGuiApplication::palette()); p_add_test links Core only and the transitive
# pull through plasmazones_core is coincidental, not contractual.
add_executable(test_settings_core config/settings/test_settings_core.cpp)
target_link_libraries(test_settings_core PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_core COMMAND test_settings_core)

# Workspaces schema validators and the workspace half of Settings. Qt6::Gui
# for the QGuiApplication QTEST_MAIN builds, which Settings needs (see
# test_settings_core).
add_executable(test_settings_workspaces config/settings/test_settings_workspaces.cpp)
target_link_libraries(test_settings_workspaces PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_workspaces COMMAND test_settings_workspaces)

# Companion test executable: animation Profile JSON-blob storage,
# per-field signal discrimination, aggregate-setter merge semantics.
# QTEST_MAIN constructing Settings, which reads the QGuiApplication palette,
# so Qt6::Gui is named (see test_settings_overlay_shader_tree).
add_executable(test_settings_animation_profile config/settings/test_settings_animation_profile.cpp)
target_link_libraries(test_settings_animation_profile PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_animation_profile COMMAND test_settings_animation_profile)

# Companion test executable: ShaderProfileTree persistence + prune,
# autoAssignAllLayouts master toggle.
# QTEST_MAIN constructing Settings, which reads the QGuiApplication palette,
# so Qt6::Gui is named (see test_settings_overlay_shader_tree).
add_executable(test_settings_shader_tree config/settings/test_settings_shader_tree.cpp)
target_link_libraries(test_settings_shader_tree PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_shader_tree COMMAND test_settings_shader_tree)
# QTEST_MAIN constructing Settings needs QGuiApplication: Qt6::Gui is named
# rather than ridden in on plasmazones_core's coincidental PUBLIC edge. Spelled
# out longhand like every other Gui-needing target here, so the whole link line
# reads in one place instead of a p_add_test plus a patch two lines later.
add_executable(test_settings_overlay_shader_tree config/settings/test_settings_overlay_shader_tree.cpp)
target_link_libraries(test_settings_overlay_shader_tree PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_overlay_shader_tree COMMAND test_settings_overlay_shader_tree)

# Companion test executable: DecorationProfileTree persistence + JSON facade
# (the decoration analogue of test_settings_shader_tree). PhosphorSurface
# symbols resolve transitively via plasmazones_core (which links
# PhosphorSurface PUBLIC for Settings::decorationProfileTree()).
# QTEST_MAIN constructing Settings, which reads the QGuiApplication palette,
# so Qt6::Gui is named (see test_settings_overlay_shader_tree).
add_executable(test_settings_decoration_tree config/settings/test_settings_decoration_tree.cpp)
target_link_libraries(test_settings_decoration_tree PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_decoration_tree COMMAND test_settings_decoration_tree)

# The decoration resolution of the daemon and the settings app against the old
# fixed surface table of phosphor-surface: each path of it resolves the same
# with the surfaces that this host registers.
add_executable(test_decoration_resolution_golden config/settings/test_decoration_resolution_golden.cpp)
target_link_libraries(test_decoration_resolution_golden PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_decoration_resolution_golden COMMAND test_decoration_resolution_golden)

# Companion test executable: the Decorations.Performance/SuppressWhileFullscreen
# persistence chain — absent-key default (the key is default-true, so a reader
# that skips the fallback inverts it rather than disabling it), change-gated
# signal, save/reload in both directions, independence from its two same-typed
# same-defaulted group-mates, reset(), and the schema entry itself.
# QTEST_MAIN constructing Settings, which reads the QGuiApplication palette,
# so Qt6::Gui is named (see test_settings_overlay_shader_tree).
add_executable(test_settings_fullscreen_suppression config/settings/test_settings_fullscreen_suppression.cpp)
target_link_libraries(test_settings_fullscreen_suppression PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_fullscreen_suppression COMMAND test_settings_fullscreen_suppression)


# Pins runtime palette tracking for system-colors mode (needs Qt6::Gui for
# QGuiApplication palette events; p_add_test links Core only).
add_executable(test_settings_system_palette_tracking config/settings/test_settings_system_palette_tracking.cpp)
target_link_libraries(test_settings_system_palette_tracking PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_system_palette_tracking COMMAND test_settings_system_palette_tracking)

# Companion test executable: per-page Discard/Reset primitives — committed
# baseline capture, isKeyModified, discardKeys (revert-to-baseline) and
# resetKeys (revert-to-default) with NOTIFY re-emission.
# QTEST_MAIN constructing Settings, which reads the QGuiApplication palette,
# so Qt6::Gui is named (see test_settings_overlay_shader_tree).
add_executable(test_settings_pagereset config/settings/test_settings_pagereset.cpp)
target_link_libraries(test_settings_pagereset PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_pagereset COMMAND test_settings_pagereset)

# Explicit Qt6::Gui for the same reason as test_settings_core: the sentinel
# tests assert the resolved colors are valid, which reads the palette.
add_executable(test_settings_validation config/settings/test_settings_validation.cpp)
target_link_libraries(test_settings_validation PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_validation COMMAND test_settings_validation)

# Explicit Qt6::Gui like its scrolling sibling below: the test uses QTEST_MAIN
# (not guiless) for the palette-backed color getters, and would otherwise get
# Gui only through plasmazones_core's PUBLIC link.
add_executable(test_settings_perscreen config/settings/test_settings_perscreen.cpp)
target_link_libraries(test_settings_perscreen PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_perscreen COMMAND test_settings_perscreen)

# QTEST_MAIN constructing Settings, which reads the QGuiApplication palette,
# so Qt6::Gui is named (see test_settings_overlay_shader_tree).
add_executable(test_settings_disable_per_mode config/settings/test_settings_disable_per_mode.cpp)
target_link_libraries(test_settings_disable_per_mode PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_disable_per_mode COMMAND test_settings_disable_per_mode)

# ═══════════════════════════════════════════════════════════════════════════════
# config/ - Virtual Screen Settings Tests (save/load round-trip, staged flow)
# ═══════════════════════════════════════════════════════════════════════════════
# QTEST_MAIN constructing Settings, which reads the QGuiApplication palette,
# so Qt6::Gui is named (see test_settings_overlay_shader_tree).
add_executable(test_settings_virtualscreen config/settings/test_settings_virtualscreen.cpp)
target_link_libraries(test_settings_virtualscreen PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_virtualscreen COMMAND test_settings_virtualscreen)

p_add_test(test_virtualscreen_staged config/test_virtualscreen_staged.cpp)

# ═══════════════════════════════════════════════════════════════════════════════
# config/ - ConfigDefaults Tests (standalone, no external dependency)
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_configdefaults config/test_configdefaults.cpp)

p_add_test(test_configbackend_json config/test_configbackend_json.cpp)

p_add_test(test_configmigration config/migrations/test_configmigration.cpp)
# A config.json of each kind at a start, a reload, a save and the next start.
p_add_test(test_config_versions config/migrations/test_config_versions.cpp)
target_compile_definitions(
    test_config_versions
    PRIVATE "PZ_CONFIG_MIGRATION_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/config/migrations/golden\"")
# The first start without a config.json moves the 3.x config and data trees once.
p_add_test(test_adopt_previous_locations config/migrations/test_adopt_previous_locations.cpp)
p_add_test(test_configmigration_v2tov3 config/migrations/test_configmigration_v2tov3.cpp)
# Golden test: a real config of each old schema version (v1 to v8), migrated
# whole and compared file by file with what the chain wrote when it was recorded.
add_executable(test_configmigration_golden config/migrations/test_configmigration_golden.cpp)
target_link_libraries(test_configmigration_golden PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
target_compile_definitions(test_configmigration_golden
    PRIVATE "PZ_CONFIG_MIGRATION_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/config/migrations/golden\"")
add_test(NAME test_configmigration_golden COMMAND test_configmigration_golden)
p_add_test(test_migration_v1_animation config/migrations/test_migration_v1_animation.cpp)
p_add_test(test_layoutsettings_relocation config/migrations/test_layoutsettings_relocation.cpp)
target_link_libraries(test_layoutsettings_relocation PRIVATE PhosphorFsLoader::PhosphorFsLoader)
# Explicit Qt6::Gui for the QTEST_MAIN QGuiApplication expansion, longhand like
# the other Gui-needing targets in this file.
add_executable(test_overlayshader_relocation config/migrations/test_overlayshader_relocation.cpp)
target_link_libraries(test_overlayshader_relocation PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_overlayshader_relocation COMMAND test_overlayshader_relocation)

# Scrolling schema guards: duplicate/Wayland-dead shortcut defaults,
# enum fall-back-to-default validators, preset-list canonicalization.
# test_scrolling_settings constructs Settings (QTEST_MAIN + QGuiApplication
# palette read on load), so it needs an EXPLICIT Qt6::Gui link — p_add_test
# links Core only and the transitive pull through plasmazones_core is
# coincidental, not contractual (see the macro header).
add_executable(test_scrolling_settings config/settings/test_scrolling_settings.cpp)
target_link_libraries(test_scrolling_settings PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_scrolling_settings COMMAND test_scrolling_settings)

# Scrolling.ZoneSelector, the strip-mode drag popup: schema defaults, the
# stamped Horizontal layout mode, and the per-screen store's subset guard.
# A sibling of test_scrolling_settings rather than part of it; same explicit
# Qt6::Gui link, and for the same reason.
add_executable(test_scrolling_zone_selector_settings
               config/settings/test_scrolling_zone_selector_settings.cpp)
target_link_libraries(test_scrolling_zone_selector_settings
                      PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_scrolling_zone_selector_settings COMMAND test_scrolling_zone_selector_settings)

# Per-monitor scrolling overrides: the settings-store half of the channel
# (validator, kind/value joint repair on both the setter and the load path,
# save/load round trip, clear/has). Same explicit Qt6::Gui link as
# test_scrolling_settings, and for the same reason: it constructs Settings.
add_executable(test_settings_perscreen_scrolling config/settings/test_settings_perscreen_scrolling.cpp)
target_link_libraries(test_settings_perscreen_scrolling PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_settings_perscreen_scrolling COMMAND test_settings_perscreen_scrolling)

# Binds the schema's declared choices to their user-facing labels.
add_executable(test_settingsvaluelabels config/settings/test_settingsvaluelabels.cpp)
target_link_libraries(test_settingsvaluelabels
    PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_settingsvaluelabels COMMAND test_settingsvaluelabels)

# v3 → v4 window-rule consolidation migration.
add_executable(test_migration_v3_to_v4 config/migrations/test_migration_v3_to_v4.cpp)
target_link_libraries(test_migration_v3_to_v4
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_migration_v3_to_v4 COMMAND test_migration_v3_to_v4)

# v3 → v4 premade Steam rule: seeded shape, what it matches, and the repair.
add_executable(test_migration_v3_to_v4_steam config/migrations/test_migration_v3_to_v4_steam.cpp)
target_link_libraries(test_migration_v3_to_v4_steam
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_migration_v3_to_v4_steam COMMAND test_migration_v3_to_v4_steam)

# v3 → v4 failure paths: malformed input values, corrupt files, unwritable
# sidecars, and the data-loss regressions each of those once caused.
add_executable(test_migration_v3_to_v4_failures config/migrations/test_migration_v3_to_v4_failures.cpp)
target_link_libraries(test_migration_v3_to_v4_failures
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules PhosphorFsLoader::PhosphorFsLoader)
add_test(NAME test_migration_v3_to_v4_failures COMMAND test_migration_v3_to_v4_failures)

# v3 → v4 animation app-rule and animation-exclusion folds.
add_executable(test_migration_v3_to_v4_animations config/migrations/test_migration_v3_to_v4_animations.cpp)
target_link_libraries(test_migration_v3_to_v4_animations
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_migration_v3_to_v4_animations COMMAND test_migration_v3_to_v4_animations)

# v3 → v4 snapping-exclusion and zone-rename folds.
add_executable(test_migration_v3_to_v4_exclusions config/migrations/test_migration_v3_to_v4_exclusions.cpp)
target_link_libraries(test_migration_v3_to_v4_exclusions
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_migration_v3_to_v4_exclusions COMMAND test_migration_v3_to_v4_exclusions)

# v4 → v5 per-mode appearance + gaps → unified Windows/Gaps config-group migration.
add_executable(test_migration_v4_to_v5 config/migrations/test_migration_v4_to_v5.cpp)
target_link_libraries(test_migration_v4_to_v5
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_migration_v4_to_v5 COMMAND test_migration_v4_to_v5)

# v5→v6: snapping zone colors become theme-fallback strings; UseSystem dropped.
add_executable(test_migration_v5_to_v6 config/migrations/test_migration_v5_to_v6.cpp)
target_link_libraries(test_migration_v5_to_v6
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_migration_v5_to_v6 COMMAND test_migration_v5_to_v6)

# v6→v7: placement animation nodes renamed placeIn/placeOut; the maximize node retired into them.
add_executable(test_migration_v6_to_v7 config/migrations/test_migration_v6_to_v7.cpp)
target_link_libraries(test_migration_v6_to_v7
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_migration_v6_to_v7 COMMAND test_migration_v6_to_v7)

# v7→v8: per-event motion timing overrides move from loose files into config.
add_executable(test_migration_v7_to_v8 config/migrations/test_migration_v7_to_v8.cpp)
target_link_libraries(test_migration_v7_to_v8
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_migration_v7_to_v8 COMMAND test_migration_v7_to_v8)

# v8→v9: JSON-encoded strings in structured keys become native objects and arrays.
# Qt6::Gui for the QTEST_MAIN QGuiApplication the settings model reads under.
add_executable(test_migration_v8_to_v9 config/migrations/test_migration_v8_to_v9.cpp)
target_link_libraries(test_migration_v8_to_v9
    PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_migration_v8_to_v9 COMMAND test_migration_v8_to_v9)

# v9→v10: the retired rendering backend key is removed from config.json.
add_executable(test_migration_v9_to_v10 config/migrations/test_migration_v9_to_v10.cpp)
target_link_libraries(test_migration_v9_to_v10 PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_migration_v9_to_v10 COMMAND test_migration_v9_to_v10)

# v10 → v11: the premade capture-overlay rules, seeded once.
add_executable(test_migration_v10_to_v11 config/migrations/test_migration_v10_to_v11.cpp)
target_link_libraries(test_migration_v10_to_v11
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_migration_v10_to_v11 COMMAND test_migration_v10_to_v11)

# v11 → v12: the style of the displays becomes the switch ShowOsd.
# Qt6::Gui for the QTEST_MAIN QGuiApplication the settings model reads under.
add_executable(test_migration_v11_to_v12 config/migrations/test_migration_v11_to_v12.cpp)
target_link_libraries(test_migration_v11_to_v12 PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_migration_v11_to_v12 COMMAND test_migration_v11_to_v12)

# Retired provider-default rule pruned from rules.json (finalizeV4Conversion cleanup).
add_executable(test_provider_default_cleanup config/test_provider_default_cleanup.cpp)
target_link_libraries(test_provider_default_cleanup
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_provider_default_cleanup COMMAND test_provider_default_cleanup)

# RuleStore — daemon-side rules.json persistence + mutation API.
add_executable(test_rule_store config/test_rule_store.cpp)
target_link_libraries(test_rule_store
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
add_test(NAME test_rule_store COMMAND test_rule_store)

# The golden test of the rule vocabulary: a rules file written before the
# vocabulary moved out of phosphor-rules, and what that tree resolved from it,
# through the store (daemon) and the pushed rule set (effect, settings).
add_executable(test_rules_golden config/test_rules_golden.cpp)
target_link_libraries(test_rules_golden
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorRules::PhosphorRules)
target_compile_definitions(test_rules_golden
    PRIVATE "PZ_RULES_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/config/rules-golden\"")
add_test(NAME test_rules_golden COMMAND test_rules_golden)

# ═══════════════════════════════════════════════════════════════════════════════
# daemon/ - Daemon-level Integration Tests (animation profile publication, etc.)
# ═══════════════════════════════════════════════════════════════════════════════
# Daemon-level publication contract: installMotionProfileTree registers the
# user's per-event timing under its owner tag, Settings publishes to the
# registry's `Global` path under the empty/direct owner, and a tree entry at
# `Global` is silently skipped (Settings wins on settings-driven paths).
# Mirrors the daemon's setupAnimationProfiles without constructing a real
# Daemon (which requires D-Bus + KWin binding - out of scope for unit tests).
add_executable(test_animation_profile_publication daemon/test_animation_profile_publication.cpp)
target_link_libraries(test_animation_profile_publication
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorAnimation::PhosphorAnimation)
add_test(NAME test_animation_profile_publication COMMAND test_animation_profile_publication)

# Startup Wayland-display guard (main.cpp). Pins resolveWaylandSocketPath()
# so an empty/unset WAYLAND_DISPLAY resolves to Qt's default "wayland-0" and
# the guard exits cleanly instead of letting QGuiApplication qFatal() →
# SIGABRT → core dump, and that PhosphorWayland::registerLayerShellPlugin()
# admits the WAYLAND_SOCKET-only session the guard admits. The test needs no
# display, and it has no QGuiApplication, because the function works only
# before one.
add_executable(test_wayland_session_check daemon/test_wayland_session_check.cpp)
target_link_libraries(test_wayland_session_check PRIVATE Qt6::Test Qt6::Core PhosphorWayland::PhosphorWayland)
add_test(NAME test_wayland_session_check COMMAND test_wayland_session_check)

# The daemon's answer to --help and --version (src/earlycommandline.h), and
# the accessibility of its windows after it. Header-only. The program has a
# main() of its own.
add_executable(test_early_command_line daemon/test_early_command_line.cpp)
target_link_libraries(test_early_command_line PRIVATE Qt6::Test Qt6::Gui Qt6::Quick)
add_test(NAME test_early_command_line COMMAND test_early_command_line)

# Strip-mode zone selector: pure hit-test classification (header-only
# helper, no QML scene) and the strip-card wire shape. The hit-test test
# links Qt6::Test + Qt6::Core only: the helper is header-only, and the
# directory-wide plasmazones/src include path (plasmazones/tests/CMakeLists.txt)
# reaches it without plasmazones_core. The serializer test links
# PhosphorScrollEngine explicitly for the snapshot value types — the
# transitive pull through plasmazones_core is coincidental, per the macro
# header's caveat.
add_executable(test_strip_selector_hittest daemon/test_strip_selector_hittest.cpp)
target_link_libraries(test_strip_selector_hittest PRIVATE Qt6::Test Qt6::Core)
add_test(NAME test_strip_selector_hittest COMMAND test_strip_selector_hittest)
add_executable(test_stripcard_serialize daemon/test_stripcard_serialize.cpp)
target_link_libraries(test_stripcard_serialize
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorScrollEngine::PhosphorScrollEngine)
add_test(NAME test_stripcard_serialize COMMAND test_stripcard_serialize)

# The daemon's in-process strip-preview payload (StripZones::zoneMapsForTiles),
# which the OSD strip card renders without crossing the bus. Its wire twin is
# covered by test_scrolling_adaptor; this pins the tab keys on THIS side so the
# two producers cannot drift into drawing a tabbed column differently.
add_executable(test_stripzones_tabkeys daemon/test_stripzones_tabkeys.cpp)
target_link_libraries(test_stripzones_tabkeys
    PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorEngine::PhosphorEngine
            PhosphorProtocol::PhosphorProtocol)
add_test(NAME test_stripzones_tabkeys COMMAND test_stripzones_tabkeys)

# Phase-5 SurfaceAnimator scope-prefix policy. Pins down the
# per-instance scope construction in osd.cpp / selector.cpp /
# snapassist.cpp so a divergence from the PhosphorRoles base scopePrefix
# doesn't silently fall back to the empty default config in release
# builds. Replaces the debug-only Q_ASSERT_X in createZoneSelectorWindow
# with a release-built check that covers every overlay role.
add_executable(test_overlay_scope_prefixes daemon/test_overlay_scope_prefixes.cpp)
target_link_libraries(test_overlay_scope_prefixes
    PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Quick PhosphorLayer::PhosphorLayer
            PhosphorShellPatterns::PhosphorShellPatterns
            PhosphorAnimation::PhosphorAnimation
            PhosphorOverlay::PhosphorOverlay)
add_test(NAME test_overlay_scope_prefixes COMMAND test_overlay_scope_prefixes)

# Snap-assist thumbnail provider: bounded LRU cache, monotonic URL
# generation, eviction-tied URL state. The provider is the engine runtime's,
# reached through plasmazones_core.
add_executable(test_snap_assist_thumbnail_provider
    daemon/test_snap_assist_thumbnail_provider.cpp
)
# PhosphorProtocol pulls in ServiceConstants.h's
# SnapAssistThumbnailCacheCapacity that the provider's CacheCapacity now
# resolves against - header-only constant, no .so coupling beyond the
# include path.
target_link_libraries(test_snap_assist_thumbnail_provider
    PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Quick PhosphorProtocol::PhosphorProtocol plasmazones_core)
add_test(NAME test_snap_assist_thumbnail_provider COMMAND test_snap_assist_thumbnail_provider)

# Autotile seed-order filter (EngineRuntime::seedAutotileOrderForScreen's admission
# predicate): minimized placeholders kept, live/durable floats dropped. The
# filter is the engine runtime's, reached through plasmazones_core.
add_executable(test_autotile_seed_filter
    daemon/test_autotile_seed_filter.cpp
)
target_link_libraries(test_autotile_seed_filter PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_autotile_seed_filter COMMAND test_autotile_seed_filter)

# Which engine owns a window (EngineRouting::windowEngineMode), the resolution
# the float reader / writer, the autotile-mode predicate and the synthesized
# slot id share. The engine runtime's, like the seed filter.
add_executable(test_engine_routing
    daemon/test_engine_routing.cpp
)
target_link_libraries(test_engine_routing PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_engine_routing COMMAND test_engine_routing)

# The daemon's screen-reshape bookkeeping (ScreenReshapeTracker): when a
# compositor pixel-size report applies, parks or is awaited, and the reshape
# records that keep a verdict from being absorbed or applied twice. The
# tracker is the engine runtime's, reached through plasmazones_core, with the
# FakePhysicalScreenSource: the admit cases run admitPixelSizeReport over a real
# ScreenManager's pending and accepted reports.
add_executable(test_screen_reshape_tracker
    daemon/test_screen_reshape_tracker.cpp
)
target_link_libraries(test_screen_reshape_tracker PRIVATE pz_test_fake_screens Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_screen_reshape_tracker COMMAND test_screen_reshape_tracker)

# The daemon's snapping gap-rule verdict record (SnapGapTracker): which screens
# a verdict move restates, and that a context switch, a screen add or removal
# and a repeat pass restate nothing. The engine runtime's, like the reshape
# tracker.
add_executable(test_snap_gap_tracker
    daemon/test_snap_gap_tracker.cpp
)
target_link_libraries(test_snap_gap_tracker PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_snap_gap_tracker COMMAND test_snap_gap_tracker)

# ShortcutManager is the engine runtime's, reached through plasmazones_core.
# The suites below link it through these two names, which once held its
# sources; the catalog was split out so the teardown suite need not carry it.
add_library(pz_test_shortcut_manager INTERFACE)
target_link_libraries(pz_test_shortcut_manager
    INTERFACE Qt6::Core Qt6::Gui plasmazones_core PhosphorShortcuts::PhosphorShortcuts)
add_library(pz_test_shortcut_catalog INTERFACE)
target_link_libraries(pz_test_shortcut_catalog
    INTERFACE Qt6::Core Qt6::Gui plasmazones_core PhosphorShortcuts::PhosphorShortcuts)

# Cheatsheet family compression. The test drives only the static
# compressCheatsheetFamilies helper, so no shortcut backend or Settings instance
# is constructed at runtime.
add_executable(test_cheatsheet_compression
    daemon/test_cheatsheet_compression.cpp
)
target_link_libraries(test_cheatsheet_compression PRIVATE pz_test_shortcut_manager pz_test_shortcut_catalog)
target_link_libraries(test_cheatsheet_compression
    PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core PhosphorShortcuts::PhosphorShortcuts)
add_test(NAME test_cheatsheet_compression COMMAND test_cheatsheet_compression)

# The layout picker shortcut toggles the picker (workspace#181): the close half
# of the handler (closeLayoutPickerOnPress), a second press, ten presses, and a
# press after Escape through DragResolver::cancelSnap.
add_executable(test_layout_picker_toggle daemon/test_layout_picker_toggle.cpp)
target_link_libraries(test_layout_picker_toggle PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_layout_picker_toggle COMMAND test_layout_picker_toggle)

# Shortcuts.Scrolling four-list parity (schema / registration / catalog /
# D-Bus registry). Same ShortcutManager sources as the suite above, and it
# drives a real ShortcutManager, so it needs a Settings instance and an
# injected backend at runtime.
add_executable(test_scrolling_shortcut_parity
    daemon/test_scrolling_shortcut_parity.cpp
)
target_link_libraries(test_scrolling_shortcut_parity PRIVATE pz_test_shortcut_manager pz_test_shortcut_catalog)
target_link_libraries(test_scrolling_shortcut_parity
    PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core PhosphorShortcuts::PhosphorShortcuts)
add_test(NAME test_scrolling_shortcut_parity COMMAND test_scrolling_shortcut_parity)

# UnifiedLayoutController is the engine runtime's, reached through
# plasmazones_core; the two suites below link it through this name.
add_library(pz_test_unified_layout_controller INTERFACE)
target_link_libraries(pz_test_unified_layout_controller INTERFACE Qt6::Core Qt6::Gui plasmazones_core)

# UnifiedLayoutController Templates (scrolling) semantics: the sentinel →
# template display-id substitution and applyEntry's capability-gated routing.
# The null-dependency construction (no ScreenManager / registry / engine)
# keeps it runnable headless.
add_executable(test_unified_layout_controller_scrolling
    daemon/test_unified_layout_controller_scrolling.cpp
)
target_link_libraries(test_unified_layout_controller_scrolling
    PRIVATE pz_test_unified_layout_controller Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_unified_layout_controller_scrolling COMMAND test_unified_layout_controller_scrolling)

# The generic None card on snapping/autotile contexts: presence + pinned-last
# in the picker list, the mode-preserving opt-out writes ("none" /
# "autotile:none"), and the display-id translation back to the card. Same
# controller library and null-dependency construction as the scrolling suite
# above.
add_executable(test_unified_layout_controller_none
    daemon/test_unified_layout_controller_none.cpp
)
# PhosphorZones and PhosphorLayoutApi named explicitly: the suite constructs
# LayoutRegistry / Layout / Zone and calls LayoutId directly, and this file's
# convention is that a target names what it uses rather than riding another
# target's PUBLIC link interface.
target_link_libraries(test_unified_layout_controller_none
    PRIVATE pz_test_unified_layout_controller Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
            PhosphorZones::PhosphorZones PhosphorLayoutApi::PhosphorLayoutApi)
add_test(NAME test_unified_layout_controller_none COMMAND test_unified_layout_controller_none)

# The picker, quick-slot and cycle presses with "Layout switches: This session
# only" (workspace#138): what each press stores in a LayoutSwitchScope, with
# the setting on and off, and that an apply outside a scope is saved.
add_executable(test_unified_layout_controller_session
    daemon/test_unified_layout_controller_session.cpp
)
target_link_libraries(test_unified_layout_controller_session
    PRIVATE pz_test_unified_layout_controller Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
            PhosphorZones::PhosphorZones PhosphorLayoutApi::PhosphorLayoutApi)
add_test(NAME test_unified_layout_controller_session COMMAND test_unified_layout_controller_session)

# Shortcut teardown contract (discussion #851): unregisterShortcuts() must not
# purge persistent bindings from the backend, and parking a switched-off
# family must go through IBackend::suspendShortcut, which releases the grab
# and keeps the persistent record, never through unregisterShortcut. Links
# pz_test_shortcut_manager like test_cheatsheet_compression, plus a backend
# injected via setBackendForTesting that records suspends apart from
# unregisters.
add_executable(test_shortcutmanager_teardown
    daemon/test_shortcutmanager_teardown.cpp
)
target_link_libraries(test_shortcutmanager_teardown PRIVATE pz_test_shortcut_manager)
target_link_libraries(test_shortcutmanager_teardown
    PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core PhosphorShortcuts::PhosphorShortcuts)
add_test(NAME test_shortcutmanager_teardown COMMAND test_shortcutmanager_teardown)

# Dynamic-workspaces shortcut surface: schema, registration, gating and
# catalog parity, the family gate, the focus-pair stock-chord park, the unbound
# slot fold, and the named-workspace adhoc chords. Drives a real
# ShortcutManager with an injected recording backend.
add_executable(test_workspace_shortcuts
    daemon/test_workspace_shortcuts.cpp
)
target_link_libraries(test_workspace_shortcuts PRIVATE pz_test_shortcut_manager pz_test_shortcut_catalog)
target_link_libraries(test_workspace_shortcuts
    PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core PhosphorShortcuts::PhosphorShortcuts)
add_test(NAME test_workspace_shortcuts COMMAND test_workspace_shortcuts)

# KWinWorkspaceHost's takeover of KWin's stock desktop-switch chords: backup,
# clear, restore, a hand re-bind kept, and a backend that cannot read them.
# The engine runtime's strings resolve in its own catalog (the built German and
# English .qm). Only where lrelease produced the catalog.
if(TARGET phosphor_engine_runtime_translations)
    set(_runtime_de_qm ${RUNTIME_QM_FILES})
    list(FILTER _runtime_de_qm INCLUDE REGEX "phosphor-engine-runtime_de\\.qm$")
    set(_runtime_en_qm ${RUNTIME_QM_FILES})
    list(FILTER _runtime_en_qm INCLUDE REGEX "phosphor-engine-runtime_en\\.qm$")
    p_add_test(test_runtime_translations daemon/test_runtime_translations.cpp)
    target_compile_definitions(test_runtime_translations PRIVATE
        RUNTIME_DE_QM="${_runtime_de_qm}" RUNTIME_EN_QM="${_runtime_en_qm}")
    add_dependencies(test_runtime_translations phosphor_engine_runtime_translations)
endif()

# plasmazonesd --help/--version must stay free of phosphorpaths.translations
# stderr noise and translate when LANGUAGE=de is set.
if(TARGET plasmazones_translations)
    add_executable(test_cli_translations daemon/test_cli_translations.cpp)
    target_link_libraries(test_cli_translations PRIVATE Qt6::Test Qt6::Core)
    target_compile_definitions(test_cli_translations PRIVATE
        PLASMAZONESD_BIN="$<TARGET_FILE:plasmazonesd>")
    add_dependencies(test_cli_translations
        plasmazonesd
        plasmazones_translations)
    add_test(NAME test_cli_translations COMMAND test_cli_translations)
endif()

add_executable(test_kwin_workspace_host
    daemon/test_kwin_workspace_host.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/kwinworkspacehost.cpp
)
target_link_libraries(test_kwin_workspace_host PRIVATE pz_test_shortcut_manager)
target_link_libraries(test_kwin_workspace_host
    PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::DBus plasmazones_core PhosphorShortcuts::PhosphorShortcuts)
add_test(NAME test_kwin_workspace_host COMMAND test_kwin_workspace_host)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - Layout Tests (core, zones)
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_layout_core core/layout/test_layout_core.cpp)
p_add_test(test_layout_zones core/layout/test_layout_zones.cpp)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - LayoutManager Tests (persistence, cycling, assignment)
# ═══════════════════════════════════════════════════════════════════════════════
# QTEST_MAIN constructing Settings, which reads the QGuiApplication palette,
# so Qt6::Gui is named (see test_settings_overlay_shader_tree).
add_executable(test_layoutmanager_persistence core/layout/test_layoutmanager_persistence.cpp)
target_link_libraries(test_layoutmanager_persistence PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_layoutmanager_persistence COMMAND test_layoutmanager_persistence)
p_add_test(test_layoutmanager_cycling core/layout/test_layoutmanager_cycling.cpp)
p_add_test(test_scrollingtemplate_store core/layout/test_scrollingtemplate_store.cpp)
# The scrolling-template schema is author-time only (no loader compiles it), so
# this target reads it straight out of phosphor-engine-libs' data tree and runs it through the
# same validator engine the runtime-gated schemas use. PhosphorZones is named
# per this file's convention: the test constructs ScrollingTemplate and drives
# ScrollingTemplateStore directly rather than reaching them through
# plasmazones_core.
target_link_libraries(test_scrollingtemplate_store PRIVATE PhosphorFsLoader::PhosphorFsLoader
                                                           PhosphorZones::PhosphorZones)

# data/whatsnew.json is consumed at runtime through the Qt resource, but the
# ordering invariant the settings dialog relies on (newest release first) is
# not something the schema can express, so this target reads the file straight
# out of the source tree and pins it there. Same shape as the
# scrolling-template schema test above.
p_add_test(test_whatsnew_data data/test_whatsnew_data.cpp)
target_link_libraries(test_whatsnew_data PRIVATE PhosphorFsLoader::PhosphorFsLoader)
target_compile_definitions(test_whatsnew_data PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")

# data/placement-hosts/plasmazones.json is installed for a settings module to
# read through PhosphorConfig::HostDirectory. It repeats by hand the host id the
# daemon records (PlasmaZones::PlacementHostId), the socket role
# (PhosphorPlacementIpc::SocketRole), the config file path
# (ConfigDefaults::configFilePath()), its version (ConfigSchemaVersion) and its
# capability tokens (PhosphorPlacementControlCore::HostCapability), so this
# target reads the file straight out of the source tree, runs it through
# PhosphorConfig::HostDescriptor::parse and compares each. Same shape as the
# whatsnew test above. PhosphorConfig, PhosphorPlacementIpc and
# PhosphorPlacementControlCore are named per this file's convention: the test
# calls them directly rather than reaching them through plasmazones_core.
p_add_test(test_placement_host_descriptor data/test_placement_host_descriptor.cpp)
target_link_libraries(test_placement_host_descriptor PRIVATE PhosphorConfig::PhosphorConfig
                                                             PhosphorPlacementIpc::PhosphorPlacementIpc
                                                             PhosphorPlacementControlCore::PhosphorPlacementControlCore)
target_compile_definitions(test_placement_host_descriptor PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")

# tools/ts-update.py, the merge step of update-ts: a catalog takes only real
# message changes, never the machine-dependent locations of a lupdate run.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME test_ts_update COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/test_ts_update.py)
    # tools/qml-i18n-stubs.py, which update-ts runs on the QML: the stub of
    # each i18n call, in the context of PhosphorI18n or in one that --context
    # names.
    add_test(NAME test_qml_i18n_stubs
             COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/test_qml_i18n_stubs.py)
    # tools/nested-kwin/run-nested.sh: the nested session bus, and every service
    # it starts, get the private environment of the session, never the user's
    # home, runtime directory, display or terminal. It runs the harness with a
    # stand-in compositor, so it needs no GPU and no build of the effect.
    add_test(NAME test_nested_kwin_environment
             COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/nested-kwin/test_run_nested.py)
    set_tests_properties(test_nested_kwin_environment PROPERTIES TIMEOUT 120)
    phosphor_apply_command_test_isolation(test_nested_kwin_environment)
    # tools/plasmazones-report.sh: plasmazonesctl discovery, error paths,
    # archive creation, and home-path redaction with stub binaries.
    add_test(NAME test_plasmazones_report
             COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/test_plasmazones_report.py)
    set_tests_properties(test_plasmazones_report PROPERTIES TIMEOUT 60)
    phosphor_apply_command_test_isolation(test_plasmazones_report)
endif()

# The other direction of the same contract. validate-json-schemas.py checks DATA
# against the shader schemas; nothing checked the schemas' own numeric bounds
# against the C++ constants they are meant to track, so every pass-budget or
# buffer-scale change was a hand edit across four files with no gate behind it.
# This target reads the committed schemas and compares each published bound to
# its constant. The contracts are header-only, but a header still needs its
# INCLUDE DIRECTORY, and the only Phosphor dirs p_add_test brings are the ones
# plasmazones_core exports: PhosphorAnimation, PhosphorShaders and PhosphorSurface
# are PUBLIC deps of it, PhosphorPointer is not. So the fourth contract has to be
# named here.
#
# Without this the file compiled on any machine with the libraries INSTALLED,
# because <PhosphorPointer/...> then resolves from the system prefix, and failed
# in every clean CI container. That is why a local pass proves nothing about a
# target's include hygiene when the headers it includes also ship to /usr/include.
p_add_test(test_shader_schema_bounds data/test_shader_schema_bounds.cpp)
target_link_libraries(test_shader_schema_bounds PRIVATE PhosphorPointer::PhosphorPointer)
# The four shader-family metadata schemas live in the phosphor-libs tier, not
# beside the plasmazones ones: phosphor-animation and phosphor-shaders compile
# them into Qt resources, so they sit with the libraries that consume them. Its
# own define, not a hop off P_SOURCE_DIR, so a later move fails the configure
# instead of emptying every QJsonObject this test reads.
target_compile_definitions(test_shader_schema_bounds PRIVATE
    "P_SHADER_SCHEMA_DIR=\"${phosphor-libs_SOURCE_DIR}/data/schemas\"")

# The animation and pointer packs that PlasmaZones ships, from the pinned
# phosphor-shader-packs tree, checked against the phosphor-animation and
# phosphor-pointer constants that depend on them. Both read the packs through
# PHOSPHOR_ANIMATION_PACKS_DIR and PHOSPHOR_POINTER_PACKS_DIR, and a missing
# directory fails the test.
#   test_builtin_animation_effects: each animation pack resolves by id, has
#                                   complete metadata and declares its class
#   test_pointer_shared_helper:     the entry prologue and the curve constants
#                                   agree with packs/pointer/shared
add_executable(test_builtin_animation_effects data/test_builtin_animation_effects.cpp)
target_link_libraries(test_builtin_animation_effects PRIVATE Qt6::Test Qt6::Core PhosphorAnimation::PhosphorAnimation
                                                             PhosphorFsLoader::PhosphorFsLoader)
add_test(NAME test_builtin_animation_effects COMMAND test_builtin_animation_effects)

add_executable(test_pointer_shared_helper data/test_pointer_shared_helper.cpp)
target_link_libraries(test_pointer_shared_helper PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorPointer::PhosphorPointer)
add_test(NAME test_pointer_shared_helper COMMAND test_pointer_shared_helper)

p_add_test(test_layoutmanager_assignment core/layout/test_layoutmanager_assignment.cpp)
# The AssignmentEntry-shape half of the suite above, split off at its P6 banner
# when the single file passed the 1150-line ceiling. Shares the same fixture.
p_add_test(test_layoutmanager_assignment_entry core/layout/test_layoutmanager_assignment_entry.cpp)
p_add_test(test_layoutmanager_default_synthesis core/layout/test_layoutmanager_default_synthesis.cpp)
# The shared fixture header holds a Q_OBJECT base class; AUTOMOC only scans
# headers listed as target sources, so every target must list it explicitly.
target_sources(test_layoutmanager_assignment PRIVATE core/layout/LayoutManagerAssignmentFixture.h)
target_sources(test_layoutmanager_assignment_entry PRIVATE core/layout/LayoutManagerAssignmentFixture.h)
target_sources(test_layoutmanager_default_synthesis PRIVATE core/layout/LayoutManagerAssignmentFixture.h)
p_add_test(test_layout_registry_cache core/layout/test_layout_registry_cache.cpp)

# A layout editor's save payload is schema-gated at the placement IPC boundary,
# so the shape a layout editor emits has to satisfy the layout schema. Pins both
# serialized forms of aspectRatioClass (numeric int, canonical string from
# Layout::toJson) against the schema that gates
# createLayoutFromJson/updateLayout, the type of the device-pixel unit flag
# (#1160), and the Layout::toJson round
# trip of fixed zones, in logical and in device pixels, back through that gate.
p_add_test(test_layout_schema_editor_shape core/layout/test_layout_schema_editor_shape.cpp)

# exportLayout / importLayout report their outcome rather than logging it and
# returning void, and the export writes atomically so a failure leaves the
# user's chosen destination alone.
p_add_test(test_layoutregistry_transfer core/layout/test_layoutregistry_transfer.cpp)

# A layout that copied another layout's zone ids gets ids of its own at load and import (F552).
p_add_test(test_layout_zone_ids core/layout/test_layout_zone_ids.cpp)

# Regression guard for the in-process dual-RuleStore data-loss race
# where Settings used to construct its own store pointed at the same file
# as the daemon's. Pins the share-via-borrow-ctor wiring in daemon.cpp.
# QTEST_MAIN constructing Settings, which reads the QGuiApplication palette,
# so Qt6::Gui is named (see test_settings_overlay_shader_tree).
add_executable(test_daemon_dual_store_race core/test_daemon_dual_store_race.cpp)
target_link_libraries(test_daemon_dual_store_race PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core)
add_test(NAME test_daemon_dual_store_race COMMAND test_daemon_dual_store_race)

# Cascade-fidelity proof for the window-rule context model — the priority
# formula reproduces the legacy zone-Assignment cascade.
add_executable(test_rule_cascade_fidelity core/test_rule_cascade_fidelity.cpp)
target_link_libraries(test_rule_cascade_fidelity
    PRIVATE Qt6::Test Qt6::Core PhosphorRules::PhosphorRules PhosphorZones::PhosphorZones plasmazones_core)
add_test(NAME test_rule_cascade_fidelity COMMAND test_rule_cascade_fidelity)

# Context-domain half of the cascade proof (gaps, orientation, active layout,
# tiling and scrolling params, exactContextEntry).
add_executable(test_rule_cascade_context core/test_rule_cascade_context.cpp)
target_link_libraries(test_rule_cascade_context
    PRIVATE Qt6::Test Qt6::Core PhosphorRules::PhosphorRules PhosphorZones::PhosphorZones plasmazones_core)
add_test(NAME test_rule_cascade_context COMMAND test_rule_cascade_context)

# The overlay / lock / mode-routing sections of the same context proof, split
# off at the overlay banner when the single file passed the 1150-line ceiling.
# Shares RuleCascadeFixture.h with the two targets above, which is a plain
# (non-Q_OBJECT) harness and so needs no target_sources entry.
add_executable(test_rule_cascade_overlay_lock core/test_rule_cascade_overlay_lock.cpp)
target_link_libraries(test_rule_cascade_overlay_lock
    PRIVATE Qt6::Test Qt6::Core PhosphorRules::PhosphorRules PhosphorZones::PhosphorZones plasmazones_core)
add_test(NAME test_rule_cascade_overlay_lock COMMAND test_rule_cascade_overlay_lock)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - Virtual Screen Tests (ID utilities, data model, PhosphorScreens::ScreenManager)
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_virtual_screen core/screens/test_virtual_screen.cpp)
p_add_test(test_virtual_screen_manager core/screens/test_virtual_screen_manager.cpp)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - Snap Assist Virtual Screen Tests (screensMatch, buildOccupiedZoneSet)
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_snap_assist_virtual core/snap/test_snap_assist_virtual.cpp)
target_link_libraries(test_snap_assist_virtual PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_snap_assist_virtual COMMAND test_snap_assist_virtual)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - LayerSurface + computeLayerSize Tests
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_layersurface core/wayland/test_layersurface.cpp)
target_link_libraries(test_layersurface PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::WaylandClientPrivate Wayland::Client plasmazones_core)
# PhosphorWayland private QPA headers + generated protocol headers
target_include_directories(test_layersurface PRIVATE
    ${phosphor-libs_SOURCE_DIR}/libs/phosphor-wayland/src                  # private QPA headers
    ${phosphor-libs_BINARY_DIR}/libs/phosphor-wayland                      # phosphorwayland_export.h
    ${phosphor-libs_BINARY_DIR}/libs/phosphor-wayland/generated-protocols  # wlr-layer-shell protocol header
)
add_test(NAME test_layersurface COMMAND test_layersurface)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - SinglePixelBuffer Tests
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_singlepixelbuffer core/wayland/test_singlepixelbuffer.cpp)
target_link_libraries(test_singlepixelbuffer PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorWayland::PhosphorWayland)
add_test(NAME test_singlepixelbuffer COMMAND test_singlepixelbuffer)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - IdleNotifier Tests
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_idlenotifier core/wayland/test_idlenotifier.cpp)
target_link_libraries(test_idlenotifier PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorWayland::PhosphorWayland)
add_test(NAME test_idlenotifier COMMAND test_idlenotifier)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - ToplevelDrag Tests
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_topleveldrag core/wayland/test_topleveldrag.cpp)
target_link_libraries(test_topleveldrag PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorWayland::PhosphorWayland)
add_test(NAME test_topleveldrag COMMAND test_topleveldrag)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - ForeignToplevel Tests (wlr-foreign-toplevel-management offscreen)
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_foreigntoplevel core/wayland/test_foreigntoplevel.cpp)
target_link_libraries(test_foreigntoplevel PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorWayland::PhosphorWayland)
add_test(NAME test_foreigntoplevel COMMAND test_foreigntoplevel)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - Zone Detection Tests (layout, service)
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_zone_detection_layout core/zones/test_zone_detection_layout.cpp)
p_add_test(test_zone_detector_overlap core/zones/test_zone_detector_overlap.cpp)

add_executable(test_zone_detection_service core/zones/test_zone_detection_service.cpp)
target_link_libraries(test_zone_detection_service PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_zone_detection_service COMMAND test_zone_detection_service)

# ═══════════════════════════════════════════════════════════════════════════════
# autotile/ - Per-Screen Config Tests
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_per_screen_config autotile/engine/test_per_screen_config.cpp)
target_link_libraries(test_per_screen_config PRIVATE PhosphorTileEngine::PhosphorTileEngine)
target_compile_definitions(test_per_screen_config PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")

# ═══════════════════════════════════════════════════════════════════════════════
# autotile/ - Navigation Controller Tests
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_navigation_controller autotile/navigation/test_navigation_controller.cpp)
target_link_libraries(test_navigation_controller PRIVATE PhosphorTileEngine::PhosphorTileEngine)
p_add_test(test_snap_cross_surface snap/test_snap_cross_surface.cpp)
p_add_test(test_span_targets snap/test_span_targets.cpp)
# Constructs a real SnapEngine, so the dependency is contractual, not the
# coincidental transitive pull through plasmazones_core. Scope: the
# SnapEngineTestFixture consumers link PhosphorSnapEngine and the autotile/
# suites that construct an AutotileEngine link PhosphorTileEngine
# (test_screen_mode_router and test_drag_policy cite this rationale). Targets
# that build an engine by hand outside those two groups, such as the
# window-tracking and WindowTrackingAdaptor suites and
# test_snap_unfloat_fallback, still ride the transitive pull.
target_link_libraries(test_span_targets PRIVATE PhosphorSnapEngine::PhosphorSnapEngine)
p_add_test(test_snap_state_class_mutation snap/test_snap_state_class_mutation.cpp)

# Cross-surface navigation exercises cross-output handoff, which needs real
# output geometry — link the FakePhysicalScreenSource (like the WTA tests).
add_executable(test_navigation_cross_surface
               autotile/navigation/test_navigation_cross_surface.cpp
               # Q_OBJECT fake — listed so AUTOMOC generates its metaobject.
               helpers/AutotileFakes.h)
target_link_libraries(test_navigation_cross_surface PRIVATE pz_test_fake_screens)
# QTEST_MAIN expands to a QGuiApplication main whenever QT_GUI_LIB is
# defined, which here would otherwise arrive only through plasmazones_core's
# transitive Qt6::Gui — coincidental, not contractual (the same reason
# test_scrolling_settings links Gui explicitly above).
target_link_libraries(test_navigation_cross_surface PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
                                                            PhosphorTileEngine::PhosphorTileEngine)
add_test(NAME test_navigation_cross_surface COMMAND test_navigation_cross_surface)

# Real-retile cross-output test: drives the actual tile pipeline, so it needs
# the FakePhysicalScreenSource AND the bundled Luau algorithms (P_SOURCE_DIR).
add_executable(test_navigation_retile
               autotile/navigation/test_navigation_retile.cpp)
target_link_libraries(test_navigation_retile PRIVATE pz_test_fake_screens)
target_compile_definitions(test_navigation_retile PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
target_link_libraries(test_navigation_retile PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                     PhosphorTileEngine::PhosphorTileEngine)
add_test(NAME test_navigation_retile COMMAND test_navigation_retile)

add_executable(test_autotile_focus_retile
               autotile/behavior/test_autotile_focus_retile.cpp)
target_link_libraries(test_autotile_focus_retile PRIVATE pz_test_fake_screens)
target_compile_definitions(test_autotile_focus_retile PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
target_link_libraries(test_autotile_focus_retile PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                         PhosphorTileEngine::PhosphorTileEngine)
add_test(NAME test_autotile_focus_retile COMMAND test_autotile_focus_retile)

add_executable(test_autotile_maximize
               autotile/behavior/test_autotile_maximize.cpp)
target_link_libraries(test_autotile_maximize PRIVATE pz_test_fake_screens)
target_compile_definitions(test_autotile_maximize PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
target_link_libraries(test_autotile_maximize PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                     PhosphorTileEngine::PhosphorTileEngine)
add_test(NAME test_autotile_maximize COMMAND test_autotile_maximize)

add_executable(test_autotile_single_window
               autotile/behavior/test_autotile_single_window.cpp)
target_link_libraries(test_autotile_single_window PRIVATE pz_test_fake_screens)
target_compile_definitions(test_autotile_single_window PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
target_link_libraries(test_autotile_single_window PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                          PhosphorTileEngine::PhosphorTileEngine)
add_test(NAME test_autotile_single_window COMMAND test_autotile_single_window)

# ═══════════════════════════════════════════════════════════════════════════════
# autotile/ - Engine Settings Tests (replaces deleted test_settings_bridge)
# ═══════════════════════════════════════════════════════════════════════════════
# QTEST_MAIN constructing Settings, which reads the QGuiApplication palette,
# so Qt6::Gui is named (see test_settings_overlay_shader_tree).
add_executable(test_engine_settings autotile/engine/test_engine_settings.cpp)
target_link_libraries(test_engine_settings PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
                                                   PhosphorTileEngine::PhosphorTileEngine)
add_test(NAME test_engine_settings COMMAND test_engine_settings)
target_compile_definitions(test_engine_settings PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")

# ═══════════════════════════════════════════════════════════════════════════════
# ui/ - Zone Shader Item Tests - need Qt6::Quick + PhosphorZoneRendering::PhosphorZoneRendering
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_zone_shader_item ui/zones/test_zone_shader_item.cpp)
target_link_libraries(test_zone_shader_item PRIVATE Qt6::Test Qt6::Core Qt6::Quick Qt6::GuiPrivate PhosphorZoneRendering::PhosphorZoneRendering)
add_test(NAME test_zone_shader_item COMMAND test_zone_shader_item)

# Pins the shared ZonePreview's per-zone vs whole-card highlight split. The
# zone selector's hit-tested `selectedZoneIndex` is only observable if the
# singled-out zone renders differently from its siblings, while the picker / OSD
# consumers rely on card-level state lighting every zone. Both halves live in
# one expression, so a regression in either is silent at runtime.
# Phosphor.Components imports org.phosphor.animation, so the three QML tests
# below link its module too (the daemon and the apps link it themselves).
add_executable(test_zone_preview_highlight ui/zones/test_zone_preview_highlight.cpp)
target_link_libraries(test_zone_preview_highlight PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick PhosphorComponentsQmlplugin PhosphorDesignQmlplugin PhosphorAnimation::PhosphorAnimation PhosphorAnimationQmlplugin)
add_test(NAME test_zone_preview_highlight COMMAND test_zone_preview_highlight)

# Component-load canary for the shared QML modules PlasmaZones links:
# "X is not a type" at app runtime hides the nested cause; this fails with the
# real error instead. ZoneShaderRenderer comes through the
# org.phosphor.zonerendering STATIC plugin, the link the daemon and the
# settings app use. The SurfaceDecoration
# item tests moved with the host to phosphor-surface-quick's
# test_surfaceshaderitem; one slot here still instantiates it through the
# org.phosphor.surface STATIC plugin link, the composition the daemon and the
# settings app rely on, so that link is pinned from this tier too.
add_executable(test_shared_module_load ui/test_shared_module_load.cpp)
target_link_libraries(test_shared_module_load PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick PhosphorComponentsQmlplugin PhosphorDesignQmlplugin PhosphorAnimation::PhosphorAnimation PhosphorAnimationQmlplugin PhosphorZoneRendering::PhosphorZoneRenderingQml PhosphorZoneRenderingQmlplugin PhosphorSurfaceQuick::PhosphorSurfaceQuickQml PhosphorSurfaceQuickQmlplugin)
add_test(NAME test_shared_module_load COMMAND test_shared_module_load)

# A zone highlight change animates in place: the daemon re-stamps each overlay
# slot's zone list on every highlight change, and the zone delegates must
# survive that write or their Behavior animations never run. Loads the overlay
# QML from the resources of the linked PhosphorEngineRuntime (through
# plasmazones_core), the copy that the daemon loads.
add_executable(test_zone_overlay_highlight_motion ui/zones/test_zone_overlay_highlight_motion.cpp)
target_link_libraries(test_zone_overlay_highlight_motion PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick plasmazones_core PhosphorComponentsQmlplugin PhosphorDesignQmlplugin PhosphorAnimation::PhosphorAnimation PhosphorAnimationQmlplugin PhosphorZoneRendering::PhosphorZoneRenderingQml PhosphorZoneRenderingQmlplugin)
add_test(NAME test_zone_overlay_highlight_motion COMMAND test_zone_overlay_highlight_motion)

# The interface font reaches the QML engine of the overlays, and the engine and
# the application font of the settings app. The presentation host of the daemon
# compiles into the test. No GPU runs.
find_package(Vulkan REQUIRED)
add_executable(test_interface_font
    ui/test_interface_font.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/kwinsurfacepresentation.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/rendering/dmabuffencewaiter.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/rendering/dmabuftextureprovider.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/rendering/vulkansupport.cpp
)
target_include_directories(test_interface_font PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_link_libraries(test_interface_font PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Qml Qt6::Quick Qt6::GuiPrivate Vulkan::Vulkan plasmazones_core PhosphorDesign::PhosphorDesignQml PhosphorDesignQmlplugin)
add_test(NAME test_interface_font COMMAND test_interface_font)

# Pins the C++/QML contract the zone selector's cursor hit test depends on:
# zone delegates discoverable by objectName, exposing their model index, with
# rendered geometry that tracks LayoutCard's aspect-ratio letterboxing. All of
# it fails silently at runtime — the highlight just stops following the cursor.
add_executable(test_zone_selector_hit_geometry ui/zones/test_zone_selector_hit_geometry.cpp)
target_link_libraries(test_zone_selector_hit_geometry PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick PhosphorComponentsQmlplugin PhosphorDesignQmlplugin PhosphorAnimation::PhosphorAnimation PhosphorAnimationQmlplugin plasmazones_core)
add_test(NAME test_zone_selector_hit_geometry COMMAND test_zone_selector_hit_geometry)

add_executable(test_shader_node_teardown ui/zones/test_shader_node_teardown.cpp)
# GuiPrivate: ShaderNodeRhi.h includes <rhi/qrhi.h>, a private Qt Gui header.
target_link_libraries(test_shader_node_teardown PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Quick Qt6::GuiPrivate
                                                PhosphorRendering::PhosphorRendering)
add_test(NAME test_shader_node_teardown COMMAND test_shader_node_teardown)

# The cross-item QML binding contract: a Binding element wipes the image a
# shader item takes through a QVariant property, so one slot sweeps every
# shipping .qml under plasmazones/src (P_SOURCE_DIR) for that shape. The
# SurfaceShaderItem unit tests live with the item in phosphor-surface-quick;
# this links its C++ library only for the item's metaobject and the wipe
# demonstration. Qt6::Qml as well as Quick: the demonstrations run a real QML
# binding, the only shape that reproduces the silent write failure.
add_executable(test_shader_item_qml_bindings ui/zones/test_shader_item_qml_bindings.cpp)
target_link_libraries(test_shader_item_qml_bindings PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::GuiPrivate PhosphorZoneRendering::PhosphorZoneRendering PhosphorSurfaceQuick::PhosphorSurfaceQuick)
# P_SURFACE_QUICK_QML_DIR and P_PLACEMENT_SETTINGS_QML_DIR as well as
# P_SOURCE_DIR: the guarded properties are declared on ShaderEffect and their
# hosts are spread across tiers. SurfaceDecoration.qml of phosphor-libs is the
# file the silent-Binding regression this test exists for lived in, and the
# settings pages of phosphor-engine-libs hold the shader browser and the
# decoration previews. It reads that QML from the pinned trees, without a
# build dependency on them.
target_compile_definitions(test_shader_item_qml_bindings PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
                                                                 "P_SURFACE_QUICK_QML_DIR=\"${phosphor-libs_SOURCE_DIR}/libs/phosphor-surface-quick/qml\""
                                                                 "P_PLACEMENT_SETTINGS_QML_DIR=\"${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-placement-settings/qml\"")
add_test(NAME test_shader_item_qml_bindings COMMAND test_shader_item_qml_bindings)

# Pure-data byte-layout test for the zone UBO extension. No GPU / scene graph
# required - guards against silent C++/GLSL UBO drift after a struct refactor.
add_executable(test_zone_uniform_extension ui/zones/test_zone_uniform_extension.cpp)
target_link_libraries(test_zone_uniform_extension PRIVATE Qt6::Test Qt6::Core Qt6::GuiPrivate PhosphorZoneRendering::PhosphorZoneRendering)
# layout_matchesGlslUboDeclaration parses the real packs/overlay/shared/common.glsl,
# so the C++ struct is pinned to the declaration the packs actually compile against
# rather than only to itself.
target_compile_definitions(test_zone_uniform_extension PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME test_zone_uniform_extension COMMAND test_zone_uniform_extension)

# Bake-check the VERTEX stage of every animation pack (plus
# shared/animation.vert) against ShaderCompiler so a qsb-incompatible source
# change (e.g. accidentally re-introducing default-block uniforms in
# #version 450) fails CI instead of silently breaking the daemon's
# overlay-surface animation path. Pinned by the canonical UBO declaration in
# packs/animation/shared/animation_uniforms.glsl. Compositor-only packs bake
# here too — the shared includes carry UBO branches, so every vert compiles
# under the strict SPIR-V target. Their kwin-dialect variant is compiled
# headlessly by the shader_validate_animations gate, which shells out to
# glslang, and additionally by test_animation_shader_kwin_bake where a
# desktop-GL 4.5 context exists (it QSKIPs headless). Fragment-stage coverage
# lives in test_animation_shader_preamble_bake.
add_executable(test_animation_shader_bake ui/shaders/test_animation_shader_bake.cpp)
target_link_libraries(test_animation_shader_bake PRIVATE Qt6::Test Qt6::Core Qt6::GuiPrivate Qt6::ShaderToolsPrivate PhosphorAnimation::PhosphorAnimation PhosphorRendering::PhosphorRendering PhosphorShaders::PhosphorShaders)
target_compile_definitions(test_animation_shader_bake PRIVATE "PLASMAZONES_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}/plasmazones\"")
add_test(NAME test_animation_shader_bake COMMAND test_animation_shader_bake)

# Pins ShaderIncludeResolver's #line bracketing + source-string legend so a
# glslang / driver diagnostic maps back to the author's file:line instead of a
# line in the flattened include blob.
add_executable(test_shader_include_resolver ui/shaders/test_shader_include_resolver.cpp)
target_link_libraries(test_shader_include_resolver PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorShaders::PhosphorShaders)
add_test(NAME test_shader_include_resolver COMMAND test_shader_include_resolver)

# Pins the T1.4 entry-point harness: main()/entry-function detection
# (comment-stripped, definition-not-call) and composeEntryPoint dispatch
# (author main() wins, else wrap the first matching entry, else pass through).
add_executable(test_shader_entry_point ui/shaders/test_shader_entry_point.cpp)
target_link_libraries(test_shader_entry_point PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorShaders::PhosphorShaders)
add_test(NAME test_shader_entry_point COMMAND test_shader_entry_point)

# End-to-end: an entry-only zone shader (author writes only pZone/pImage)
# assembles through the harness scaffold and bakes against the real zone UBO,
# and a traditional main() pack is passed through unchanged (T1.4 scope B).
# Named _bake: it bakes against PlasmaZones' bundled overlay packs, beside
# phosphor-engine-libs' own test_zone_entry_scaffold for the scaffold alone.
add_executable(test_zone_entry_scaffold_bake ui/zones/test_zone_entry_scaffold_bake.cpp)
target_link_libraries(test_zone_entry_scaffold_bake PRIVATE Qt6::Test Qt6::Core Qt6::GuiPrivate Qt6::ShaderToolsPrivate PhosphorZoneRendering::PhosphorZoneRendering PhosphorRendering::PhosphorRendering PhosphorShaders::PhosphorShaders)
target_compile_definitions(test_zone_entry_scaffold_bake PRIVATE "PLASMAZONES_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}/plasmazones\"")
add_test(NAME test_zone_entry_scaffold_bake COMMAND test_zone_entry_scaffold_bake)

# Pins the source transforms in PhosphorShaders/ShaderParamPreamble.h:
# buildParamPreamble's generated `#define p_<id> <accessor>` block
# (declaration-order auto-slotting that must match the lane the runtime uploads
# to, independent scalar/color/image pools, skip-don't-break on bad input), the
# #version finder and splice with their dialect-proof #line re-anchor, the
# compositor's define block, varying-location strip and kwinCompositorSource,
# KWin's own rewrites for the offline gates, and the zone parser's pack-path
# containment.
add_executable(test_shader_param_preamble ui/shaders/test_shader_param_preamble.cpp)
target_link_libraries(test_shader_param_preamble PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorShaders::PhosphorShaders)
add_test(NAME test_shader_param_preamble COMMAND test_shader_param_preamble)

# End-to-end: every built-in animation shader must still bake
# once its generated `#define p_<id> ...` preamble is spliced in — proving the
# generated accessors compile against the real animation UBO. Compositor-only
# packs bake here too under the UBO branch. The shader_validate_animations
# gate compiles their kwin-dialect variant headlessly through glslang, and
# test_animation_shader_kwin_bake covers it again where a desktop-GL 4.5
# context exists (it QSKIPs headless).
add_executable(test_animation_shader_preamble_bake ui/shaders/test_animation_shader_preamble_bake.cpp)
target_link_libraries(test_animation_shader_preamble_bake PRIVATE Qt6::Test Qt6::Core Qt6::GuiPrivate Qt6::ShaderToolsPrivate PhosphorAnimation::PhosphorAnimation PhosphorRendering::PhosphorRendering PhosphorShaders::PhosphorShaders)
target_compile_definitions(test_animation_shader_preamble_bake PRIVATE "PLASMAZONES_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}/plasmazones\"")
add_test(NAME test_animation_shader_preamble_bake COMMAND test_animation_shader_preamble_bake)

# Bakes the KWIN-PATH variant (#define PHOSPHOR_KWIN) of every animation pack
# through a real offscreen OpenGL context — the branch qsb/SPIR-V rejects and the
# daemon preamble bake therefore never compiles. Catches GLSL errors in the KWin
# branch (getFromColor/getToColor, surfaceColor's kwin flip, customColors/iFrame
# usage) at the packs' own #version 450. KWin's own dialects (GLSL 140, GLSL ES
# 300) and the vertex-to-fragment link are the shader_validate_animations gate's,
# which runs headless. Skips when no desktop-GL >= 4.5 context is available
# (headless CI).
add_executable(test_animation_shader_kwin_bake ui/shaders/test_animation_shader_kwin_bake.cpp)
target_link_libraries(test_animation_shader_kwin_bake PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorAnimation::PhosphorAnimation PhosphorShaders::PhosphorShaders)
target_compile_definitions(test_animation_shader_kwin_bake PRIVATE "PLASMAZONES_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}/plasmazones\"")
# revealmask.h, the reveal mask of the Revealed Focused mode, which the bake splices.
target_include_directories(test_animation_shader_kwin_bake PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_animation_shader_kwin_bake COMMAND test_animation_shader_kwin_bake)

# The direction of a window-morph leg on the KWin path: the texcoord define
# that offscreenorientation.h chooses for the running KWin draws a move up as a
# move up (PlasmaZones#110). Draws through a real offscreen OpenGL context and
# QSKIPs without a desktop GL 4.5 one, like the bake above.
add_executable(test_window_morph_direction ui/shaders/test_window_morph_direction.cpp)
target_link_libraries(test_window_morph_direction PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorAnimation::PhosphorAnimation PhosphorShaders::PhosphorShaders)
target_include_directories(test_window_morph_direction PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_window_morph_direction COMMAND test_window_morph_direction)

# The pointer twin: bakes the KWIN-PATH variant of every pointer pack (main
# fragment with its preamble, buffer passes without one, and the compositor's
# own vertex stage) through a real offscreen OpenGL context. Every pointer
# pack ships on that branch while the preview bake only covers the Qt-RHI
# one, and the two dialects declare different identifiers. Skips when no
# desktop-GL >= 4.5 context is available; an empty pack discovery FAILS.
add_executable(test_pointer_shader_kwin_bake ui/shaders/test_pointer_shader_kwin_bake.cpp)
target_link_libraries(test_pointer_shader_kwin_bake PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorPointer::PhosphorPointer PhosphorShaders::PhosphorShaders)
target_compile_definitions(test_pointer_shader_kwin_bake PRIVATE "PLASMAZONES_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}/plasmazones\"")
add_test(NAME test_pointer_shader_kwin_bake COMMAND test_pointer_shader_kwin_bake)

# DRAWS every bundled strip pack through the KWin-path variant the strip
# pass links (fragment assembled as striptransitionshader.cpp does, linked
# against the pass's quad vertex stage) over a synthetic uStrip / uBelow
# capture pair, and checks the pass's three contracts: identity at zero
# motion, an untouched wallpaper in the gap, and no hole beside a column
# edge under motion. The bake above only compiles. Skips without a
# desktop-GL >= 4.5 context. Gated with the effect tree, like
# test_transition_pass_pure below (whose block also creates the
# PkgConfig::TestEpoxy target this links; a `::` target name resolves at
# generate time, so the later creation is fine).
if(PLASMAZONES_USE_KDE_FRAMEWORKS AND PLASMAZONES_BUILD_KWIN_EFFECT)
    # The effect's compositor-free code, linked from its static library with a
    # fake compositor (phosphor-works-archive/workspace#26): the claim ledger's
    # releases, and the strip retire's selection.
    add_executable(test_claim_ledger ui/effect/test_claim_ledger.cpp)
    target_link_libraries(test_claim_ledger PRIVATE Qt6::Test Qt6::Core plasmazones_effect_claims)
    add_test(NAME test_claim_ledger COMMAND test_claim_ledger)
    add_executable(test_chord_button_hold ui/effect/test_chord_button_hold.cpp)
    target_link_libraries(test_chord_button_hold PRIVATE Qt6::Test Qt6::Core plasmazones_effect_claims)
    add_test(NAME test_chord_button_hold COMMAND test_chord_button_hold)
    add_executable(test_touchpad_gesture_filter ui/effect/test_touchpad_gesture_filter.cpp)
    target_link_libraries(test_touchpad_gesture_filter PRIVATE Qt6::Test Qt6::Core plasmazones_effect_claims)
    add_test(NAME test_touchpad_gesture_filter COMMAND test_touchpad_gesture_filter)
    add_executable(test_strip_retire ui/effect/test_strip_retire.cpp)
    target_link_libraries(test_strip_retire PRIVATE Qt6::Test Qt6::Core plasmazones_effect_claims)
    add_test(NAME test_strip_retire COMMAND test_strip_retire)

    add_executable(test_strip_pack_contract ui/shaders/test_strip_pack_contract.cpp)
    target_include_directories(test_strip_pack_contract PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
    target_link_libraries(test_strip_pack_contract PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorAnimation::PhosphorAnimation PhosphorShaders::PhosphorShaders PkgConfig::TestEpoxy)
    target_compile_definitions(test_strip_pack_contract PRIVATE "PLASMAZONES_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}/plasmazones\"")
    add_test(NAME test_strip_pack_contract COMMAND test_strip_pack_contract)
endif()

# End-to-end: an entry-only animation shader (author writes only pTransition,
# or pIn+pOut) assembles through the harness scaffold and bakes against the
# real animation UBO; lone pIn falls through; traditional main() passes (T1.5).
add_executable(test_animation_entry_scaffold ui/shaders/test_animation_entry_scaffold.cpp)
target_link_libraries(test_animation_entry_scaffold PRIVATE Qt6::Test Qt6::Core Qt6::GuiPrivate Qt6::ShaderToolsPrivate PhosphorAnimation::PhosphorAnimation PhosphorRendering::PhosphorRendering PhosphorShaders::PhosphorShaders)
target_compile_definitions(test_animation_entry_scaffold PRIVATE "PLASMAZONES_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}/plasmazones\"")
add_test(NAME test_animation_entry_scaffold COMMAND test_animation_entry_scaffold)

# Cross-checks that every animation shader's `#define <paramId>
# customParams[N].xyzw` (or customColors[N]) line agrees with the
# allocation order an in-order walk of metadata.json's `parameters[]`
# array would produce - i.e. the same allocation rule
# AnimationShaderRegistry::translateAnimationParams uses at runtime.
# Catches author-side wiring drift at CI time so a misordered pack
# can't ship and silently deliver wrong values.
add_executable(test_animation_shader_param_wiring ui/shaders/test_animation_shader_param_wiring.cpp)
target_link_libraries(test_animation_shader_param_wiring PRIVATE Qt6::Test Qt6::Core)
target_compile_definitions(test_animation_shader_param_wiring PRIVATE "PLASMAZONES_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}/plasmazones\"")
add_test(NAME test_animation_shader_param_wiring COMMAND test_animation_shader_param_wiring)

# Pure-geometry test for the kwin-effect's anchor-uniform branch
# (ShaderInternal::computeAnchorUniforms) — pins anchor-extent vs
# surface-extent (fboExtent: "surface") iResolution/iAnchorPosInFbo math.
add_executable(test_anchor_uniforms ui/effect/test_anchor_uniforms.cpp)
target_link_libraries(test_anchor_uniforms PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorAnimation::PhosphorAnimation)
# Resolve <plasmazoneseffect/shader_internal.h> without a brittle relative
# path, and let CMake track the header as a dependency of the test.
target_include_directories(test_anchor_uniforms PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_anchor_uniforms COMMAND test_anchor_uniforms)

# Pure-timing test for the compositor's shader clock
# (ShaderInternal::resolveTransitionLifetimeMs / easeProgress) — pins the
# duration envelope (the only bound on a hand-edited profile or an undamped
# spring), the stateless/stateful split, the dt cap, the peek contract, and the
# deliberate overshoot passthrough. Same header-only reach as the anchor test.
add_executable(test_shader_timing ui/effect/test_shader_timing.cpp)
target_link_libraries(test_shader_timing PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorAnimation::PhosphorAnimation)
target_include_directories(test_shader_timing PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_shader_timing COMMAND test_shader_timing)


# Pure-logic test for the instant snap-restore pick
# (handlers/instantrestoredecisions.h): an opener applies only the newest
# entry saved on its own output, never one on another monitor, and nothing
# on an engine-managed screen. Same header-only reach.
add_executable(test_instant_restore_decisions ui/effect/test_instant_restore_decisions.cpp)
target_link_libraries(test_instant_restore_decisions PRIVATE Qt6::Test Qt6::Core PhosphorIdentity::PhosphorIdentity)
target_include_directories(test_instant_restore_decisions PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_instant_restore_decisions COMMAND test_instant_restore_decisions)

# What the effect does after the unfloat that ends a minimize
# (handlers/unfloatdecisions.h). Same header-only reach.
add_executable(test_unfloat_decisions ui/effect/test_unfloat_decisions.cpp)
target_link_libraries(test_unfloat_decisions PRIVATE Qt6::Test Qt6::Core PhosphorIdentity::PhosphorIdentity)
target_include_directories(test_unfloat_decisions PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_unfloat_decisions COMMAND test_unfloat_decisions)

# The state of a window at each departure of its output
# (handlers/evacueerecords.h). Same header-only reach.
add_executable(test_evacuee_records ui/effect/test_evacuee_records.cpp)
target_link_libraries(test_evacuee_records PRIVATE Qt6::Test Qt6::Core)
target_include_directories(test_evacuee_records PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_evacuee_records COMMAND test_evacuee_records)

# The gate of the covered and revealed modes of the Focused animation setting
# (plasmazoneseffect/raisedecisions.h). It decides whether a restack brought a
# window to the front over a window that covered it, and pairs that raise with
# the focus change. Same header-only reach.
add_executable(test_raise_decisions ui/effect/test_raise_decisions.cpp)
target_link_libraries(test_raise_decisions PRIVATE Qt6::Test Qt6::Core)
target_include_directories(test_raise_decisions PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_raise_decisions COMMAND test_raise_decisions)

# The reveal mask of the Revealed Focused mode (plasmazoneseffect/revealmask.h)
# compiles in KWin's GLSL ES 3.00 and GLSL 1.40 dialects, through glslang, with
# no OpenGL context. covers.glsl of the packs compiles there too, and with the
# uniform block.
add_executable(test_reveal_mask_glsl ui/effect/test_reveal_mask_glsl.cpp)
target_link_libraries(test_reveal_mask_glsl PRIVATE Qt6::Test Qt6::Core PhosphorAnimation::PhosphorAnimation)
target_include_directories(test_reveal_mask_glsl PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_reveal_mask_glsl COMMAND test_reveal_mask_glsl)
phosphor_put_glslang_on_test_path(test_reveal_mask_glsl)

# The color conversion of the packs (plasmazoneseffect/finalizecolor.h) compiles
# in the same dialects, and on an HDR output it keeps a glow above white. The
# second part runs the block in an offscreen OpenGL context and QSKIPs without
# a desktop GL 3.3 one.
add_executable(test_finalize_color_glsl ui/effect/test_finalize_color_glsl.cpp)
target_link_libraries(test_finalize_color_glsl PRIVATE Qt6::Test Qt6::Core Qt6::Gui)
target_include_directories(test_finalize_color_glsl PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_finalize_color_glsl COMMAND test_finalize_color_glsl)
phosphor_put_glslang_on_test_path(test_finalize_color_glsl)

# The absolute rect of a virtual screen (plasmazoneseffect/virtualscreengeometry.h):
# edges rounded, re-derived when its output moves (F806). Same header-only reach,
# plus PhosphorScreens::Core for the daemon's VirtualScreenDef::absoluteGeometry,
# which the cut is compared against.
add_executable(test_virtual_screen_geometry ui/effect/test_virtual_screen_geometry.cpp)
target_link_libraries(test_virtual_screen_geometry PRIVATE Qt6::Test Qt6::Core PhosphorScreens::Core)
target_include_directories(test_virtual_screen_geometry PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_virtual_screen_geometry COMMAND test_virtual_screen_geometry)


# The effect's per-window command stamps (plasmazoneseffect/effect_state.h): a
# daemon loss supersedes every deferred apply at once, and a command that sets
# no rect carries an owed stale-ack answer (F1115), never a voided one (F1131).
# Header-only reach.
add_executable(test_command_stamps ui/effect/test_command_stamps.cpp)
target_link_libraries(test_command_stamps PRIVATE Qt6::Test Qt6::Core PhosphorCompositor::PhosphorCompositor)
target_include_directories(test_command_stamps PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_command_stamps COMMAND test_command_stamps)


# The decoration surfaces that the effect registers (decoration_surfaces.h),
# and their resolution against the old fixed table of phosphor-surface.
add_executable(test_effect_decoration_surfaces ui/effect/test_effect_decoration_surfaces.cpp)
target_link_libraries(test_effect_decoration_surfaces PRIVATE Qt6::Test Qt6::Core PhosphorSurface::PhosphorSurface
                                                              PhosphorEngine::PhosphorEngine)
target_include_directories(test_effect_decoration_surfaces PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect
                                                                   ${CMAKE_CURRENT_SOURCE_DIR}/config/settings)
add_test(NAME test_effect_decoration_surfaces COMMAND test_effect_decoration_surfaces)


# The verdict of the effect's Wayland tile-resize nudge (waylandnudgedecisions.h).
add_executable(test_wayland_nudge_decisions ui/effect/test_wayland_nudge_decisions.cpp)
target_link_libraries(test_wayland_nudge_decisions PRIVATE Qt6::Test Qt6::Core)
target_include_directories(test_wayland_nudge_decisions PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_wayland_nudge_decisions COMMAND test_wayland_nudge_decisions)

# The answers of the daemon to a dma-buf thumbnail (dmabufthumbnaildecisions.h):
# only a refusal counts toward the switch to raw pixels, never notReady.
add_executable(test_dmabuf_thumbnail_decisions ui/effect/test_dmabuf_thumbnail_decisions.cpp)
target_link_libraries(test_dmabuf_thumbnail_decisions PRIVATE Qt6::Test Qt6::Core)
target_include_directories(test_dmabuf_thumbnail_decisions PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_dmabuf_thumbnail_decisions COMMAND test_dmabuf_thumbnail_decisions)

# KWin effect placement role socket path resolution (placementsocketpath.h):
# honors PHOSPHOR_PLACEMENT_SOCKET, then KWin::waylandServer()->socketName(),
# and falls back to roleSocketPath() only when no server socket name exists.
add_executable(test_placement_socket_path ui/effect/test_placement_socket_path.cpp)
target_link_libraries(test_placement_socket_path PRIVATE Qt6::Test Qt6::Core PhosphorIpc::PhosphorIpcCore
                                                         PhosphorPlacementIpc::PhosphorPlacementIpc)
target_include_directories(test_placement_socket_path PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_placement_socket_path COMMAND test_placement_socket_path)

# The snap hold (snapholddecisions.h): a window in a zone whose client resizes
# itself goes back in the zone, once per size, within a bound, and keeps a
# minimum larger than the zone.
add_executable(test_snap_hold_decisions ui/effect/test_snap_hold_decisions.cpp)
target_link_libraries(test_snap_hold_decisions PRIVATE Qt6::Test Qt6::Core PhosphorCompositor::PhosphorCompositor)
target_include_directories(test_snap_hold_decisions PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_snap_hold_decisions COMMAND test_snap_hold_decisions)

# The texcoord orientation of KWin's OffscreenData, from the version of the
# KWin that runs the effect (offscreenorientation.h, PlasmaZones#110).
add_executable(test_offscreen_orientation ui/effect/test_offscreen_orientation.cpp)
target_link_libraries(test_offscreen_orientation PRIVATE Qt6::Test Qt6::Core)
target_include_directories(test_offscreen_orientation PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_offscreen_orientation COMMAND test_offscreen_orientation)

# The placement lock of the KeepPlacement rule action (placementlockdecisions.h),
# one set of decisions for snapping, autotile and scrolling.
add_executable(test_placement_lock_decisions ui/effect/test_placement_lock_decisions.cpp)
target_link_libraries(test_placement_lock_decisions PRIVATE Qt6::Test Qt6::Core)
target_include_directories(test_placement_lock_decisions PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_placement_lock_decisions COMMAND test_placement_lock_decisions)


# Pure-logic test for the placement record and its edges
# (plasmazoneseffect/placementrecord.h): which writes of each mode rebuild the
# border and re-resolve the rules that hide the title bar. Same header-only reach.
add_executable(test_placement_record ui/effect/test_placement_record.cpp)
target_link_libraries(test_placement_record PRIVATE Qt6::Test Qt6::Core)
target_include_directories(test_placement_record PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_placement_record COMMAND test_placement_record)

# Pure-logic test for post-disconnect retained scroll screens
# (tilinghandler/retainedscrollscreens.h): keeps unmoved/maximized/fullscreen
# scrolled columns across daemon restarts and drops on move, resize, close,
# explicit placement/release, or screen removal/rename/split changes.
add_executable(test_retained_scroll_screens ui/effect/test_retained_scroll_screens.cpp)
target_link_libraries(test_retained_scroll_screens PRIVATE Qt6::Test Qt6::Core PhosphorIdentity::PhosphorIdentity)
target_include_directories(test_retained_scroll_screens PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_retained_scroll_screens COMMAND test_retained_scroll_screens)


# Pure-logic test for the KWin effect's own-overlay and Mullion window-class
# predicates (plasmazoneseffect/windowclasspredicates.h).
add_executable(test_window_class_predicates ui/effect/test_window_class_predicates.cpp)
target_link_libraries(test_window_class_predicates PRIVATE Qt6::Test Qt6::Core)
target_include_directories(test_window_class_predicates PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
add_test(NAME test_window_class_predicates COMMAND test_window_class_predicates)

# Pure-geometry test for per-VS wallpaper cropping (PR #333). Pins the C++
# cover-fit math against hand-worked expected rects so it can't silently
# drift from the GLSL wallpaperUv helper it mirrors.
add_executable(test_wallpaper_crop ui/test_wallpaper_crop.cpp)
target_link_libraries(test_wallpaper_crop PRIVATE Qt6::Test Qt6::Core Qt6::Gui PhosphorShaders::PhosphorShaders)
add_test(NAME test_wallpaper_crop COMMAND test_wallpaper_crop)

# ═══════════════════════════════════════════════════════════════════════════════
# ui/ - Overlay Helpers Tests - need Qt6::Quick + QGuiApplication
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_overlay_helpers ui/test_overlay_helpers.cpp)
target_link_libraries(test_overlay_helpers PRIVATE Qt6::Test Qt6::Core Qt6::Quick plasmazones_core)
add_test(NAME test_overlay_helpers COMMAND test_overlay_helpers)

# ═══════════════════════════════════════════════════════════════════════════════
# services/ & contracts/ - EngineRuntime service and contract tests
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_wta_convenience services/test_wta_convenience.cpp)
target_link_libraries(test_wta_convenience PRIVATE pz_test_fake_screens)
# Constructs a real SnapEngine and authors Rules against a real RuleStore,
# drives the engine-common placement API, and builds LayoutRegistry / Layout /
# Zone directly, so these four are contractual dependencies rather than the
# coincidental transitive pull through plasmazones_core.
target_link_libraries(test_wta_convenience PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorRules::PhosphorRules
                      PhosphorEngine::PhosphorEngine PhosphorZones::PhosphorZones)
add_test(NAME test_wta_convenience COMMAND test_wta_convenience)

add_executable(test_scrolling_adaptor services/test_scrolling_adaptor.cpp services/scrollingadaptortestfixture.h)
target_link_libraries(test_scrolling_adaptor PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                     PhosphorScrollEngine::PhosphorScrollEngine)
add_test(NAME test_scrolling_adaptor COMMAND test_scrolling_adaptor)
# The wire verbs (wheel pair, absolute setters), split out of the suite
# above once it passed the size ceiling; same fixture header.
add_executable(test_scrolling_adaptor_verbs services/test_scrolling_adaptor_verbs.cpp
                                            services/scrollingadaptortestfixture.h)
target_link_libraries(test_scrolling_adaptor_verbs PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                           PhosphorScrollEngine::PhosphorScrollEngine)
add_test(NAME test_scrolling_adaptor_verbs COMMAND test_scrolling_adaptor_verbs)
# The placement-map surfaces (stripModelJson, focusColumnAt, scrollViewByPx)
# the Phosphor shell's strip map rides on; same fixture header.
add_executable(test_scrolling_adaptor_map services/test_scrolling_adaptor_map.cpp
                                          services/scrollingadaptortestfixture.h)
target_link_libraries(test_scrolling_adaptor_map PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                         PhosphorScrollEngine::PhosphorScrollEngine)
add_test(NAME test_scrolling_adaptor_map COMMAND test_scrolling_adaptor_map)

# Close/reopen restore on the scroll engine through the unified placement
# store: a reopened window's fresh uuid must match its record by appId FIFO
# (WindowPlacementStore::takeForReopen), not uuid-exact only.
add_executable(test_scroll_reopen_restore
               scrolling/test_scroll_reopen_restore.cpp
               # Q_OBJECT fake — listed so AUTOMOC generates its metaobject.
               helpers/AutotileFakes.h)
target_link_libraries(test_scroll_reopen_restore PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                         PhosphorScrollEngine::PhosphorScrollEngine)
add_test(NAME test_scroll_reopen_restore COMMAND test_scroll_reopen_restore)

# RuleService's refusals are refusals to OVERWRITE the persisted rule set, so
# a guard that quietly stops working loses user data rather than a feature.
add_executable(test_rule_adaptor services/test_rule_adaptor.cpp)
target_link_libraries(test_rule_adaptor PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                PhosphorRules::PhosphorRules)
add_test(NAME test_rule_adaptor COMMAND test_rule_adaptor)

add_executable(test_wta_scroll_strips services/test_wta_scroll_strips.cpp)
target_link_libraries(test_wta_scroll_strips PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_wta_scroll_strips COMMAND test_wta_scroll_strips)

# The desktop ids the session last saw (KnownDesktopIds) round-trip through session state.
add_executable(test_wta_known_desktops services/test_wta_known_desktops.cpp)
target_link_libraries(test_wta_known_desktops PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_wta_known_desktops COMMAND test_wta_known_desktops)

# getScreenStates' tiledWindowCount key: present while a tiling engine runs on the screen, absent otherwise.
add_executable(test_layout_adaptor_screen_states services/test_layout_adaptor_screen_states.cpp)
target_link_libraries(test_layout_adaptor_screen_states PRIVATE pz_test_fake_screens)
target_link_libraries(test_layout_adaptor_screen_states PRIVATE Qt6::Test Qt6::Core plasmazones_core PhosphorZones::PhosphorZones)
add_test(NAME test_layout_adaptor_screen_states COMMAND test_layout_adaptor_screen_states)

add_executable(test_wta_routing services/test_wta_routing.cpp)
target_link_libraries(test_wta_routing PRIVATE pz_test_fake_screens)
# Links PhosphorScrollEngine directly: the fixture constructs real ScrollEngine
# objects, so the dependency is this target's own, not something to inherit
# through plasmazones_core's link interface.
target_link_libraries(test_wta_routing PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                               PhosphorScrollEngine::PhosphorScrollEngine)
add_test(NAME test_wta_routing COMMAND test_wta_routing)

# The reopen size restore follows each mode's own floated-restore setting, for
# the scrolling and tiling engines (test_wta_routing has the snapping case).
add_executable(test_wta_size_restore_gate services/test_wta_size_restore_gate.cpp)
target_link_libraries(test_wta_size_restore_gate PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_size_restore_gate PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                         PhosphorScrollEngine::PhosphorScrollEngine
                                                         PhosphorTileEngine::PhosphorTileEngine)
add_test(NAME test_wta_size_restore_gate COMMAND test_wta_size_restore_gate)

# WindowTracker rule-context tests — the screen-derived context fields
# buildContextualRuleQuery stamps and the consumers that read them. Split out of
# test_wta_convenience, which had outgrown the file-size ceiling. Same
# FakePhysicalScreenSource link: the open-path routing cases need real output
# geometry.
add_executable(test_wta_rule_context services/test_wta_rule_context.cpp)
target_link_libraries(test_wta_rule_context PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_rule_context PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorRules::PhosphorRules
                      PhosphorEngine::PhosphorEngine PhosphorZones::PhosphorZones
                      PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_rule_context COMMAND test_wta_rule_context)

# The disabled-context gates on the snap restore paths ask about the current
# activity (F480).
add_executable(test_wta_activity_gate services/test_wta_activity_gate.cpp)
target_link_libraries(test_wta_activity_gate PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorEngine::PhosphorEngine
                      PhosphorZones::PhosphorZones PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_activity_gate COMMAND test_wta_activity_gate)

add_executable(test_wta_capture_guards services/test_wta_capture_guards.cpp)
target_link_libraries(test_wta_capture_guards PRIVATE pz_test_fake_screens)
# Links PhosphorScrollEngine directly for the same reason test_wta_routing does:
# the close-during-hold case constructs a real ScrollEngine.
target_link_libraries(test_wta_capture_guards PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                      PhosphorScrollEngine::PhosphorScrollEngine)
add_test(NAME test_wta_capture_guards COMMAND test_wta_capture_guards)

# The float-back refusal model at its three writers (recordFreeGeometry,
# recordFloatingClose, captureWindowPlacement). Same FakePhysicalScreenSource
# link as the capture guards.
add_executable(test_wta_float_back_model services/test_wta_float_back_model.cpp)
target_link_libraries(test_wta_float_back_model PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_float_back_model PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                        PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_float_back_model COMMAND test_wta_float_back_model)

# The free frame a user snap leaves, recorded through the snap engine's helper
# at every daemon-driven snap. Same fixture and FakePhysicalScreenSource link as
# the float-back model.
add_executable(test_wta_presnap_capture services/test_wta_presnap_capture.cpp)
target_link_libraries(test_wta_presnap_capture PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_presnap_capture PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                       PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_presnap_capture COMMAND test_wta_presnap_capture)

# The snap keyboard verbs on two outputs and several desktops: the float-back
# fixture with a desktop manager, real zone adjacency and scripted neighbors.
add_executable(test_wta_snap_navigation services/test_wta_snap_navigation.cpp)
target_link_libraries(test_wta_snap_navigation PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_snap_navigation PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorEngine::PhosphorEngine
                      PhosphorZones::PhosphorZones PhosphorWorkspaces::PhosphorWorkspaces
                      PhosphorRules::PhosphorRules)
add_test(NAME test_wta_snap_navigation COMMAND test_wta_snap_navigation)

# Snap focus stepping onto the next desktop at a layout edge. Same fixture.
add_executable(test_wta_snap_desktop_nav services/test_wta_snap_desktop_nav.cpp)
target_link_libraries(test_wta_snap_desktop_nav PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_snap_desktop_nav PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorEngine::PhosphorEngine
                      PhosphorZones::PhosphorZones PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_snap_desktop_nav COMMAND test_wta_snap_desktop_nav)

# The float state a snap announces and the restore's free-geometry clears
# (L18.S.1, S.2, S.4); needs real output geometry behind the ScreenManager.
add_executable(test_snap_float_statement services/test_snap_float_statement.cpp)
target_link_libraries(test_snap_float_statement PRIVATE pz_test_fake_screens)
target_link_libraries(test_snap_float_statement PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorEngine::PhosphorEngine
                      PhosphorZones::PhosphorZones PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_snap_float_statement COMMAND test_snap_float_statement)

# The boundary of the effect's reports: unknown screens held until they
# arrive, split monitors resolved, metadata normalized. Same fixture.
add_executable(test_wta_bus_boundary services/test_wta_bus_boundary.cpp)
target_link_libraries(test_wta_bus_boundary PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_bus_boundary PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                    PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_bus_boundary COMMAND test_wta_bus_boundary)

# The snap gate: a snap of one window lands only where a keyboard snap could.
add_executable(test_snap_adaptor_gates services/test_snap_adaptor_gates.cpp)
target_link_libraries(test_snap_adaptor_gates PRIVATE pz_test_fake_screens)
target_link_libraries(test_snap_adaptor_gates PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                      PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_snap_adaptor_gates COMMAND test_snap_adaptor_gates)

# The reopen contract through TilingService's open dispatch: a window is placed
# where it announces, never pulled back to its own record's screen. Same
# FakePhysicalScreenSource and scroll-engine links as the capture
# guards, which it mirrors.
add_executable(test_reopen_same_screen services/test_reopen_same_screen.cpp)
target_link_libraries(test_reopen_same_screen PRIVATE pz_test_fake_screens)
target_link_libraries(test_reopen_same_screen PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                      PhosphorScrollEngine::PhosphorScrollEngine)
add_test(NAME test_reopen_same_screen COMMAND test_reopen_same_screen)

# WindowTracker windowScreenChanged tests — the stored-screen comparison that
# keeps or drops a snap when the compositor reports a window on a new output.
add_executable(test_wta_screen_changed services/test_wta_screen_changed.cpp)
target_link_libraries(test_wta_screen_changed PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_screen_changed PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorRules::PhosphorRules
                      PhosphorEngine::PhosphorEngine PhosphorZones::PhosphorZones
                      PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_screen_changed COMMAND test_wta_screen_changed)

# The stale-zone prune: its triggers (an active-layout switch, an edit of any
# layout, a layout added or removed), the store it prunes in, and the
# "unsnapped" states and re-statement batch it relays (F363, F328, F442).
add_executable(test_wta_zone_prune services/test_wta_zone_prune.cpp)
target_link_libraries(test_wta_zone_prune PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_zone_prune PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorRules::PhosphorRules
                      PhosphorEngine::PhosphorEngine PhosphorZones::PhosphorZones
                      PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_zone_prune COMMAND test_wta_zone_prune)

# The layout-switch helper every switch caller runs: populate the switched
# screens, resnap silently, prune and relay what did not fit (F474, F475,
# F489), with one pendingRestoresChanged per pass or burst of passes (F625).
# Plus a layout deleted under its windows (F403, F429, F1093), a switch
# to no layout that keeps the zones, the settings reflow and resolution-change
# replay with snapping off (F469), and the resolution setting read live (F327).
add_executable(test_wta_layout_switch services/test_wta_layout_switch.cpp)
target_link_libraries(test_wta_layout_switch PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_layout_switch PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorRules::PhosphorRules
                      PhosphorEngine::PhosphorEngine PhosphorZones::PhosphorZones
                      PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_layout_switch COMMAND test_wta_layout_switch)

# The desktop-arrival restore: the held-zone arm (F493) and what it passes over
# (a floating window's zones, a tiling screen, snapping off, a disabled
# context), the re-apply reason that places nothing new (F415), the arrival
# screen's own rules (F332).
add_executable(test_wta_desktop_arrival services/test_wta_desktop_arrival.cpp)
target_link_libraries(test_wta_desktop_arrival PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_desktop_arrival PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorRules::PhosphorRules
                      PhosphorEngine::PhosphorEngine PhosphorZones::PhosphorZones
                      PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_desktop_arrival COMMAND test_wta_desktop_arrival)

# releaseLeftScreens, the drop-on-leave primitive every cross-screen move runs,
# and the daemon-driven move sites that call it. Same fixture and links.
add_executable(test_wta_drop_on_leave services/test_wta_drop_on_leave.cpp)
target_link_libraries(test_wta_drop_on_leave PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_drop_on_leave PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorScrollEngine::PhosphorScrollEngine
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorRules::PhosphorRules
                      PhosphorEngine::PhosphorEngine PhosphorZones::PhosphorZones
                      PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_drop_on_leave COMMAND test_wta_drop_on_leave)

# The evacuee ledger: reportOutputSettle's verdicts for a window KWin moved off
# an output that went away and back, and the re-seat of a window announced on
# its parked output, said ahead of the park's drop (F1147). Same shared fixture
# as the two above.
add_executable(test_wta_evacuees services/test_wta_evacuees.cpp)
target_link_libraries(test_wta_evacuees PRIVATE pz_test_fake_screens)
target_link_libraries(test_wta_evacuees PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorRules::PhosphorRules
                      PhosphorEngine::PhosphorEngine PhosphorZones::PhosphorZones
                      PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_evacuees COMMAND test_wta_evacuees)

add_executable(test_wta_reactive_metadata services/test_wta_reactive_metadata.cpp)
target_link_libraries(test_wta_reactive_metadata PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_wta_reactive_metadata COMMAND test_wta_reactive_metadata)

# The Phosphor shell surface of WindowTracker (shellsurface.cpp):
# activateWindow / getWindowMetadata / moveWindowToDesktop / getUrgentWindows
# and the windowMetadataChanged / windowUrgencyChanged registry mirror.
add_executable(test_wta_shell_surface services/test_wta_shell_surface.cpp)
target_link_libraries(test_wta_shell_surface PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_wta_shell_surface COMMAND test_wta_shell_surface)

# The per-desktop reads of the same surface (shellsurface_desktop.cpp):
# getWindowStatesForDesktop's desktop / sticky / screen filter and
# findWindowByPid's most-recent-push tie-break.
add_executable(test_wta_shell_desktop services/test_wta_shell_desktop.cpp)
target_link_libraries(test_wta_shell_desktop PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine)
add_test(NAME test_wta_shell_desktop COMMAND test_wta_shell_desktop)

# ControlService's shortcut catalog read (controlservice_shortcuts.cpp) and
# full state snapshot: getShortcutsJson serializes the injected provider's
# rows and answers [] without one; shortcutsChanged relays notifyShortcutsChanged.
add_executable(test_control_shortcuts services/test_control_shortcuts.cpp)
target_link_libraries(test_control_shortcuts PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorSnapEngine::PhosphorSnapEngine PhosphorZones::PhosphorZones)
add_test(NAME test_control_shortcuts COMMAND test_control_shortcuts)

add_executable(test_settings_schema services/test_settings_schema.cpp)
target_link_libraries(test_settings_schema PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_settings_schema COMMAND test_settings_schema)

# Regression guard for PR #324: SettingsService::getSettings batch read,
# value-equality guard, per-screen settings, host settings and motionProfileTree.
add_executable(test_settings_adaptor_batch services/test_settings_adaptor_batch.cpp)
target_link_libraries(test_settings_adaptor_batch PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_settings_adaptor_batch COMMAND test_settings_adaptor_batch)

# A blanket disconnect(sender, &Signal, this, nullptr) removes EVERY connection
# on that triple, so it is only correct above every connect it re-establishes.
# A second one placed next to a later connect silently severs its siblings.
# Scrapes the source because no Daemon fixture exists to assert it behaviorally.
add_executable(test_connect_sweep_ordering daemon/test_connect_sweep_ordering.cpp)
# The files it scans are the engine runtime's, in the pinned phosphor-engine-libs tree.
target_compile_definitions(test_connect_sweep_ordering
                           PRIVATE "P_SOURCE_DIR=\"${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-engine-runtime\"")
target_link_libraries(test_connect_sweep_ordering PRIVATE Qt6::Test Qt6::Core)
add_test(NAME test_connect_sweep_ordering COMMAND test_connect_sweep_ordering)

# Same shape and same reason: plasmazonesd's main() and a started Daemon cannot
# be stood up in a fixture. Pins orderings by reading the source: stop()
# releases the shortcut grabs before IPC stops, main() selects Vulkan before
# the Daemon builds a QQuickWindow, and the not-served exit status is in the
# unit's RestartPreventExitStatus=.
add_executable(test_daemon_lifecycle_order daemon/test_daemon_lifecycle_order.cpp)
# EngineRuntime::stop() is the engine runtime's, in the pinned
# phosphor-engine-libs tree; the daemon's main(), Daemon and its unit are this
# tree's.
target_compile_definitions(test_daemon_lifecycle_order
                           PRIVATE "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
                                   "P_RUNTIME_SOURCE_DIR=\"${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-engine-runtime\"")
target_link_libraries(test_daemon_lifecycle_order PRIVATE Qt6::Test Qt6::Core)
add_test(NAME test_daemon_lifecycle_order COMMAND test_daemon_lifecycle_order)

# Same shape and same reason as the sweep-ordering guard above: OverlayService cannot be
# stood up in a fixture (QGuiApplication plus a Wayland transport), and the behavior it
# pins — setPresetRegistry applying at set time, not only subscribing — fires only on a
# second init(), so the suite could not see it either way. The file states that limitation.
add_executable(test_preset_registry_wiring daemon/test_preset_registry_wiring.cpp)
# OverlayService is the engine runtime's, in the pinned phosphor-engine-libs tree.
target_compile_definitions(test_preset_registry_wiring
                           PRIVATE "P_RUNTIME_SOURCE_DIR=\"${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-engine-runtime\"")
target_link_libraries(test_preset_registry_wiring PRIVATE Qt6::Test Qt6::Core)
add_test(NAME test_preset_registry_wiring COMMAND test_preset_registry_wiring)

# Every setting the KWin effect fetches must be present in SettingsService's
# hand-maintained getter registry. getSetting resolves keys through that map,
# NOT through Qt property reflection, so a forgotten REGISTER_*_SETTING line
# ships a feature that is dead on the effect side while every other layer looks
# complete. The expected keys are scraped from the effect's sources rather than
# duplicated, so the test cannot drift.
add_executable(test_settings_registry_contract contracts/test_settings_registry_contract.cpp)
target_compile_definitions(test_settings_registry_contract
                           PRIVATE PLASMAZONES_EFFECT_SRC_DIR="${PROJECT_SOURCE_DIR}/kwin-effect"
                                   PLASMAZONES_PROTOCOL_INC_DIR="${phosphor-libs_SOURCE_DIR}/libs/phosphor-protocol/include")
# PhosphorAnimation: the fixture builds a real PhosphorProfileRegistry, because
# initializeRegistry() gates the motionProfileTree getter behind a non-null one — with
# a null registry the test would report a correctly-registered key as missing.
# Qt6::Gui is explicit because this test uses QColor directly and its
# QTEST_MAIN needs a QGuiApplication for the palette-resolving color getters.
target_link_libraries(test_settings_registry_contract
                      PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
                              PhosphorAnimation::PhosphorAnimation)
add_test(NAME test_settings_registry_contract COMMAND test_settings_registry_contract)

# Panel-ready gate for TilingService windowOpened queue. Regression guard
# for the stale-VS-geometry race: entries arriving before the first panel
# geometry query must be deferred until PhosphorScreens::ScreenManager::panelGeometryReady fires.
add_executable(test_tiling_adaptor_panel_gate services/test_tiling_adaptor_panel_gate.cpp)
target_link_libraries(test_tiling_adaptor_panel_gate PRIVATE Qt6::Test Qt6::Core
                                                                 plasmazones_core)
add_test(NAME test_tiling_adaptor_panel_gate COMMAND test_tiling_adaptor_panel_gate)

# Emit-on-change gate for TilingService::setActiveLayouts. The daemon pushes
# the rules-visible per-screen active-layout map from every updateEngineScreens
# pass, so identical pushes must collapse to zero broadcasts while a changed map
# reaches the wire once and reads back through the property getter.
add_executable(test_tiling_adaptor_active_layouts services/test_tiling_adaptor_active_layouts.cpp)
target_link_libraries(test_tiling_adaptor_active_layouts PRIVATE Qt6::Test Qt6::Core
                                                                 plasmazones_core)
add_test(NAME test_tiling_adaptor_active_layouts COMMAND test_tiling_adaptor_active_layouts)

# Tab-indicator transport on TilingService: the scrollTabStripsChanged relay
# and its scrollTabStrips replay cache (including the "[]" retraction and the
# shutdown clear), the all-windows scrollTabColorsChanged broadcast, and the
# scrollTabColors pass-through to the WTA's rule resolution.
add_executable(test_tiling_adaptor_scroll_tabs services/test_tiling_adaptor_scroll_tabs.cpp)
target_link_libraries(test_tiling_adaptor_scroll_tabs PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorRules::PhosphorRules PhosphorEngine::PhosphorEngine
                      PhosphorZones::PhosphorZones)
add_test(NAME test_tiling_adaptor_scroll_tabs COMMAND test_tiling_adaptor_scroll_tabs)

# Placement-map surfaces on TilingService: the currentTilesJson per-screen
# replay of the last tile batch and the managedFocusedWindow read with its
# once-per-change focusedWindowChanged gate.
add_executable(test_tiling_adaptor_map services/test_tiling_adaptor_map.cpp)
target_link_libraries(test_tiling_adaptor_map PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorEngine::PhosphorEngine PhosphorScrollEngine::PhosphorScrollEngine)
add_test(NAME test_tiling_adaptor_map COMMAND test_tiling_adaptor_map)

# Desktop-membership reconcile (#1076): a window whose virtual-desktop set
# changed is released from any engine state keyed by a desktop it left,
# driven through a real WindowRegistry against both tiling-family engines.
add_executable(test_tiling_adaptor_desktop_reconcile services/test_tiling_adaptor_desktop_reconcile.cpp)
target_link_libraries(test_tiling_adaptor_desktop_reconcile PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorEngine::PhosphorEngine PhosphorTileEngine::PhosphorTileEngine
                      PhosphorScrollEngine::PhosphorScrollEngine PhosphorSnapEngine::PhosphorSnapEngine)
add_test(NAME test_tiling_adaptor_desktop_reconcile COMMAND test_tiling_adaptor_desktop_reconcile)

# Truth-table guard for DragResolver::computeDragPolicy - pins the
# (snap, autotile, context) matrix so the daemon's drag routing decision
# can't drift relative to the compositor plugin's deleted local caches.
# Regression guard for #310.
add_executable(test_drag_policy services/test_drag_policy.cpp)
# Constructs real Autotile/Scroll engines — contractual links (see the
# test_span_targets rationale).
target_link_libraries(test_drag_policy PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                               PhosphorTileEngine::PhosphorTileEngine
                                               PhosphorScrollEngine::PhosphorScrollEngine)
add_test(NAME test_drag_policy COMMAND test_drag_policy)

# Drag-insert cancel sweep seams + desktop-switch announce burst (the #1028
# follow-up mechanisms): the live sweep's dragStillActive derivation, the
# dead-session sweep's mark-first ordering, TilingService's emit-time
# desktop stamping under a per-output report burst, and the placements held
# behind a queued screens announce (#1151).
add_executable(test_windowdrag_cancel_sweeps services/test_windowdrag_cancel_sweeps.cpp)
target_link_libraries(test_windowdrag_cancel_sweeps PRIVATE pz_test_fake_screens)
# Constructs a real AutotileEngine — contractual link (see the
# test_drag_policy rationale).
target_link_libraries(test_windowdrag_cancel_sweeps PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                            PhosphorTileEngine::PhosphorTileEngine
                                                            PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME test_windowdrag_cancel_sweeps COMMAND test_windowdrag_cancel_sweeps)

# A drag ending on another monitor than the one snap holds the window on:
# the pending and dead arms through dragEndedOnScreen, an activated drop
# through its cross-screen block, Escape on a pending drag, the drag-out size
# preview across monitors and the drop-indicator overrides.
add_executable(test_windowdrag_cross_screen services/test_windowdrag_cross_screen.cpp)
target_link_libraries(test_windowdrag_cross_screen PRIVATE pz_test_fake_screens)
target_link_libraries(test_windowdrag_cross_screen PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                           PhosphorSnapEngine::PhosphorSnapEngine
                                                           PhosphorTileEngine::PhosphorTileEngine
                                                           PhosphorScrollEngine::PhosphorScrollEngine)
add_test(NAME test_windowdrag_cross_screen COMMAND test_windowdrag_cross_screen)

# The shell's drop proxy on DragResolver (registerDropProxy /
# unregisterDropProxy, dropproxy.h): strict parsing and hit-testing of the
# registry, and the drag path resolving a proxy cell to its real zone through
# updateDragCursor / endDrag on the offscreen platform's screen.
add_executable(test_windowdrag_drop_proxy services/test_windowdrag_drop_proxy.cpp)
target_link_libraries(test_windowdrag_drop_proxy PRIVATE Qt6::Test Qt6::Core plasmazones_core
                                                         PhosphorSnapEngine::PhosphorSnapEngine)
add_test(NAME test_windowdrag_drop_proxy COMMAND test_windowdrag_drop_proxy)

# The Overlay highlight methods reach the overlay service, which owns the
# slot state the overlay draws the highlight from (workspace#182). A highlight
# set on the zone detector alone never shows.
add_executable(test_overlay_control_highlight services/test_overlay_control_highlight.cpp)
target_link_libraries(test_overlay_control_highlight PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_overlay_control_highlight COMMAND test_overlay_control_highlight)

# Validation methods on wire struct types - pins the accept/reject table
# for validationError() so cross-field invariants (DragOutcome action range,
# ApplySnap zoneId, TileRequestEntry tiled/floating size semantics, etc.)
# don't drift as producer code evolves.
add_executable(test_dbus_validation services/test_dbus_validation.cpp)
target_link_libraries(test_dbus_validation PRIVATE Qt6::Test Qt6::Core PhosphorCompositor::PhosphorCompositor)
add_test(NAME test_dbus_validation COMMAND test_dbus_validation)

# LayoutService signal contract test. Pins the rule: property mutations emit
# the compact layoutPropertyChanged only, never layoutChanged(json) and never
# layoutListChanged. Also covers the active-layout-per-screen wire.
add_executable(test_layout_adaptor_signals services/test_layout_adaptor_signals.cpp)
# PhosphorZones for the LayoutRegistry / Layout / Zone the fixture builds, and
# PhosphorLayoutApi for LayoutId::makeAutotileId — both constructed directly
# here, so name them rather than relying on the transitive pull through
# plasmazones_core.
target_link_libraries(test_layout_adaptor_signals PRIVATE Qt6::Test Qt6::Core plasmazones_core
                      PhosphorTiles::PhosphorTiles PhosphorZones::PhosphorZones
                      PhosphorLayoutApi::PhosphorLayoutApi PhosphorScreens::Runtime)
add_test(NAME test_layout_adaptor_signals COMMAND test_layout_adaptor_signals)

# LayoutService scrolling-template surface: the set/get pair's validation and
# clear forms, the getter's mode gate, and the {layoutId, scrollingTemplate}
# value shape of the flat batch getters. Same fixture as the signals test above.
add_executable(test_layout_adaptor_scrolling_template services/test_layout_adaptor_scrolling_template.cpp)
target_link_libraries(test_layout_adaptor_scrolling_template PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_layout_adaptor_scrolling_template COMMAND test_layout_adaptor_scrolling_template)

# ═══════════════════════════════════════════════════════════════════════════════
# compositor-common/ - Shared Library Types Tests
#   test_wire_types: D-Bus wire type signature/roundtrip tests
#   test_floating_cache: FloatingCache + ZoneCache + TriggerParser tests
#   test_tiling_state: TilingStateHelpers + WindowId tests
#   test_decoration_manager: DecorationManager ownership/veto behavioral spec
#   test_strip_view_animator: StripViewAnimator per-output view-spring behavior
#   test_resize_follow: ResizeFollow paint offsets of a strip resize and their hand-over
#   test_strip_motion_sampler: StripMotionSampler distance/speed sampling
#   test_exact_trigger_match: trigger-set exact-match resolution
#   test_scroll_behaviour_parse: scrolling behavior token parsing
#   test_scroll_tab_layout: tab-indicator layout geometry (declared further
#     down the file, not with the declarations that follow this block)
#   test_transition_pass_pure: transition-pass pure helpers
#   test_surface_screen_damage: the screen damage of a decorated window covers its canvas
#   test_modifier_utils: modifier parsing (source lives in core/, declared here)
# ═══════════════════════════════════════════════════════════════════════════════
add_executable(test_wire_types compositor-common/test_wire_types.cpp)
target_link_libraries(test_wire_types PRIVATE Qt6::Test PhosphorCompositor::PhosphorCompositor
                                              PhosphorProtocol::PhosphorProtocol)
add_test(NAME test_wire_types COMMAND test_wire_types)

add_executable(test_floating_cache compositor-common/test_floating_cache.cpp)
target_include_directories(test_floating_cache PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
target_link_libraries(test_floating_cache PRIVATE Qt6::Test PhosphorCompositor::PhosphorCompositor
                                                  PhosphorIdentity::PhosphorIdentity)
add_test(NAME test_floating_cache COMMAND test_floating_cache)

add_executable(test_exact_trigger_match compositor-common/test_exact_trigger_match.cpp)
target_link_libraries(test_exact_trigger_match PRIVATE Qt6::Test PhosphorCompositor::PhosphorCompositor)
add_test(NAME test_exact_trigger_match COMMAND test_exact_trigger_match)

add_executable(test_tiling_state compositor-common/test_tiling_state.cpp)
target_link_libraries(test_tiling_state PRIVATE Qt6::Test PhosphorCompositor::PhosphorCompositor
                                                  PhosphorIdentity::PhosphorIdentity)
add_test(NAME test_tiling_state COMMAND test_tiling_state)

# StripViewAnimator keys outputs by PhosphorCompositor::OutputId values.
# The suite compiles the implementation directly and drives it with test
# OutputId handles and a hand-driven clock, without a compositor or KWin headers.
add_executable(test_strip_view_animator compositor-common/test_strip_view_animator.cpp
               ${PROJECT_SOURCE_DIR}/kwin-effect/compositor/stripviewanimator.cpp)
target_include_directories(test_strip_view_animator PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
target_link_libraries(test_strip_view_animator PRIVATE Qt6::Test PhosphorAnimation::PhosphorAnimation PhosphorCompositor::PhosphorCompositor
                                                       PhosphorProtocol::Types)
add_test(NAME test_strip_view_animator COMMAND test_strip_view_animator)

# ResizeFollow and its rules (compositor/resizefollowdecisions.h): the paint
# offsets that move the other columns of a strip with an interactive resize,
# and their hand-over to the batch's legs. The same fake handles and
# hand-driven clock as test_strip_view_animator above.
add_executable(test_resize_follow compositor-common/test_resize_follow.cpp
               ${PROJECT_SOURCE_DIR}/kwin-effect/compositor/resizefollow.cpp)
target_include_directories(test_resize_follow PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
target_link_libraries(test_resize_follow PRIVATE Qt6::Test PhosphorAnimation::PhosphorAnimation)
add_test(NAME test_resize_follow COMMAND test_resize_follow)

# The scrollEffectBehaviour value parser is header-only plain Qt (no KWin),
# extracted from TilingHandler exactly so this suite exists — its three-way
# absent/malformed/valid contract fails silently on screen.
add_executable(test_scroll_behaviour_parse compositor-common/test_scroll_behaviour_parse.cpp)
target_include_directories(test_scroll_behaviour_parse PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
target_link_libraries(test_scroll_behaviour_parse PRIVATE Qt6::Test Qt6::DBus)
add_test(NAME test_scroll_behaviour_parse COMMAND test_scroll_behaviour_parse)


add_executable(test_placement_transport
    compositor-common/test_placement_transport.cpp
)
target_include_directories(test_placement_transport PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
target_link_libraries(test_placement_transport PRIVATE Qt6::Test Qt6::DBus PhosphorCompositor::PhosphorCompositor)
add_test(NAME test_placement_transport COMMAND test_placement_transport)

# StripMotionSampler lives in PhosphorAnimation::PhosphorAnimation and uses
# plain numeric types. The suite includes <PhosphorAnimation/StripMotionSampler.h>
# and drives it with a hand-rolled clock.
add_executable(test_strip_motion_sampler compositor-common/test_strip_motion_sampler.cpp)
target_link_libraries(test_strip_motion_sampler PRIVATE Qt6::Test PhosphorAnimation::PhosphorAnimation)
add_test(NAME test_strip_motion_sampler COMMAND test_strip_motion_sampler)


add_executable(test_surface_screen_damage compositor-common/test_surface_screen_damage.cpp)
target_include_directories(test_surface_screen_damage PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
target_link_libraries(test_surface_screen_damage PRIVATE Qt6::Test)
add_test(NAME test_surface_screen_damage COMMAND test_surface_screen_damage)


# peekLegResumes (transitions/desktoplegkind.h): which peek leg resumes the live
# leg of an output, and so keeps its progress and its iLegSeed. Header-only,
# with no KWin or GL type.
add_executable(test_desktop_leg_kind compositor-common/test_desktop_leg_kind.cpp)
target_include_directories(test_desktop_leg_kind PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
target_link_libraries(test_desktop_leg_kind PRIVATE Qt6::Test)
add_test(NAME test_desktop_leg_kind COMMAND test_desktop_leg_kind)

# The pure half of the screen-level passes' helpers (transitionpasspure.h):
# the on-screen format to alpha-capable capture format table the strip pass
# allocates with. Header-only GL enums, same include-from-the-effect-tree
# shape as the sampler above. The header pulls <epoxy/gl.h> for its GL
# enums, so the epoxy include path is taken from pkg-config rather than
# assumed to be a system default (the effect's own Epoxy target is
# directory-scoped and invisible here). Gated exactly like the effect tree
# itself (PLASMAZONES_BUILD_KWIN_EFFECT in plasmazones/CMakeLists.txt): a portable build without the effect
# must neither require libepoxy nor test a component it did not build.
# test_strip_pack_contract (ui/shaders) shares the gate.
if(PLASMAZONES_USE_KDE_FRAMEWORKS AND PLASMAZONES_BUILD_KWIN_EFFECT)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(TestEpoxy REQUIRED IMPORTED_TARGET epoxy)
    add_executable(test_transition_pass_pure compositor-common/test_transition_pass_pure.cpp)
    target_include_directories(test_transition_pass_pure PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
    target_link_libraries(test_transition_pass_pure PRIVATE Qt6::Test PkgConfig::TestEpoxy)
    add_test(NAME test_transition_pass_pure COMMAND test_transition_pass_pure)
endif()

add_executable(test_decoration_manager compositor-common/test_decoration_manager.cpp)
target_link_libraries(test_decoration_manager PRIVATE Qt6::Test PhosphorCompositor::PhosphorCompositor)
add_test(NAME test_decoration_manager COMMAND test_decoration_manager)

# GPU-gated orientation guard for the per-render-target NDC Y-flip: renders a
# two-stage surface-decoration chain (border + shadow via ShaderEffectSource
# taps, mirroring SurfaceDecoration.qml) on a forced Vulkan scene graph, the
# daemon's only backend, and
# asserts the sampled card content is upright. OPT-IN: it only runs with
# PLASMAZONES_GPU_TESTS=1 in the environment, because it must present on the
# LIVE session (its custom main drops the forced offscreen QPA — the offscreen
# QPA has no Vulkan surface, so a grab there proves nothing) and mapping a real
# window D-Bus-activates the installed plasmazonesd via the KWin effect on a
# developer machine, while CI containers pass the display/GPU gates yet never
# get a ready shader pipeline. Without the opt-in it exits as Skipped.
add_executable(test_surface_decoration_orientation
    rendering/test_surface_decoration_orientation.cpp
)
target_compile_definitions(test_surface_decoration_orientation PRIVATE
    PLASMAZONES_SOURCE_ROOT="${PROJECT_SOURCE_DIR}/plasmazones")
target_link_libraries(test_surface_decoration_orientation
    PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::DBus
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        # The STATIC org.phosphor.surface module and its plugin: the replica
        # scene imports the module for its SurfaceShaderItem stages.
        PhosphorSurfaceQuick::PhosphorSurfaceQuickQml
        PhosphorSurfaceQuickQmlplugin
        PhosphorSurface::PhosphorSurface
        PhosphorProtocol::PhosphorProtocol
)
add_test(NAME test_surface_decoration_orientation COMMAND test_surface_decoration_orientation)
# Non-opted-in and headless runs exit with 77 from the test's custom main,
# which ctest reports as SKIPPED rather than Passed — honest status for the
# GPU gate. In-test QSKIPs still exit 0 via qExec (green, Qt's contract).
set_tests_properties(test_surface_decoration_orientation PROPERTIES SKIP_RETURN_CODE 77)

# DmabufTextureProvider's store refuses a dma-buf thumbnail that the Vulkan
# import cannot read. It refuses every thumbnail until it knows the Vulkan
# device of the overlay windows, and when that device cannot import with a
# DRM format modifier. The provider source compiles into the test. No GPU
# runs, because insert only duplicates the fd. The windows of the watch test
# use the offscreen platform, which the test isolation of this directory sets.
add_executable(test_dmabuf_texture_provider
    rendering/test_dmabuf_texture_provider.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/rendering/dmabuftextureprovider.cpp
)
target_include_directories(test_dmabuf_texture_provider PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_link_libraries(test_dmabuf_texture_provider PRIVATE Qt6::Test Qt6::Quick Qt6::GuiPrivate Vulkan::Vulkan
    plasmazones_core)
add_test(NAME test_dmabuf_texture_provider COMMAND test_dmabuf_texture_provider)

# DmabufFenceWaiter cancellation, KWinSurfacePresentation shared graphics device
# reset/recovery/failure transitions, and end-to-end OverlayService +
# SurfaceManager recovery over QRhi::Null on CPU with no GPU.
add_executable(test_kwin_surface_presentation
    rendering/test_kwin_surface_presentation.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/kwinsurfacepresentation.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/kwinsurfacepresentation.h
    ${PROJECT_SOURCE_DIR}/plasmazones/src/rendering/dmabuffencewaiter.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/rendering/dmabuffencewaiter.h
    ${PROJECT_SOURCE_DIR}/plasmazones/src/rendering/dmabuftextureprovider.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/rendering/dmabuftextureprovider.h
    ${PROJECT_SOURCE_DIR}/plasmazones/src/rendering/vulkansupport.cpp
)
target_include_directories(test_kwin_surface_presentation PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_link_libraries(test_kwin_surface_presentation PRIVATE
    Qt6::Test
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::GuiPrivate
    Vulkan::Vulkan
    plasmazones_core
    PhosphorAnimation::PhosphorAnimation
    PhosphorAnimationQmlplugin
    PhosphorComponentsQmlplugin
    PhosphorDesign::PhosphorDesignQml
    PhosphorDesignQmlplugin
    PhosphorEngineRuntime::PhosphorEngineRuntime
    PhosphorLayer::PhosphorLayer
    PhosphorProtocol::Types
    PhosphorScreens::PhosphorScreens
    PhosphorSurfaceQuickQmlplugin
    PhosphorSurfaces::PhosphorSurfaces
    PhosphorZoneRenderingQmlplugin
)
add_test(NAME test_kwin_surface_presentation COMMAND test_kwin_surface_presentation)

# The tab-indicator layout and raster half is pure Qt (QRect arithmetic and a
# QPainter pass), with no KWin type in either entry point, so the raster TU
# compiles straight into the test the same way StripViewAnimator's does. The
# include path is the effect tree so its own "compositor/..." include resolves.
# It stays out of the Unity blob here for the same reason it does in
# kwin-effect/CMakeLists.txt (its file-local helpers carry generic names);
# source-file properties are directory-scoped, so the effect tree's exclusion
# does not reach this consuming target.
set_source_files_properties(${PROJECT_SOURCE_DIR}/kwin-effect/compositor/scrolltabindicatorpainter_raster.cpp
    PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
add_executable(test_scroll_tab_layout compositor-common/test_scroll_tab_layout.cpp
               ${PROJECT_SOURCE_DIR}/kwin-effect/compositor/scrolltabindicatorpainter_raster.cpp)
target_include_directories(test_scroll_tab_layout PRIVATE ${PROJECT_SOURCE_DIR}/kwin-effect)
target_link_libraries(test_scroll_tab_layout PRIVATE Qt6::Test Qt6::Gui)
add_test(NAME test_scroll_tab_layout COMMAND test_scroll_tab_layout)

# WorkspaceController against a real reconciler, window registry and
# ScreenManager (FakePhysicalScreenSource), with desktop lists fed straight into
# the VirtualDesktopManager. The controller is the engine runtime's. Dynamic
# workspaces compile out without KDE Frameworks, so the test does too.
if(PLASMAZONES_USE_KDE_FRAMEWORKS)
    add_executable(test_workspace_controller
        daemon/test_workspace_controller.cpp)
    target_link_libraries(test_workspace_controller PRIVATE pz_test_fake_screens Qt6::Test Qt6::Core Qt6::Gui
        plasmazones_core PhosphorWorkspaces::PhosphorWorkspaces PhosphorEngine::PhosphorEngine
        PhosphorScreens::PhosphorScreens PhosphorProtocol::PhosphorProtocol PhosphorShortcuts::PhosphorShortcuts)
    add_test(NAME test_workspace_controller COMMAND test_workspace_controller)
endif()

# PlasmaZonesApps::openEditor launches mullion with EditorCommandLine flags,
# and openSettings launches facet with dynamic PATH/applicationDir resolution
# and XDG_ACTIVATION_TOKEN propagation.
add_executable(test_plasmazones_apps daemon/test_plasmazones_apps.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/plasmazonesapps.cpp)
target_include_directories(test_plasmazones_apps PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_link_libraries(test_plasmazones_apps PRIVATE Qt6::Test Qt6::Core plasmazones_core)
add_test(NAME test_plasmazones_apps COMMAND test_plasmazones_apps)

# KCM About settings launcher: facet launch, --module/--page arguments,
# dynamic binary resolution, and XDG_ACTIVATION_TOKEN propagation.
add_executable(test_kcm_settings_launcher kcm/test_kcm_settings_launcher.cpp
    ${PROJECT_SOURCE_DIR}/kcm/about/settingslauncher.cpp)
target_include_directories(test_kcm_settings_launcher PRIVATE ${PROJECT_SOURCE_DIR}/kcm/about)
target_link_libraries(test_kcm_settings_launcher PRIVATE Qt6::Test Qt6::Core)
add_test(NAME test_kcm_settings_launcher COMMAND test_kcm_settings_launcher)

if(PLASMAZONES_USE_KDE_FRAMEWORKS)
    add_executable(test_kcm_about kcm/test_kcm_about.cpp
        ${PROJECT_SOURCE_DIR}/kcm/about/kcmabout.cpp
        ${PROJECT_SOURCE_DIR}/kcm/about/kcmabout.h
        ${PROJECT_SOURCE_DIR}/kcm/about/settingslauncher.cpp)
    target_include_directories(test_kcm_about PRIVATE ${PROJECT_SOURCE_DIR}/kcm/about)
    target_compile_definitions(test_kcm_about PRIVATE PLASMAZONES_VERSION="${PROJECT_VERSION}")
    target_link_libraries(test_kcm_about PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        KF6::KCMUtils
        PhosphorPaths::PhosphorPaths
        PhosphorWayland::PhosphorWayland)
    add_test(NAME test_kcm_about COMMAND test_kcm_about)
endif()

# The notification that the KWin effect does not run: its button opens the
# Desktop Effects page. The test plays the notification server on its private bus.
add_executable(test_effects_notification daemon/test_effects_notification.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/desktopnotification.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/effectsnotification.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/effectsnotification.h
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/plasmazonesapps.cpp)
target_include_directories(test_effects_notification PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_link_libraries(test_effects_notification PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::DBus plasmazones_core)
add_test(NAME test_effects_notification COMMAND test_effects_notification)

# Session lock monitor over isolated mock ScreenSaver and login1 services.
add_executable(test_session_lock_monitor daemon/test_session_lock_monitor.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/sessionlockmonitor.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/sessionlockmonitor.h)
target_include_directories(test_session_lock_monitor PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_link_libraries(test_session_lock_monitor PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_core)
add_test(NAME test_session_lock_monitor COMMAND test_session_lock_monitor)

# DaemonInstance single-instance lock and --replace handoff over
# SingleInstanceSocket in isolated temporary directories.
add_executable(test_daemon_instance daemon/test_daemon_instance.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/daemoninstance.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/daemoninstance.h)
target_include_directories(test_daemon_instance PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_link_libraries(test_daemon_instance PRIVATE Qt6::Test Qt6::Core PhosphorIpc::PhosphorIpcCore
    PhosphorEngineRuntime::PhosphorEngineRuntime)
add_test(NAME test_daemon_instance COMMAND test_daemon_instance)

# Dual-socket placement IPC server exercised through plasmazonesctl.
add_executable(test_daemon_ipc_server daemon/test_daemon_ipc_server.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/compositorwindowscreens.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/compositorwindowscreens.h
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/daemonipcserver.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/daemonipcserver.h)
target_include_directories(test_daemon_ipc_server PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_compile_definitions(test_daemon_ipc_server PRIVATE
    PLASMAZONESCTL_EXECUTABLE="$<TARGET_FILE:plasmazonesctl>"
    PLASMAZONES_PLACEMENT_PLUGIN_REL_DIR="${PLASMAZONES_PLACEMENT_PLUGIN_REL_DIR}"
    PLASMAZONES_PLACEMENT_PLUGIN_DIR="${PLASMAZONES_PLACEMENT_PLUGIN_DIR}")
target_link_libraries(test_daemon_ipc_server PRIVATE
    pz_test_fake_screens
    Qt6::Test
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    plasmazones_core
    PhosphorEngineRules::PhosphorEngineRules
    PhosphorEngineRuntime::PhosphorEngineRuntime
    PhosphorIpc::PhosphorIpcCore
    PhosphorLayer::PhosphorLayer
    PhosphorPlacementIpc::PhosphorPlacementIpc
    PhosphorPlacementIpcBridge::PhosphorPlacementIpcBridge
    PhosphorPlacementIpcHost::PhosphorPlacementIpcHost
    PhosphorProtocol::PhosphorProtocol
    PhosphorRules::PhosphorRules
    PhosphorWorkspaces::PhosphorWorkspaces)
add_dependencies(test_daemon_ipc_server plasmazonesctl)
foreach(_mode_plugin PhosphorSnapModePlugin PhosphorAutotileModePlugin PhosphorScrollModePlugin)
    if(TARGET ${_mode_plugin})
        add_dependencies(test_daemon_ipc_server ${_mode_plugin})
    endif()
endforeach()
add_test(NAME test_daemon_ipc_server COMMAND test_daemon_ipc_server)

# Compositor window-screen forwarding and WindowTracker::setWindowScreenResolver
# wiring across daemon restarts, reconnects, real moves, closes, and teardowns.
add_executable(test_daemon_window_screen_resolver daemon/test_daemon_window_screen_resolver.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/compositorwindowscreens.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/compositorwindowscreens.h
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/daemonipcserver.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/daemonipcserver.h)
target_include_directories(test_daemon_window_screen_resolver PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_link_libraries(test_daemon_window_screen_resolver PRIVATE
    pz_test_fake_screens
    Qt6::Test
    Qt6::Core
    Qt6::Gui
    plasmazones_core
    PhosphorEngine::PhosphorEngine
    PhosphorEngineRules::PhosphorEngineRules
    PhosphorEngineRuntime::PhosphorEngineRuntime
    PhosphorIpc::PhosphorIpcCore
    PhosphorLayer::PhosphorLayer
    PhosphorPlacementIpc::PhosphorPlacementIpc
    PhosphorPlacementIpcBridge::PhosphorPlacementIpcBridge
    PhosphorPlacementIpcHost::PhosphorPlacementIpcHost
    PhosphorProtocol::PhosphorProtocol
    PhosphorRules::PhosphorRules
    PhosphorScreens::PhosphorScreens
    PhosphorWorkspaces::PhosphorWorkspaces
    PhosphorZones::PhosphorZones)
add_test(NAME test_daemon_window_screen_resolver COMMAND test_daemon_window_screen_resolver)

# The tables of the targets of the daemon, the schemas of docs/plasmazonesctl.md, and plasmazonesctl with its
# completion scripts on a socket of the daemon.
add_executable(test_plasmazonesctl_reference daemon/test_plasmazonesctl_reference.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/compositorwindowscreens.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/compositorwindowscreens.h
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/daemonipcserver.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/daemonipcserver.h)
target_include_directories(test_plasmazonesctl_reference PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_compile_definitions(test_plasmazonesctl_reference PRIVATE
    PLASMAZONESCTL_EXECUTABLE="$<TARGET_FILE:plasmazonesctl>"
    PLASMAZONESCTL_COMPLETIONS_DIR="$<TARGET_PROPERTY:plasmazonesctl,BINARY_DIR>"
    PLASMAZONESCTL_SCHEMAS_FILE="${PROJECT_SOURCE_DIR}/docs/plasmazonesctl.schemas.json")
target_link_libraries(test_plasmazonesctl_reference PRIVATE
    pz_test_fake_screens
    Qt6::Test
    Qt6::Core
    Qt6::Gui
    plasmazones_core
    PhosphorEngineRules::PhosphorEngineRules
    PhosphorEngineRuntime::PhosphorEngineRuntime
    PhosphorIpc::PhosphorIpcCore
    PhosphorLayer::PhosphorLayer
    PhosphorPlacementIpc::PhosphorPlacementIpc
    PhosphorPlacementIpcHost::PhosphorPlacementIpcHost
    PhosphorRules::PhosphorRules)
add_dependencies(test_plasmazonesctl_reference plasmazonesctl plasmazonesctl_completions)
add_test(NAME test_plasmazonesctl_reference COMMAND test_plasmazonesctl_reference)

# A mistake in config.json, while the engine of the daemon runs and at its start.
add_executable(test_daemon_settings_file daemon/test_daemon_settings_file.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/desktopnotification.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/settingsfilenotification.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/settingsfilenotification.h)
target_include_directories(test_daemon_settings_file PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_link_libraries(test_daemon_settings_file PRIVATE
    pz_test_fake_screens
    Qt6::Test
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    plasmazones_core
    PhosphorEngineRules::PhosphorEngineRules
    PhosphorEngineRuntime::PhosphorEngineRuntime
    PhosphorFsLoader::PhosphorFsLoader
    PhosphorLayer::PhosphorLayer
    PhosphorRules::PhosphorRules)
add_test(NAME test_daemon_settings_file COMMAND test_daemon_settings_file)

# Hot-path compositor bridge IPC latency benchmark (IpcPlacementTransport ->
# IpcRouter -> BridgeTarget -> EngineRuntime, including SCM_RIGHTS memfd pass).
add_executable(bench_bridge_ipc daemon/bench_bridge_ipc.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/compositorwindowscreens.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/compositorwindowscreens.h
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/daemonipcserver.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/host/daemonipcserver.h)
target_include_directories(bench_bridge_ipc PRIVATE ${PROJECT_SOURCE_DIR}/plasmazones/src)
target_link_libraries(bench_bridge_ipc PRIVATE
    pz_test_fake_screens
    Qt6::Test
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    plasmazones_core
    PhosphorEngineRules::PhosphorEngineRules
    PhosphorEngineRuntime::PhosphorEngineRuntime
    PhosphorIpc::PhosphorIpcCore
    PhosphorLayer::PhosphorLayer
    PhosphorPlacementIpc::PhosphorPlacementIpc
    PhosphorPlacementIpcBridge::PhosphorPlacementIpcBridge
    PhosphorPlacementIpcHost::PhosphorPlacementIpcHost
    PhosphorProtocol::PhosphorProtocol
    PhosphorRules::PhosphorRules
    PhosphorWorkspaces::PhosphorWorkspaces)
add_test(NAME bench_bridge_ipc COMMAND bench_bridge_ipc)
set_tests_properties(bench_bridge_ipc PROPERTIES LABELS "bench" TIMEOUT 900)

# ─── ABOVE THIS LINE: ADD NEW TESTS ───
# The shared sweep: a private-bus TEST_LAUNCHER and a per-target XDG sandbox
# (XDG_{CONFIG,DATA,STATE,CACHE}_HOME in the build tree) for every test of this
# folder, and QT_QPA_PLATFORM=offscreen. The bus config declares no service
# directories, so the installed daemon is not activated on the private bus,
# where it would hold the test's stdout open and hang ctest after the test
# passed. It reads the TESTS of this folder, so a test registered below it runs
# on the user's session bus and in the user's ~/.config. The root
# CMakeLists.txt stops the configure when that happens.
phosphor_apply_directory_test_isolation()
plasmazones_finish_test_directory()

# Environment of single tests, after the isolation, which they append to.
# The drop-proxy drag test resolves the cursor's screen through the QScreen
# under it and registers its proxy under that screen's identifier. The sweep's
# unnamed single offscreen screen identifies as the empty string, which the
# registration refuses; the named config gives it a real id.
# No if(TARGET ...) guard: test_windowdrag_drop_proxy is declared
# unconditionally above, and set_property(TEST <missing>) is a hard CMake
# error, so the guard could only ever hide a rename.
phosphor_append_test_environment(test_windowdrag_drop_proxy
    "QT_QPA_PLATFORM=offscreen:configfile=${CMAKE_CURRENT_SOURCE_DIR}/helpers/two-screens.json")

# The F724 batch row writes the primary screen's assignment by its identifier,
# which the unnamed offscreen screen does not have. Same named config.
phosphor_append_test_environment(test_layout_adaptor_signals
    "QT_QPA_PLATFORM=offscreen:configfile=${CMAKE_CURRENT_SOURCE_DIR}/helpers/two-screens.json")

# Shared QRhi device-loss recovery runs on the CPU Null RHI backend.
phosphor_append_test_environment(test_kwin_surface_presentation "QSG_RHI_BACKEND=null")
