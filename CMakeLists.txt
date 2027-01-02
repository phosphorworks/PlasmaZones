# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# PlasmaZones - Window snapping, tiling and scrolling for KDE Plasma

# 3.24: phosphor-design, which this builds from phosphor-components
# (cmake/PlasmaZonesDependencies.cmake), requires it (find_package with GLOBAL).
cmake_minimum_required(VERSION 3.24)

project(PlasmaZones VERSION 3.7.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Build Performance Optimizations
# ═══════════════════════════════════════════════════════════════════════════════

# Unity builds - combine multiple source files into larger translation units
# This significantly reduces compilation time by reducing header parsing overhead
#
# As the top-level project the switch is the CMAKE_UNITY_BUILD cache entry
# (-DCMAKE_UNITY_BUILD=OFF for a non-unity build). Inside a superbuild a cache
# entry would reach every project in the tree, including third-party code that
# does not build as unity, so there the switch is PLASMAZONES_UNITY_BUILD and the
# setting is a directory variable: this tree and the libraries it adds only.
if(PROJECT_IS_TOP_LEVEL)
    option(CMAKE_UNITY_BUILD "Enable unity builds for faster compilation" ON)
    set(CMAKE_UNITY_BUILD_BATCH_SIZE 16 CACHE STRING "Number of sources per unity batch")
else()
    option(PLASMAZONES_UNITY_BUILD "Build PlasmaZones and the libraries it adds as unity builds" ON)
    set(CMAKE_UNITY_BUILD ${PLASMAZONES_UNITY_BUILD})
    set(CMAKE_UNITY_BUILD_BATCH_SIZE 16)
endif()

# Precompiled headers - reuse expensive header compilation
option(ENABLE_PCH "Enable precompiled headers" ON)

# ccache support - cache compilation results for faster rebuilds
find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
    message(STATUS "Found ccache: ${CCACHE_PROGRAM} - enabling compiler cache")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
endif()

# Parallel AUTOMOC for faster meta-object compilation
set(CMAKE_AUTOMOC_PARALLEL_ENABLED ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Release Build Optimizations (LTO and aggressive optimization)
# ═══════════════════════════════════════════════════════════════════════════════

# Link-Time Optimization (LTO) for Release builds
# Benefits: 5-15% runtime performance improvement, smaller binary size
# Trade-off: Significantly increased link times (2-5x longer) and memory usage
# Recommendation: Keep enabled for release builds, disable for development
# To disable: cmake -DPLASMAZONES_ENABLE_LTO=OFF ..
option(PLASMAZONES_ENABLE_LTO "Enable Link-Time Optimization for Release builds" ON)
if(PLASMAZONES_ENABLE_LTO AND CMAKE_BUILD_TYPE STREQUAL "Release")
    include(CheckIPOSupported)
    check_ipo_supported(RESULT IPO_SUPPORTED OUTPUT IPO_OUTPUT)
    if(IPO_SUPPORTED)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
        message(STATUS "Link-Time Optimization (LTO) enabled for Release builds")
        message(STATUS "  Note: LTO increases link times significantly. Use -DPLASMAZONES_ENABLE_LTO=OFF for faster dev builds.")
    else()
        message(WARNING "LTO not supported by compiler: ${IPO_OUTPUT}")
    endif()
endif()

# QML compilation to C++ (qmlcachegen) for faster QML execution
# Qt6 enables this by default when using qt_add_qml_module
set(QT_QML_GENERATE_QMLLS_INI ON CACHE BOOL "Generate QML language server config")

# AUTOMOC's `<target>_autogen/include` path is cleaned by `--clean-first`
# and then recreated mid-build by the autogen step, so `-Wmissing-include-dirs`
# intermittently fires against these directories. Instead of racing the
# clean/autogen ordering from here at configure time (which `--clean-first`
# would wipe again), the suppression is applied per target rather than
# globally here. settings/CMakeLists.txt carries the
# rationale. Dozens of CMakeLists across the tiers apply it, so do not read
# this as "one file opts out". For the current set, grep for the full
# `set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")`
# line rather than the bare flag, which also matches this comment; and
# rather than a count written here, which drifts whenever a directory that
# builds a QML module is added.

# KDE/Qt requirements (Plasma 6.7 target: KF 6.26, Qt 6.11, KWin 6.7)
# Plasma 6.8 is supported by the same source: the KWin effect adapts to either
# version's paint API at compile time (kwin-effect/kwincompat.h), so these floors
# stay at the oldest supported Plasma rather than the newest.
set(QT_MIN_VERSION "6.11.0")
set(KF_MIN_VERSION "6.26.0")

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
# Prepend our own cmake/ so project modules (PhosphorTestIsolation) resolve
# alongside ECM's.
set(CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake ${ECM_MODULE_PATH})

# The pinned phosphor-libs commit, the branding release, the test-time glslang
# and the CPM.cmake that downloads them. Included here, at the top scope: its
# pins and CPM's state are ordinary variables, and a module first included in
# one tier's directory would leave them out of every sibling. Pass
# -DPHOSPHOR_DEPS_ARCHIVES=<dir> for an offline build, or
# -DCPM_phosphor-libs_SOURCE=<dir> to build a local phosphor-libs checkout. The
# module's header explains every path.
include(PlasmaZonesDependencies)

# Test/tool toggles MUST be set before KDECMakeSettings, which calls
# include(CTest) and locks BUILD_TESTING into the cache as ON. Declaring
# them after KDECMakeSettings runs makes the option() call a no-op.
option(BUILD_TESTING "Build the test suite" OFF)
option(PLASMAZONES_BUILD_TOOLS "Build developer tools (shader-render, etc.)" OFF)

include(KDEInstallDirs)
# With the prefix /usr, Debian and Ubuntu read share/zsh/vendor-completions,
# not share/zsh/site-functions. The default is empty so that it follows
# KDE_INSTALL_DATADIR at each configure.
set(PLASMAZONES_ZSH_COMPLETION_DIR "" CACHE STRING
    "Directory for the zsh completions, relative to the prefix or absolute (empty: DATADIR/zsh/site-functions)")
set(PLASMAZONES_ZSH_COMPLETION_INSTALL_DIR "${PLASMAZONES_ZSH_COMPLETION_DIR}")
if(PLASMAZONES_ZSH_COMPLETION_INSTALL_DIR STREQUAL "")
    set(PLASMAZONES_ZSH_COMPLETION_INSTALL_DIR "${KDE_INSTALL_DATADIR}/zsh/site-functions")
endif()
set(KDE_SKIP_UNINSTALL_TARGET ON)  # We provide our own uninstall target
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(FeatureSummary)

# Find Qt6
find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS
    Concurrent
    Core
    Qml
    Quick
    QuickControls2
    Gui
    DBus
    Network
    Widgets
    ShaderTools
    Svg
)
# Silence Qt 6.6+ deprecation warnings on qt_add_qml_module: opt into
# the new default for resource-prefix derivation (QTP0001) and the new
# default for QML module dependency resolution (QTP0004). These are
# the NEW behaviors we already rely on across phosphor-* and src/
# qt_add_qml_module calls.
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)
# GuiPrivate (QRhi) and ShaderToolsPrivate (QShaderBaker) required for daemon zone overlay.
# Some distros (Fedora) create these targets inside Qt6GuiConfig.cmake rather than providing
# standalone config files, so only call find_package if the target doesn't already exist.
if(NOT TARGET Qt6::GuiPrivate)
    find_package(Qt6GuiPrivate CONFIG REQUIRED)
endif()
if(NOT TARGET Qt6::ShaderToolsPrivate)
    find_package(Qt6ShaderToolsPrivate CONFIG REQUIRED)
endif()


# Make the Qt6 string-literal rule real. Without this, `const char*` converts
# implicitly to QString, so the CLAUDE.md rule ("QLatin1String for JSON keys
# and comparisons, QStringLiteral for constants, never a raw literal") was
# enforced only by reviewer attention and a raw literal compiled happily.
# With it, the conversion is gone and a violation is a compile error naming
# the exact line, which no pattern-matching linter can do as precisely.
#
# Verified clean before enabling: every TU in the compile database (with
# PLASMAZONES_BUILD_TOOLS=ON) was recompiled with the define
# and none reported a conversion error, so this fixed no existing code and can
# only catch new violations.
add_compile_definitions(QT_NO_CAST_FROM_ASCII)

# KDE Frameworks integration.
# ON (default): full KDE integration - KWin effect, KCM, KGlobalAccel shortcuts,
#               and dynamic per-monitor workspaces (KConfig reads kwinrc and
#               makes the consented PerOutputVirtualDesktops write).
# OFF: portable build without the KWin effect, the KCM, KGlobalAccel or
#      dynamic workspaces, which compile out under the PLASMAZONES_USE_KDE_FRAMEWORKS
#      define below. ECM is still required in both modes (find_package(ECM)
#      above). The plasmazones control module builds in both modes and uses
#      only Phosphor.Design, Phosphor.Settings and Phosphor.Style (no Kirigami).
#      Shortcuts use XDG Portal or D-Bus trigger fallback.
# Activity support is not part of this switch: PhosphorWorkspaces looks for
# PlasmaActivities itself (libs/phosphor-workspaces/CMakeLists.txt in
# phosphor-libs) and links it in either mode when it is installed.
option(PLASMAZONES_USE_KDE_FRAMEWORKS "Build with KDE Frameworks integration" ON)

if(PLASMAZONES_USE_KDE_FRAMEWORKS)
    add_compile_definitions(PLASMAZONES_USE_KDE_FRAMEWORKS)

    find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS
        KCMUtils
        GlobalAccel   # KGlobalAccel shortcut backend + KCM
        Config        # KConfig for the kwinrc read and the consented kwinrc write (QSettings would rewrite the whole file)
    )
else()
    message(STATUS "Building WITHOUT KDE Frameworks (portable Qt-only mode)")
endif()

# Wayland layer-shell support (direct zwlr_layer_shell_v1 protocol, no KDE
# dependency). PlasmaZones is Wayland-only, Plasma 6 dropped X11 as a
# session target, and the layer-shell overlays we use have no X equivalent.
find_package(Wayland 1.21 REQUIRED COMPONENTS Client)
find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS WaylandClient)
if(NOT TARGET Qt6::WaylandClientPrivate)
    find_package(Qt6WaylandClientPrivate REQUIRED)
endif()
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)

# Systemd user unit directory (fallback if not provided by ECM). Defer to
# GNUInstallDirs' libdir so multilib distros land on the right path
# (e.g. lib64/systemd/user on Fedora, lib/x86_64-linux-gnu/systemd/user
# on Debian multiarch).
if(NOT DEFINED KDE_INSTALL_SYSTEMDUSERUNITDIR)
    include(GNUInstallDirs)
    set(KDE_INSTALL_SYSTEMDUSERUNITDIR "${CMAKE_INSTALL_LIBDIR}/systemd/user")
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# phosphor-libs
# ═══════════════════════════════════════════════════════════════════════════════
# The Phosphor libraries live in their own repository, phosphor-works/
# phosphor-libs, and are built here from the commit
# cmake/PlasmaZonesDependencies.cmake pins, added with CPM as a subproject. Every
# setting above that a library must share (ECM, the KDE settings, Qt and its
# private modules, QT_NO_CAST_FROM_ASCII) is in force when it is added, so it is
# added here, before anything reads its targets. The translation module below
# reads its phosphor-control sources, so this also stays above that include.
# The shader packs and curves, from their own repository at the commit
# cmake/PlasmaZonesDependencies.cmake pins. Fetched BEFORE the libraries:
# phosphor-libs fetches its own pinned surface packs for its tests, and CPM
# keeps the first copy declared, so fetching them after the libraries let a
# library's pin decide the packs this build compiled, validated and installed
# (#1282).
plasmazones_fetch_dependency(phosphor-shader-packs)
include(${phosphor-shader-packs_SOURCE_DIR}/cmake/PhosphorShaderPacks.cmake)
# PlasmaZones ships its own copy of the Phosphor libraries: with its name set,
# the library trees install only their shared libraries, the layer-shell plugin
# and the notices of the code they compile in, in PlasmaZones' own directories
# (phosphor-libs README, "Use from an app"). No other package's files are
# touched, and the daemon runs the commits pinned here.
set(PHOSPHOR_EMBED_APP "plasmazones")
plasmazones_add_phosphor_libs()
# The placement engines, their models and the engine runtime, on the phosphor-libs
# tree just added (cmake/PlasmaZonesDependencies.cmake pins the commit).
plasmazones_add_phosphor_engine_libs()
# The scrolling placement engine and mode plugin, on the phosphor-engine-libs
# tree just added (cmake/PlasmaZonesDependencies.cmake pins the commit).
plasmazones_add_phosphor_mode_scrolling()
# The tiling placement engine and mode plugin, on the phosphor-engine-libs
# tree just added (cmake/PlasmaZonesDependencies.cmake pins the commit).
plasmazones_add_phosphor_mode_tiling()
# Where PlasmaZones' files live: its own folder inside the suite folder every
# Phosphor app shares, in each XDG root. phosphor-libs names the suite folder
# (PHOSPHOR_SUITE_DIRECTORY_NAME); PlasmaZones' own name is set here once and
# reaches the code through the generated version.h (AppDirectoryName).
include("${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorSuite.cmake")
set(PLASMAZONES_APP_DIRECTORY_NAME "plasmazones")
# Phosphor.Components, on the phosphor-libs tree just added.
plasmazones_add_phosphor_components()

# The private directory of the embedded libraries, where PlasmaZones' own
# libraries go too, and the directory of their license notices.
phosphor_embedded_dirs(LIBDIR PLASMAZONES_PRIVATE_LIBDIR LICENSEDIR PLASMAZONES_LICENSEDIR)
# plasmazones_private_rpath(<variable> <install directory>)
#
# The run path, relative to <install directory>, that reaches the private
# library directory: for an executable in the bindir, and for the KWin effect
# and the KCM, which KWin and System Settings load from their plugin
# directories.
function(plasmazones_private_rpath variable directory)
    foreach(dir_var directory PLASMAZONES_PRIVATE_LIBDIR)
        if(IS_ABSOLUTE "${${dir_var}}")
            set(_${dir_var}_full "${${dir_var}}")
        else()
            set(_${dir_var}_full "${CMAKE_INSTALL_PREFIX}/${${dir_var}}")
        endif()
    endforeach()
    file(RELATIVE_PATH _rel "${_directory_full}" "${_PLASMAZONES_PRIVATE_LIBDIR_full}")
    set(${variable} "$ORIGIN/${_rel}" PARENT_SCOPE)
endfunction()
# Every executable from here on: the private directory and no other run path.
plasmazones_private_rpath(CMAKE_INSTALL_RPATH "${KDE_INSTALL_BINDIR}")

# Installed private placement-engine plugin directory (both relative to bindir
# for relocatable installs and full prefix path as fallback).
if(IS_ABSOLUTE "${KDE_INSTALL_BINDIR}")
    set(_pz_bindir_full "${KDE_INSTALL_BINDIR}")
else()
    set(_pz_bindir_full "${CMAKE_INSTALL_PREFIX}/${KDE_INSTALL_BINDIR}")
endif()
if(PHOSPHOR_PLACEMENT_ENGINE_PLUGIN_INSTALL_DIR)
    if(IS_ABSOLUTE "${PHOSPHOR_PLACEMENT_ENGINE_PLUGIN_INSTALL_DIR}")
        set(_pz_plugin_dir_full "${PHOSPHOR_PLACEMENT_ENGINE_PLUGIN_INSTALL_DIR}")
    else()
        set(_pz_plugin_dir_full "${CMAKE_INSTALL_PREFIX}/${PHOSPHOR_PLACEMENT_ENGINE_PLUGIN_INSTALL_DIR}")
    endif()
elseif(IS_ABSOLUTE "${PLASMAZONES_PRIVATE_LIBDIR}")
    set(_pz_plugin_dir_full "${PLASMAZONES_PRIVATE_LIBDIR}/plugins/placement-engine")
else()
    set(_pz_plugin_dir_full "${CMAKE_INSTALL_PREFIX}/${PLASMAZONES_PRIVATE_LIBDIR}/plugins/placement-engine")
endif()
file(RELATIVE_PATH PLASMAZONES_PLACEMENT_PLUGIN_REL_DIR "${_pz_bindir_full}" "${_pz_plugin_dir_full}")
set(PLASMAZONES_PLACEMENT_PLUGIN_DIR "${_pz_plugin_dir_full}")

# ---------------------------------------------------------------------------
# Code formatting (clang-format for C++, qmlformat for QML)
#   make clang-format  (or ninja clang-format)
#   make format-qml   (or ninja format-qml)
# ---------------------------------------------------------------------------
include(KDEClangFormat)
# `**` is not a CMake glob primitive; it expands to the same regex as
# `*` (anything except `/`). GLOB_RECURSE with a plain `*.cpp` pattern
# already recurses into subdirectories, so the recursive form is what
# we want; using `**/*.cpp` would require an intermediate path segment
# and silently drop files directly under each root (e.g. libs/plasmazones-core/src/phosphor_qml_i18n.cpp,
# any top-level kwin-effect/.cpp).
file(GLOB_RECURSE ALL_CLANG_FORMAT_SOURCE_FILES
    ${PROJECT_SOURCE_DIR}/plasmazones/src/*.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/src/*.h
    ${PROJECT_SOURCE_DIR}/plasmazones/src/*.hpp
    ${PROJECT_SOURCE_DIR}/ctl/src/*.cpp
    ${PROJECT_SOURCE_DIR}/ctl/src/*.h
    ${PROJECT_SOURCE_DIR}/ctl/src/*.hpp
    ${PROJECT_SOURCE_DIR}/ctl/tests/*.cpp
    ${PROJECT_SOURCE_DIR}/ctl/tests/*.h
    ${PROJECT_SOURCE_DIR}/settings/modules/*.cpp
    ${PROJECT_SOURCE_DIR}/settings/modules/*.h
    ${PROJECT_SOURCE_DIR}/settings/tests/*.cpp
    ${PROJECT_SOURCE_DIR}/settings/tests/*.h
    ${PROJECT_SOURCE_DIR}/libs/*.cpp
    ${PROJECT_SOURCE_DIR}/libs/*.h
    ${PROJECT_SOURCE_DIR}/libs/*.hpp
    ${PROJECT_SOURCE_DIR}/kcm/*.cpp
    ${PROJECT_SOURCE_DIR}/kcm/*.h
    ${PROJECT_SOURCE_DIR}/kcm/*.hpp
    ${PROJECT_SOURCE_DIR}/kwin-effect/*.cpp
    ${PROJECT_SOURCE_DIR}/kwin-effect/*.h
    ${PROJECT_SOURCE_DIR}/kwin-effect/*.hpp
    ${PROJECT_SOURCE_DIR}/plasmazones/tests/*.cpp
    ${PROJECT_SOURCE_DIR}/plasmazones/tests/*.h
    # Built only with -DPLASMAZONES_BUILD_TOOLS=ON, but this glob is filesystem-based
    # rather than target-based, so the entry is unconditional. Without it
    # the clang-format target skipped shader-render and
    # settings-schema-dump entirely; only lefthook reached them.
    ${PROJECT_SOURCE_DIR}/tools/*.cpp
    ${PROJECT_SOURCE_DIR}/tools/*.h
    ${PROJECT_SOURCE_DIR}/tools/*.hpp
)
kde_clang_format(${ALL_CLANG_FORMAT_SOURCE_FILES})

# QML: qmlformat (from qt6-tools, optional)
# Same `**`-vs-recursion rationale as the clang-format glob above.
# Repository tooling: only for a build of this repository on its own. A tree
# that adds PlasmaZones as a subproject (the workspace superbuild) has its own,
# and two targets of one name stop its configure.
find_program(QMLFORMAT qmlformat)
file(GLOB_RECURSE ALL_QML_FILES
    ${PROJECT_SOURCE_DIR}/settings/modules/*.qml
    ${PROJECT_SOURCE_DIR}/kcm/*.qml
)
if(PROJECT_IS_TOP_LEVEL AND QMLFORMAT AND ALL_QML_FILES)
    # Run qmlformat via helper script; per-file failures are ignored (one bad QML won't fail target)
    add_custom_target(format-qml
        COMMAND ${CMAKE_COMMAND}
            -DQMLFORMAT=${QMLFORMAT}
            -DFILES="${ALL_QML_FILES}"
            -P ${PROJECT_SOURCE_DIR}/cmake/format-qml.cmake
        COMMENT "Formatting QML files with qmlformat"
    )
elseif(PROJECT_IS_TOP_LEVEL)
    add_custom_target(format-qml
        COMMAND ${CMAKE_COMMAND} -E echo "qmlformat not found or no QML files; install qt6-tools for QML formatting"
    )
endif()

# ---------------------------------------------------------------------------
# Translations (Qt Linguist). Extracted to cmake/PhosphorTranslations.cmake
# and included in this scope. Other self-contained blocks can be extracted the
# same way. See that file for the update-ts / lrelease detail.
# ---------------------------------------------------------------------------
# Must stay ABOVE add_subdirectory(plasmazones/tests): the unit tests there make
# test_runtime_translations depend on phosphor_engine_runtime_translations,
# which this module declares, behind an if(TARGET). Moved below it, the target
# does not exist yet and the test silently loses the dependency.
include(cmake/PhosphorTranslations.cmake)

# Generate version header with compile-time version info
configure_file(
    "${PROJECT_SOURCE_DIR}/libs/plasmazones-core/src/core/version.h.in"
    "${PROJECT_BINARY_DIR}/generated/version.h"
    @ONLY
)
include_directories("${PROJECT_BINARY_DIR}/generated")

# ═══════════════════════════════════════════════════════════════════════════════
# Programs and libraries
# ═══════════════════════════════════════════════════════════════════════════════
# Each program has a folder of its own, as Afterglow has afterglow/ and mux/:
# plasmazones/ (plasmazonesd, the daemon, with the test suite), ctl/
# (plasmazonesctl), settings/ (the `plasmazones` control module plugin for
# Facet), and, with KDE Frameworks, kwin-effect/ (the KWin effect) and kcm/
# (the System Settings module). The code that more than one of them links is a
# library in libs/. They build on phosphor-libs and phosphor-engine-libs, added
# above.

# The shader packs, fetched above: every PlasmaZones target gets the surface
# install subdir as PHOSPHOR_SURFACE_PACKS_DATA_SUBDIR, which each process hands
# to PhosphorSurfaceShaders::setSurfacePackDataSubdir() at startup and uses to
# build its own pack search list.
add_compile_definitions(PHOSPHOR_SURFACE_PACKS_DATA_SUBDIR="${PHOSPHOR_SURFACE_PACKS_DATA_SUBDIR}")

# The shared test support, ahead of the programs whose tests include it.
if(BUILD_TESTING)
    enable_testing()
    set(PLASMAZONES_TEST_SUPPORT_DIR "${PROJECT_SOURCE_DIR}/libs/plasmazones-test-support")
    add_subdirectory(libs/plasmazones-test-support)
endif()

add_subdirectory(libs/plasmazones-core)
add_subdirectory(libs/plasmazones-mesh-sim)
add_subdirectory(plasmazones)
add_subdirectory(ctl)
# The `plasmazones` control module runs in Facet in both Plasma and portable
# builds, using only Phosphor.Design, Phosphor.Settings and Phosphor.Style.
add_subdirectory(settings)

if(PROJECT_IS_TOP_LEVEL)
    # ABI capability manifest for packaging recipes: records the exact
    # phosphor-libs and phosphor-engine-libs ABI digests that plasmazones.so
    # is stamped with.
    phosphor_install_abi_manifest(
        DESTINATION "${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/${PLASMAZONES_APP_DIRECTORY_NAME}"
        FOR plasmazones_control_module
        FILENAME facet-abi.txt
    )
endif()

option(PLASMAZONES_BUILD_KWIN_EFFECT "Build KWin C++ effect plugin (needs KWin 6.7+; 6.7 and 6.8 both supported)" ON)
if(PLASMAZONES_USE_KDE_FRAMEWORKS)
    if(PLASMAZONES_BUILD_KWIN_EFFECT)
        add_subdirectory(kwin-effect)
    endif()
    add_subdirectory(kcm)
endif()

# The tests of the daemon and the tests that cross programs, after every program
# and library that they link. Each other program and library adds its own
# tests/ folder. The option is declared above KDECMakeSettings, which is what
# makes the OFF default win.
if(BUILD_TESTING)
    add_subdirectory(plasmazones/tests)
endif()

# The developer tools (tools/CMakeLists.txt adds each one). Off by default,
# so that packagers do not get programs that they did not ask for.
if(PLASMAZONES_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

# One precompiled header shared by every test target in this tree and the
# library trees it adds, attached after all of them are declared because it
# walks this directory for them (cmake/PhosphorTestPch.cmake). Also inside a
# superbuild, where each app makes its own call so the PCH has its flags.
if(BUILD_TESTING AND ENABLE_PCH)
    include(PhosphorTestPch)
    phosphor_share_test_pch()
endif()

# Every test of this tree runs with the test isolation. Last, so that it sees
# the tests of every folder.
if(BUILD_TESTING)
    plasmazones_check_test_isolation()
endif()

# Custom uninstall target that cleans up directories properly. Top level only,
# like the other repository tooling above: it reads this build's install manifest.
if(PROJECT_IS_TOP_LEVEL)
    # The uninstall script needs absolute paths, as install() resolves relative
    # DESTINATIONs against the prefix.
    foreach(_pz_dir PRIVATE_LIBDIR LICENSEDIR ZSH_COMPLETION_INSTALL_DIR)
        if(IS_ABSOLUTE "${PLASMAZONES_${_pz_dir}}")
            set(PZ_UNINSTALL_${_pz_dir} "${PLASMAZONES_${_pz_dir}}")
        else()
            set(PZ_UNINSTALL_${_pz_dir} "${CMAKE_INSTALL_PREFIX}/${PLASMAZONES_${_pz_dir}}")
        endif()
    endforeach()
    configure_file(
        "${PROJECT_SOURCE_DIR}/cmake/uninstall.cmake.in"
        "${PROJECT_BINARY_DIR}/cmake_uninstall.cmake"
        @ONLY
    )

    add_custom_target(uninstall
        COMMAND ${CMAKE_COMMAND} -P ${PROJECT_BINARY_DIR}/cmake_uninstall.cmake
        COMMENT "Uninstalling PlasmaZones..."
    )
endif()

# Build/install only installs files. Enabling the daemon, refreshing sycoca/KWin,
# and user-facing messages are handled by packaging (Arch .install, Debian postinst, RPM %post).

# Qt's WrapVulkanHeaders backs the QVulkanInstance Vulkan-backend support, which
# is guarded throughout with #if QT_CONFIG(vulkan); it stays OPTIONAL here so that
# backend degrades gracefully when absent.
# NOTE: this does NOT make the whole build Vulkan-optional. The dma-buf thumbnail
# daemon path hard-requires the Vulkan SDK via find_package(Vulkan REQUIRED) in
# plasmazones/src/CMakeLists.txt (dmabuftextureprovider.cpp includes <vulkan/vulkan.h>
# unconditionally), so a daemon build without the Vulkan SDK fails at configure time.
# Packaging specs (PKGBUILD, debian/control, rpm .spec, nix) already list Vulkan as a
# hard BuildRequires, so distribution packages are unaffected.
set_package_properties(WrapVulkanHeaders PROPERTIES TYPE OPTIONAL)

# Feature summary (REQUIRED + OPTIONAL only; RUNTIME hidden to reduce noise)
feature_summary(WHAT REQUIRED_PACKAGES_FOUND REQUIRED_PACKAGES_NOT_FOUND
                     OPTIONAL_PACKAGES_FOUND OPTIONAL_PACKAGES_NOT_FOUND
                FATAL_ON_MISSING_REQUIRED_PACKAGES)

include(cmake/PhosphorCPack.cmake)
