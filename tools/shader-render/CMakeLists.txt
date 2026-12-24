# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# plasmazones-shader-render — headless offscreen renderer for the
# bundled shader catalog.  Used by the documentation site
# (phosphor-works.org/plasmazones/shaders/) and anyone who
# needs reproducible shader previews without a display, compositor,
# or screen-capture tool.

find_package(Qt6 ${QT_MIN_VERSION} CONFIG REQUIRED COMPONENTS
    Core
    Gui
    Qml
    Quick
)

# QRhi lives in QtGui's "rhi/" tree which is still a partially-private
# header set in Qt 6.11 (public API, versioned include path only exposed
# via GuiPrivate). We need it to drive the offscreen QQuickRenderControl
# path — no public alternative.
#
# Fedora ships `Qt6::GuiPrivate` / `Qt6::QuickPrivate` as targets defined
# inside Qt6GuiConfig / Qt6QuickConfig rather than as standalone
# Qt6GuiPrivateConfig.cmake files; the COMPONENTS dispatch then fails
# even though the targets already exist. Mirror the guarded pattern from
# the project's top-level CMakeLists.txt so the tool builds on both
# Arch/openSUSE-style and Fedora-style Qt6 layouts.
if(NOT TARGET Qt6::GuiPrivate)
    find_package(Qt6GuiPrivate ${QT_MIN_VERSION} CONFIG REQUIRED)
endif()
if(NOT TARGET Qt6::QuickPrivate)
    find_package(Qt6QuickPrivate ${QT_MIN_VERSION} CONFIG REQUIRED)
endif()

set(shader_render_SRCS
    main.cpp
    renderer.h
    renderer.cpp
    layoutloader.h
    layoutloader.cpp
    metadataloader.h
    metadataloader.cpp
    audiomock.h
    audiomock.cpp
    encoder.h
    encoder.cpp
    colorutil.h
    pointerdriver.h
    pointerdriver.cpp
    animationdriver.h
    animationdriver.cpp
)

add_executable(plasmazones-shader-render ${shader_render_SRCS})

target_link_libraries(plasmazones-shader-render PRIVATE
    PhosphorPaths::PhosphorPaths
    Qt6::Core
    Qt6::Gui
    Qt6::GuiPrivate
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickPrivate
    PhosphorRendering::PhosphorRendering
    PhosphorShaders::PhosphorShaders
    PhosphorWayland::PhosphorWayland
    PhosphorAudio::PhosphorAudio
    # PointerHistory / PointerUniformExtension, so a pointer pack is driven by
    # the same sampler and the same uniform tail the compositor and the settings
    # preview use, rather than by a second synthetic implementation here.
    PhosphorPointer::PhosphorPointer
    # AnimationShaderRegistry, applyEffectStaticConfig and the
    # AnimationUniformExtension tail, so an animation pack is set up by the
    # code that every SurfaceAnimator leg runs.
    PhosphorAnimation::PhosphorAnimation
    # The daemon's zone entry scaffold (zoneEntryPrologue / zoneEntryCandidates)
    # lives here. The tool installs the same scaffold so its shader assembly
    # matches the runtime byte-for-byte (see renderer.cpp).
    PhosphorZoneRendering::PhosphorZoneRendering
)

# The overlay and pointer packs of the pinned phosphor-shader-packs tree. The
# tool probes `packs/<family>` under the cwd first (a phosphor-shader-packs
# checkout you are editing), and these absolute paths next, so a run from
# build/ or the scratchpad still renders source packs instead of silently
# falling back to the installed packs, or failing with "layout not found" when
# nothing is installed. The layouts are phosphor-engine-libs' data, so the tool
# also names that tree's data directory.
target_compile_definitions(plasmazones-shader-render PRIVATE
    PZ_SHADER_RENDER_OVERLAY_PACKS_DIR="${PHOSPHOR_OVERLAY_PACKS_DIR}"
    PZ_SHADER_RENDER_POINTER_PACKS_DIR="${PHOSPHOR_POINTER_PACKS_DIR}"
    PZ_SHADER_RENDER_ANIMATION_PACKS_DIR="${PHOSPHOR_ANIMATION_PACKS_DIR}"
    PZ_SHADER_RENDER_ENGINE_DATA_DIR="${PHOSPHOR_ENGINE_LIBS_DATA_DIR}"
)

target_compile_features(plasmazones-shader-render PRIVATE cxx_std_23)

# Don't install by default — this is a developer tool, not a
# user-facing binary.  Enable explicitly if a packager wants it.
#
# GNUInstallDirs BEFORE the option(), not inside the if() below: the help
# string interpolates CMAKE_INSTALL_BINDIR, and included afterwards the
# variable was still empty at that point, so `cmake -LH` showed
# "Install plasmazones-shader-render to ".
include(GNUInstallDirs)
option(PLASMAZONES_INSTALL_SHADER_RENDER_TOOL
    "Install plasmazones-shader-render to ${CMAKE_INSTALL_BINDIR}" OFF)
if(PLASMAZONES_INSTALL_SHADER_RENDER_TOOL)
    install(TARGETS plasmazones-shader-render
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    phosphor_install_embedded(FOR plasmazones-shader-render)
endif()

# ─────────────────────────────────────────────────────────────────
# Tests for the loaders. Pure data parsers — no GPU, no scene graph
# — so they run anywhere ctest does. Compiled only when tools are
# enabled to keep the bare default build small.
# ─────────────────────────────────────────────────────────────────
if(BUILD_TESTING)
    find_package(Qt6 ${QT_MIN_VERSION} CONFIG REQUIRED COMPONENTS Test)

    add_executable(test_shader_render_layoutloader
        tests/test_layoutloader.cpp
        layoutloader.cpp
        layoutloader.h)
    set_target_properties(test_shader_render_layoutloader PROPERTIES AUTOMOC ON)
    target_link_libraries(test_shader_render_layoutloader PRIVATE
        Qt6::Test Qt6::Core Qt6::Gui)
    target_compile_features(test_shader_render_layoutloader PRIVATE cxx_std_23)
    # WORKING_DIRECTORY pinned to the source tree so tests that read
    # sample JSON / fixtures via relative paths don't depend on where
    # ctest is invoked.
    add_test(
        NAME test_shader_render_layoutloader
        COMMAND test_shader_render_layoutloader
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )

    add_executable(test_shader_render_metadataloader
        tests/test_metadataloader.cpp
        metadataloader.cpp
        metadataloader.h)
    set_target_properties(test_shader_render_metadataloader PROPERTIES AUTOMOC ON)
    # PhosphorShaders: metadataloader.cpp delegates parameter slot
    # resolution to the registry's own parsePackMetadata so its lane
    # numbering can't drift from the p_<id> preamble (T1.1).
    target_link_libraries(test_shader_render_metadataloader PRIVATE
        Qt6::Test Qt6::Core Qt6::Gui PhosphorShaders::PhosphorShaders)
    target_compile_features(test_shader_render_metadataloader PRIVATE cxx_std_23)
    add_test(
        NAME test_shader_render_metadataloader
        COMMAND test_shader_render_metadataloader
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )

    # Renders the pinned windtrail pointer pack through the whole tool (every
    # source but main.cpp) and checks how its trail ends. It needs Vulkan for
    # QQuickRenderControl, and exits with 77 (skipped) without it.
    set(_pz_sr_lib_srcs ${shader_render_SRCS})
    list(REMOVE_ITEM _pz_sr_lib_srcs main.cpp)
    add_executable(test_shader_render_pointer_trail
        tests/test_pointer_trail_render.cpp
        ${_pz_sr_lib_srcs})
    set_target_properties(test_shader_render_pointer_trail PROPERTIES AUTOMOC ON)
    target_link_libraries(test_shader_render_pointer_trail PRIVATE
        Qt6::Test
        $<TARGET_PROPERTY:plasmazones-shader-render,LINK_LIBRARIES>)
    target_compile_definitions(test_shader_render_pointer_trail PRIVATE
        $<TARGET_PROPERTY:plasmazones-shader-render,COMPILE_DEFINITIONS>)
    target_compile_features(test_shader_render_pointer_trail PRIVATE cxx_std_23)
    add_test(
        NAME test_shader_render_pointer_trail
        COMMAND test_shader_render_pointer_trail
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
    set_tests_properties(test_shader_render_pointer_trail PROPERTIES SKIP_RETURN_CODE 77)

    # Renders every pinned zone overlay, animation and pointer pack on Vulkan,
    # the daemon's only backend, under the Khronos validation layer, and fails
    # on any validation error or warning. Qt logs each one as "vkDebug:", and
    # the layer prints "Validation Error" or "Validation Warning" itself when
    # no messenger takes the message. Exits with 77 (skipped) without a Vulkan
    # device, without the layer (vulkan-validation-layers) or without xvfb-run.
    add_executable(test_shader_render_vulkan_validation
        tests/test_vulkan_validation_render.cpp
        ${_pz_sr_lib_srcs})
    set_target_properties(test_shader_render_vulkan_validation PROPERTIES AUTOMOC ON)
    target_link_libraries(test_shader_render_vulkan_validation PRIVATE
        Qt6::Test
        $<TARGET_PROPERTY:plasmazones-shader-render,LINK_LIBRARIES>)
    target_compile_definitions(test_shader_render_vulkan_validation PRIVATE
        $<TARGET_PROPERTY:plasmazones-shader-render,COMPILE_DEFINITIONS>)
    target_compile_features(test_shader_render_vulkan_validation PRIVATE cxx_std_23)
    add_test(
        NAME test_shader_render_vulkan_validation
        COMMAND test_shader_render_vulkan_validation
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
    set_tests_properties(test_shader_render_vulkan_validation PROPERTIES
        SKIP_RETURN_CODE 77
        FAIL_REGULAR_EXPRESSION "vkDebug:;Validation Error;Validation Warning"
        TIMEOUT 600)

    # These targets live outside plasmazones/tests, whose directory-scoped
    # sweep does not reach them, so they get the isolation here. The helper
    # gives each target its private bus, its own XDG tree and its own HOME. Add
    # to its environment with phosphor_append_test_environment, never with a
    # SET.
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
    foreach(_pz_sr_test test_shader_render_layoutloader test_shader_render_metadataloader
            test_shader_render_pointer_trail test_shader_render_vulkan_validation)
        phosphor_apply_test_isolation(${_pz_sr_test})
        # APPEND, never a bare SET — a SET here would drop the XDG sandbox the
        # call above just installed.
        phosphor_append_test_environment(${_pz_sr_test} "QT_QPA_PLATFORM=offscreen")
        # Give them a label so `ctest -L shaderrender` selects them, like
        # the other library test groups.
        set_tests_properties(${_pz_sr_test} PROPERTIES LABELS "shaderrender")
    endforeach()
    # The offscreen QPA cannot make a Vulkan instance, so the two render tests
    # start themselves again under a private X server from xvfb-run, inside
    # the private bus of the isolation, and use the xcb QPA
    # (tests/privatexdisplay.h). They never connect to the display of the
    # session that runs ctest.
    find_program(PLASMAZONES_XVFB_RUN xvfb-run)
    # xvfb-run -a picks the first display number that has no lock file, so two
    # of them that start together can pick the same one, and the second
    # server dies with the first. The lock keeps the two render tests apart,
    # which also keeps them from sharing the GPU.
    if(PLASMAZONES_XVFB_RUN)
        foreach(_pz_sr_test test_shader_render_pointer_trail test_shader_render_vulkan_validation)
            phosphor_append_test_environment(${_pz_sr_test} "PLASMAZONES_XVFB_RUN=${PLASMAZONES_XVFB_RUN}")
            set_tests_properties(${_pz_sr_test} PROPERTIES RESOURCE_LOCK gpu)
        endforeach()
    endif()
endif()
