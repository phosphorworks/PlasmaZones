# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# PlasmaZones KWin Effect (C++ Plugin) — requires KWin from Plasma 6.7+
# (prePaintWindow(RenderView*,...), paintWindow(Region), no postPaintWindow).
#
# Builds against Plasma 6.7 AND 6.8. The two differ in the effect API at three
# seams (bool paint hooks, the new RenderDevice type, and a per-device
# Scene::renderer), all of them isolated in kwincompat.h and selected by the
# PLASMAZONES_KWIN_PAINT_RETURNS_BOOL definition set below; no function body in
# this tree is version-conditional. Both versions are supported because the
# distro channels reach 6.8 weeks apart, and a source tree that only built
# against 6.8 would leave every lagging channel with no package at all.
# The Arch, Fedora and Nix jobs of .github/workflows/ci.yml compile the 6.8
# half. Only the Debian jobs of plasmazones-release.yml in the packaging
# repository compile the 6.7 half, against Debian's KWin 6.7. They run nightly
# and on each pull request there that changes a recipe or that workflow.
#
# The 6.7 half comes OUT once every channel the release pipeline builds for
# (Debian unstable, Fedora, openSUSE Tumbleweed) and nixpkgs carries KWin 6.8.
# For the release channels that is answered by
# .github/workflows/plasmazones-rebuild-watch.yml of the packaging repository,
# which queries each one's current KWin on a schedule (arch, debian-unstable, fedora-<N>, opensuse-tumbleweed).
# It does not probe nixpkgs; for that, read the `nix` jobs' configure line below
# ("bool paint API selected" once the locked nixpkgs has moved to 6.8). When
# none of them still reports 6.7, delete kwincompat.h, fold the *Impl bodies
# back into the overrides, and raise the floor here and in the recipes of the
# packaging repository to 6.8.
#
# Only included via add_subdirectory() from the top-level project; the
# parent provides cmake_minimum_required, project(), ECM, and Qt. Calling
# project() here would re-run compiler detection and double-include
# KDECompilerSettings.

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Widgets dropped — no QWidget / QtWidgets usage in kwin-effect/.
# Qml/Quick dropped — snap-assist capture renders windows into a GLFramebuffer
# directly (KWin 6.7 removed the OffscreenQuickScene readback that needed them).
find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui DBus Svg)
set(QT_DEFAULT_MAJOR_VERSION 6)

# Find KWin for effect development
find_package(KWin 6.7 REQUIRED)

# KColorScheme: the compositor-drawn scrolling tab pills resolve their
# theme colors (the negative/urgent red in particular) from the active KDE
# color scheme, the way Kirigami's desktop platform plugin does — and that
# plugin reads them through this very library. The effect has no QML engine
# so Kirigami itself is unusable here; KColorScheme is the C++ source of
# truth beneath it. This is the first KF6 dependency the effect declares
# explicitly; kcoreaddons_add_plugin already rides KF6CoreAddons in via
# KWin's own find_dependency.
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS ColorScheme)

# libepoxy: snap-assist thumbnail dma-buf export (Phase-0 spike) uses
# EGL_MESA_image_dma_buf_export to hand the rendered OffscreenQuickScene
# texture to the daemon zero-copy. epoxy provides the EGL/GL entry points
# (eglExportDMABUFImageMESA et al.) the effect calls; KWin itself links it,
# so it is always present where the effect runs.
find_package(PkgConfig REQUIRED)
pkg_check_modules(Epoxy REQUIRED IMPORTED_TARGET epoxy)

# KWin effect plugins link against libkwin. Log the build-time version so
# packagers can verify compatibility (patch releases are ABI-compatible).
if(KWin_FOUND AND KWin_DIR)
    file(READ "${KWin_DIR}/KWinConfigVersion.cmake" _kwin_version_file)
    string(REGEX MATCH "set\\(PACKAGE_VERSION \"([0-9.]+)\"\\)" _ "${_kwin_version_file}")
    if(CMAKE_MATCH_1)
        message(STATUS "PlasmaZones KWin effect: building against KWin ${CMAKE_MATCH_1} (plugin IID locked; rebuild when KWin updates)")
        set(_pz_kwin_version "${CMAKE_MATCH_1}")
    endif()
endif()

# Which side of the paint-hook API change this KWin is on. 6.7.90 is Plasma 6.8
# Beta 1, where paintScreen/paintWindow/drawWindow began returning bool to report
# a failed paint instead of void, and Scene::renderer() began taking the
# RenderDevice its ItemRenderer belongs to. kwincompat.h is the only place that
# reads this; see the header of this file for when the 6.7 side is removed.
#
# An UNDETECTABLE version (a format change in KWinConfigVersion.cmake, so the
# regex above finds nothing) falls to the 6.7 signatures and fails loudly at
# compile time on a 6.8 tree, rather than being silently assumed either way.
# A MISSING version file is not one of these cases: find_package(KWin 6.7
# REQUIRED) above has already failed by then.
set(PZ_KWIN_PAINT_RETURNS_BOOL 0)
if(_pz_kwin_version AND _pz_kwin_version VERSION_GREATER_EQUAL 6.7.90)
    set(PZ_KWIN_PAINT_RETURNS_BOOL 1)
    message(STATUS "PlasmaZones KWin effect: bool paint API selected for KWin ${_pz_kwin_version} (bool paint hooks, per-device ItemRenderer)")
else()
    message(STATUS "PlasmaZones KWin effect: void paint API selected for KWin ${_pz_kwin_version} (void paint hooks, single ItemRenderer)")
endif()

# Which way OffscreenData gives the present quad its texcoords. On KWin 6.8.0 to
# 6.8.3, the offscreen window texture has a FlipY content transform, so the
# texcoords are top-down. KWin 6.8.4 sets that transform to Normal (KWin
# e8c050b39d, from master 34e2286c), so the texcoords are bottom-up, as on 6.7.
# Master (6.8.80) has had this change since 2026-11-22. When this value
# followed the paint API only, a 6.8.4 build corrected a flip that KWin no
# longer makes, and each redirected window was drawn upside down.
#
# The effect decides from the KWin that RUNS it (kwincompat.h,
# offscreenorientation.h), because a patch release keeps the plugin ABI: an
# effect built against 6.8.3 loads into 6.8.4 and must not flip there
# (PlasmaZones#110). This value is used only when the running version cannot
# be read.
set(PZ_KWIN_OFFSCREEN_TEXCOORDS_TOP_DOWN 0)
if(PZ_KWIN_PAINT_RETURNS_BOOL AND _pz_kwin_version VERSION_LESS 6.8.4)
    set(PZ_KWIN_OFFSCREEN_TEXCOORDS_TOP_DOWN 1)
endif()
message(STATUS "PlasmaZones KWin effect: offscreen texcoords top-down=${PZ_KWIN_OFFSCREEN_TEXCOORDS_TOP_DOWN} for KWin ${_pz_kwin_version}")

# Tell AutoMoc about KWin's effect factory macro (suppresses false positive warning)
list(APPEND CMAKE_AUTOMOC_MACRO_NAMES "KWIN_EFFECT_FACTORY_SUPPORTED")

# Effect sources
set(plasmazones_effect_SRCS
    plasmazoneseffect/plasmazoneseffect.cpp
    plasmazoneseffect/plasmazoneseffect.h
    plasmazoneseffect/lifecycle.cpp
    plasmazoneseffect/lifecycle_wiring.cpp
    plasmazoneseffect/preset_sweep.cpp
    plasmazoneseffect/lifecycle_wiring_daemon.cpp
    plasmazoneseffect/lifecycle_wiring_drag.cpp
    plasmazoneseffect/decoration_appearance.cpp
    plasmazoneseffect/decorations.cpp
    plasmazoneseffect/decoration_teardown.cpp
    plasmazoneseffect/decoration_render.cpp
    plasmazoneseffect/surfacelayers.cpp
    plasmazoneseffect/surface_backdrop.cpp
    plasmazoneseffect/surface_capture.cpp
    plasmazoneseffect/surface_gating.cpp
    plasmazoneseffect/decoration_rules.cpp
    plasmazoneseffect/surface_audio.cpp
    plasmazoneseffect/window_identity.cpp
    plasmazoneseffect/mouse_drag.cpp
    plasmazoneseffect/window_filtering.cpp
    plasmazoneseffect/window_query.cpp
    plasmazoneseffect/window_query.h
    plasmazoneseffect/screens.cpp
    plasmazoneseffect/screens_fill.cpp
    plasmazoneseffect/window_lifecycle.cpp
    plasmazoneseffect/window_connections.cpp
    plasmazoneseffect/window_output_connections.cpp
    plasmazoneseffect/window_metadata_connections.cpp
    plasmazoneseffect/window_moveresize_connections.cpp
    plasmazoneseffect/centered_resize.cpp
    plasmazoneseffect/resize_follow.cpp
    plasmazoneseffect/snap_hold.cpp
    plasmazoneseffect/window_desktop_connections.cpp
    plasmazoneseffect/window_context_hold.cpp
    plasmazoneseffect/daemon_bringup.cpp
    plasmazoneseffect/daemon_settings.cpp
    plasmazoneseffect/daemon_settings_scrolltabs.cpp
    plasmazoneseffect/daemon_apply.cpp
    plasmazoneseffect/size_restore.cpp
    plasmazoneseffect/rule_invalidation.cpp
    plasmazoneseffect/drag_snap.cpp
    plasmazoneseffect/window_geometry_apply.cpp
    plasmazoneseffect/window_placement_lock.cpp
    plasmazoneseffect/drag_end.cpp
    plasmazoneseffect/input_filter.cpp
    plasmazoneseffect/input_filter.h
    plasmazoneseffect/touchpad_gesture_filter.cpp
    plasmazoneseffect/touchpad_gesture_filter.h
    plasmazoneseffect/paint_pipeline.cpp
    plasmazoneseffect/scroll_clip.cpp
    plasmazoneseffect/paint_shader_window.cpp
    plasmazoneseffect/paint_capture.cpp
    plasmazoneseffect/paint_internal.h
    plasmazoneseffect/shader_transitions.cpp
    plasmazoneseffect/shader_config_dbus.cpp
    plasmazoneseffect/shader_textures.cpp
    plasmazoneseffect/surface_compile.cpp
    plasmazoneseffect/shader_resolve.cpp
    plasmazoneseffect/shader_resolve.h
    plasmazoneseffect/shader_internal.h
    plasmazoneseffect/surface_types.h
    plasmazoneseffect/transition_types.h
    plasmazoneseffect/effect_state.h
    plasmazoneseffect/types.h
    plasmazoneseffect/surface_fold.h
    plasmazoneseffect/surfacecanvas.h
    transitions/shadertransitionmanager.h
    transitions/shadertransitionmanager.cpp
    transitions/desktoptransitionmanager.cpp
    transitions/desktoptransitioncapture.cpp
    transitions/desktoptransitionshader.cpp
    transitions/desktoptransitionteardown.cpp
    transitions/desktoplegkind.h
    transitions/desktoptransitionmanager.h
    transitions/striptransitionmanager.cpp
    transitions/striptransitionshader.cpp
    transitions/striptransitionmanager.h
    transitions/transitionpasshelpers.cpp
    transitions/transitionpasshelpers.h
    pointer/pointerdecorationpass.cpp
    pointer/pointerdecorationpass.h
    pointer/pointerdecorationshader.cpp
    pointer/pointerdecorationpaint.cpp
    tilinghandler/tilinghandler.cpp
    tilinghandler/tilinghandler.h
    tilinghandler/minimizefloat.cpp
    tilinghandler/outputchange.cpp
    tilinghandler/signals.cpp
    tilinghandler/screenschanged.cpp
    tilinghandler/state.cpp
    tilinghandler/windowedfullscreen.cpp
    tilinghandler/claimhost_kwin.cpp
    tilinghandler/claimhost_kwin.h
    tilinghandler/placementhandback.cpp
    tilinghandler/untilediff.cpp
    tilinghandler/pretilegeometry.cpp
    tilinghandler/floatcleanup.cpp
    tilinghandler/tiling.cpp
    tilinghandler/framecentering.cpp
    tilinghandler/wiring.cpp
    tilinghandler/wheelchord.cpp
    tilinghandler/scrolltabs.cpp
    tilinghandler/fullscreenhold.cpp
    tilinghandler/evacuees.cpp
    handlers/snaphandler.cpp
    handlers/snaphandler.h
    handlers/navigationhandler.cpp
    handlers/navigationhandler.h
    handlers/screenchangehandler.cpp
    handlers/screenchangehandler_settle.cpp
    handlers/screenchangehandler.h
    handlers/snapassisthandler.cpp
    handlers/snapassisthandler.h
    handlers/dragtracker.cpp
    handlers/dragtracker.h
    compositor/iplacementtransport.h
    compositor/placementsocketpath.h
    compositor/kwinhost.h
    compositor/kwinhost.cpp
    compositor/snapassistthumbnailcapture.cpp
    compositor/snapassistthumbnailcapture.h
    compositor/snapassistcapturehelpers.h
    compositor/dmabufthumbnaildecisions.h
    compositor/windowanimator.cpp
    compositor/windowanimator.h
    compositor/stripviewanimator.cpp
    compositor/stripviewanimator.h
    compositor/resizefollow.cpp
    compositor/resizefollow.h
    compositor/resizefollowdecisions.h
    compositor/scrolltabindicatorpainter.cpp
    compositor/scrolltabindicatorpainter_raster.cpp
    compositor/scrolltabindicatorpainter.h
    compositor/compositorclock.cpp
    compositor/compositorclock.h
    compositor/deferredwindowcommits.h
    compositor/scrollbehaviourparse.h
    # virtualscreenid moved to libs/phosphor-identity (PhosphorIdentity::VirtualScreenId).
    # Consumers include <PhosphorIdentity/VirtualScreenId.h> directly; reachable
    # transitively via PhosphorCompositor::PhosphorCompositor's PhosphorIdentity link.
    compositor/floatingcache.h
    compositor/zonecache.h
    compositor/effectlogging.h
    kwincompat.h
)

# The effect code that needs no running compositor, in a static library the
# unit tests link (phosphor-works-archive/workspace#26): the claim ledgers' release
# algorithms over a ClaimHost seam. It must not link KWin::kwin, so a KWin
# include in it fails to compile here before it can reach a test. PIC because
# it goes into the plugin, a shared module.
add_library(plasmazones_effect_claims STATIC
    tilinghandler/claimledger.cpp
    tilinghandler/claimledger.h
    tilinghandler/retainedscrollscreens.h
    tilinghandler/stripretire.h
    plasmazoneseffect/placementrecord.h
    plasmazoneseffect/windowlayersnapshot.h
    plasmazoneseffect/chordbuttonhold.h
    plasmazoneseffect/touchpad_gesture_router.cpp
    plasmazoneseffect/touchpad_gesture_router.h
)
set_target_properties(plasmazones_effect_claims PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(plasmazones_effect_claims PUBLIC
    Qt6::Core
    PhosphorCompositor::PhosphorCompositor
    PhosphorEngine::PhosphorEngine
    PhosphorProtocol::PhosphorProtocol
)
target_include_directories(plasmazones_effect_claims PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Create the KWin effect plugin using KDE's plugin macro
# This installs to ${KDE_INSTALL_PLUGINDIR}/kwin/effects/plugins/
kcoreaddons_add_plugin(kwin_effect_plasmazones
    SOURCES ${plasmazones_effect_SRCS}
    INSTALL_NAMESPACE "kwin/effects/plugins"
)
# KWin loads the effect from its plugin directory; the Phosphor libraries it
# links are PlasmaZones' embedded copies, in the private directory.
plasmazones_private_rpath(_plasmazones_effect_rpath "${KDE_INSTALL_PLUGINDIR}/kwin/effects/plugins")
set_target_properties(kwin_effect_plasmazones PROPERTIES INSTALL_RPATH "${_plasmazones_effect_rpath}")
phosphor_install_embedded(FOR kwin_effect_plasmazones)

# The first two are read only by kwincompat.h, which is where every 6.7-vs-6.8
# API difference in this tree lives. The build version is logged at effect start
# (lifecycle.cpp) beside the running one. PRIVATE: nothing outside the plugin
# includes that header.
target_compile_definitions(kwin_effect_plasmazones
    PRIVATE PLASMAZONES_KWIN_PAINT_RETURNS_BOOL=${PZ_KWIN_PAINT_RETURNS_BOOL}
            PLASMAZONES_KWIN_OFFSCREEN_TEXCOORDS_TOP_DOWN=${PZ_KWIN_OFFSCREEN_TEXCOORDS_TOP_DOWN}
            "PLASMAZONES_KWIN_BUILD_VERSION=\"${_pz_kwin_version}\"")

# Keep the epoxy TU out of the Unity (jumbo) build (root sets CMAKE_UNITY_BUILD
# ON). snapassistthumbnailcapture.cpp must include epoxy/gl.h before any other
# GL header; jumbo-grouping it with the other effect sources (which pull in
# KWin's GL headers) would break that ordering.
set_source_files_properties(compositor/snapassistthumbnailcapture.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
# Same ordering rule for the tab-indicator painter: it includes <epoxy/gl.h>
# and calls gl* entry points directly, so epoxy must come before any other GL
# header in its TU. Jumbo-grouping it with sources that pull in KWin's GL
# headers would break that ordering.
set_source_files_properties(compositor/scrolltabindicatorpainter.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
# The tab-indicator rasterizer carries a file-local helper set with generic
# names (withAlpha, blend, cornerPath, the axis structs). Same prophylactic
# rule as the transition TUs below: keep it out of the blob rather than
# auditing those names against every other blob member for all time.
set_source_files_properties(compositor/scrolltabindicatorpainter_raster.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
# All four TUs of DesktopTransitionManager stay out of the Unity blob.
#
# None of them fixes a PRESENT collision. The helpers that used to be
# file-local to these TUs (drawDesktopBlendQuad, translatePackParams,
# captureFormatFor, allocateOutputTexture) were lifted into the named
# TransitionPass namespace in transitionpasshelpers.cpp when the strip pass
# arrived, so the desktop TUs no longer carry anonymous-namespace entities
# that could collide inside a blob at all.
#
# The exclusion is a uniform prophylactic rule instead: this class is split by
# concern across four files that freely add file-local helpers, and a future one
# sharing a name with any other blob member would fail the build in a way that
# reads as unrelated. Keeping the whole class out costs only blob parallelism
# and cross-TU inlining, neither of which matters for four small TUs.
set_source_files_properties(transitions/desktoptransitionmanager.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(transitions/desktoptransitioncapture.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(transitions/desktoptransitionshader.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(transitions/desktoptransitionteardown.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
# StripTransitionManager's TUs and the shared pass helpers follow the same
# prophylactic rule as the desktop set above: concern-split TUs that freely
# add file-local helpers stay out of the blob wholesale rather than being
# audited for collisions one name at a time.
set_source_files_properties(transitions/striptransitionmanager.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(transitions/striptransitionshader.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(transitions/transitionpasshelpers.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
# PointerDecorationPass follows the same prophylactic rule: three
# concern-split TUs that carry file-local helpers with generic names (the
# uniform element-name tables, includePathsFrom) stay out of the blob rather
# than being audited for collisions one name at a time.
set_source_files_properties(pointer/pointerdecorationpass.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(pointer/pointerdecorationshader.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(pointer/pointerdecorationpaint.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

# Link required libraries
target_link_libraries(kwin_effect_plasmazones PRIVATE
    plasmazones_effect_claims
    # The wobble-lattice integrator, shared with the animation preview of the
    # settings app (libs/plasmazones-mesh-sim).
    plasmazones_mesh_sim
    KWin::kwin
    # The suite's shared shader trees and PlasmaZones' catalog, composed from
    # the suite folder's name: the effect runs in KWin and names no folder.
    PhosphorPaths::PhosphorPaths
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    Qt6::Svg
    KF6::ColorScheme
    PhosphorCompositor::PhosphorCompositor
    PhosphorIpc::PhosphorIpcCore
    PhosphorPlacementIpc::PhosphorPlacementIpc
    PhosphorPlacementIpcBridge::PhosphorPlacementIpcBridge
    # `handlers/snaphandler.h` and `daemon_bringup.cpp` directly include
    # `<PhosphorEngine/EngineTypes.h>` for RestoreReason. Direct include →
    # direct link, matching the PhosphorAnimation rationale below.
    PhosphorEngine::PhosphorEngine
    PhosphorProtocol::PhosphorProtocol
    # Explicit link: `compositorclock.h`, `windowanimator.h` and
    # `stripviewanimator.h` directly
    # include `<PhosphorAnimation/...>`. PhosphorCompositor does NOT link
    # PhosphorAnimation, so this is a genuine direct dependency, not a
    # transitive re-export. Named here so the link graph matches the
    # include graph.
    PhosphorAnimation::PhosphorAnimation
    # PhosphorRules: the unified LGPL rule engine. The effect resolves
    # its per-window animation overrides AND its exclusion gates through
    # RuleEvaluator over slices of rules.json — the snap-drag gate binds
    # `ExclusionRules::excludePlacementRulesFrom`, the decoration gate
    # `ExclusionRules::excludeDecorationsRulesFrom`, and the animation gate
    # `ExclusionRules::excludeAnimationsRulesFrom`, all filtering the
    # same unified rule-store push that drives the OverrideAnimation*
    # pipeline. Both the effect and the daemon link this one library so
    # there is exactly one match-code implementation (GPL->LGPL link is
    # fine).
    PhosphorRules::PhosphorRules
    # The rule action vocabulary, which the effect registers at its
    # construction, and the exclusion slicers.
    PhosphorEngineRules::PhosphorEngineRules
    # ShaderIncludeResolver: kwin-effect resolves `#include` directives
    # in animation shader source so the canonical header inlines before
    # the `#define PHOSPHOR_KWIN` injection selects its default-block
    # branch (KWin::GLShader's classic-GL pipeline doesn't bind UBOs).
    PhosphorShaders::PhosphorShaders
    # PhosphorSurface: the surface-shader pack registry/contract. The effect
    # compiles the selected surface pack (window border / rounded corners) from
    # phosphor-shader-packs via SurfaceShaderRegistry, the third shader-pack category
    # alongside animations + overlay shaders. GPL->LGPL link is fine.
    PhosphorSurface::PhosphorSurface
    # PhosphorPointer: the pointer-shader pack registry, contract, profile and
    # the shared PointerHistory sampler. The effect runs the user's pointer
    # chain as a screen-space pass over the finished frame
    # (kwin-effect/pointer). Fourth pack family alongside animations, overlays
    # and surfaces. GPL->LGPL link is fine.
    PhosphorPointer::PhosphorPointer
    # PhosphorAudio: native PipeWire audio spectrum provider (Qt-Core-only).
    # The effect runs its own PipeWireSpectrumProvider to feed audio-reactive
    # surface decorations (border-audio), because the daemon does not export
    # the spectrum over the low-frequency D-Bus config channel. GPL->LGPL link
    # is fine.
    PhosphorAudio::PhosphorAudio
    # libepoxy: EGL dma-buf export entry points for snap-assist thumbnail
    # zero-copy delivery (snapassistthumbnailcapture.cpp). Qt6::DBus's
    # QDBusUnixFileDescriptor carries the exported fd to the daemon.
    PkgConfig::Epoxy
)

# Include directories
target_include_directories(kwin_effect_plasmazones PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}
)

# Note: metadata.json is embedded in the plugin binary via Q_PLUGIN_METADATA in
# the KWIN_EFFECT_FACTORY_SUPPORTED macro. The source file MUST include
# "plasmazoneseffect.moc" at the end for MOC to process the generated Q_OBJECT class.

