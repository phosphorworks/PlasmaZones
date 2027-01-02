# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# What PlasmaZones builds from that is not in this repository, each pinned to
# one archive by version, URL and SHA-256: the phosphor-libs commit it builds
# against, the phosphor-engine-libs commit whose core placement engines and
# runtime it runs, the phosphor-mode-scrolling commit whose scrolling engine
# and mode plugin it embeds, the phosphor-mode-tiling commit whose tiling
# engine and mode plugin it embeds, the phosphor-components commit whose QML
# components it draws with, the suite's branding release and the surface
# decoration packs commit. This file is the only place these pins live. The
# phosphor-libs tree pins its own third-party sources (Luau, jsoncons) in its
# cmake/PhosphorDependencies.cmake, at the commit pinned here.
# The release recipes in plasmazones/ of the phosphorworks/packaging repository
# hold no copy of these pins: its release workflow reads this file of the tree
# that it builds, and the pin file of its phosphor-libs commit, and writes the
# archives into the recipes (tools/recipe-pins.py there). nix/package.nix here
# repeats the URL and hash of every archive it fetches, both these and the
# library tree's, and tools/check-conventions.py (the dep-pins rule) fails when
# one of them no longer matches its pin.
#
# How phosphor-libs is obtained, in order:
#
#   1. PHOSPHOR_DEPS_ARCHIVES names a directory holding the archives under their
#      FILE names: these and the library tree's. Each is checked against its
#      SHA-256 and extracted into the build tree. Nothing is downloaded and CPM
#      is never loaded, so this is the path every offline packaging build takes
#      (makepkg, rpmbuild, OBS, dpkg-buildpackage, Nix).
#   2. PHOSPHOR_LIBS_GIT_REF, PHOSPHOR_MODE_SCROLLING_GIT_REF or
#      PHOSPHOR_MODE_TILING_GIT_REF names a branch, tag or commit. CPM clones
#      that repository at that ref instead of the pinned archive, for building
#      against a library change before it is pinned
#      (-DPHOSPHOR_LIBS_GIT_REF=main).
#   3. Otherwise CPM.cmake (https://github.com/cpm-cmake/CPM.cmake, itself pinned
#      by hash) downloads the pinned archive once into CPM_SOURCE_CACHE, which is
#      .cache/cpm at the repository root unless the cache variable or the
#      environment variable says otherwise. Every build directory shares it, and
#      a configure works offline once it is filled.
#
# CPM's own override applies to 2 and 3: -DCPM_phosphor-libs_SOURCE=<dir> builds
# a local checkout, such as the sibling ../phosphor-libs, in place of either.
# That is how a change spanning both repositories is developed.
# phosphor-engine-libs, phosphor-mode-scrolling, phosphor-mode-tiling and
# phosphor-components come from their pinned archives the same way, with
# -DCPM_phosphor-engine-libs_SOURCE=<dir>,
# -DCPM_phosphor-mode-scrolling_SOURCE=<dir>,
# -DCPM_phosphor-mode-tiling_SOURCE=<dir> and
# -DCPM_phosphor-components_SOURCE=<dir> for local checkouts.
#
# Script mode, for packagers and CI:
#
#   cmake -DPHOSPHOR_DEPS_FETCH=<dir> -P cmake/PlasmaZonesDependencies.cmake
#
# downloads every archive the build needs into <dir> under its FILE name and
# checks it: the ones pinned here, then the ones the pinned phosphor-libs tree
# pins, so <dir> can be handed to PHOSPHOR_DEPS_ARCHIVES. An archive already
# there with the right hash is kept.
#
# Bumping a pin: change its VERSION, URL, FILE and SHA256 together, with the
# hash taken from a download you checked, never from whatever the next configure
# fetched. Then run check-conventions.py, which reports nix/package.nix while it
# still carries the old pin. A phosphor-libs bump can also move the library
# tree's own pins, which the same rule then reports.

include_guard(GLOBAL)

# The address that serves the phosphor-works repositories. Each pin of one of
# them names its archive under this address. With -DPHOSPHOR_FORGE=<url>, a
# build fetches from another address that serves the same archives, such as
# the organization under a new name. The pin files of the pinned libraries
# read the same variable. workspace/tools/sync writes the default.
if(NOT PHOSPHOR_FORGE)
    set(PHOSPHOR_FORGE "https://github.com/phosphorworks")
endif()

# ─── Pins ────────────────────────────────────────────────────────────────────
# PLASMAZONES_DEPS lists them all, for the fetch script and for the dep-pins
# rule.
set(PLASMAZONES_DEPS phosphor-libs phosphor-engine-libs phosphor-mode-scrolling phosphor-mode-tiling phosphor-components branding phosphor-shader-packs)

# The phosphor-libs commit PlasmaZones builds against (LGPL-2.1-or-later,
# phosphorworks/phosphor-libs): its rendering, layer-shell, config, screen and
# rule libraries. A commit, not a release, so VERSION is the commit hash.
set(PLASMAZONES_DEP_phosphor-libs_VERSION "072cf53ac473a0bd7dd8164e7fa6a011f42a196c")
set(PLASMAZONES_DEP_phosphor-libs_URL "${PHOSPHOR_FORGE}/phosphor-libs/archive/072cf53ac473a0bd7dd8164e7fa6a011f42a196c.tar.gz")
set(PLASMAZONES_DEP_phosphor-libs_FILE "phosphor-libs-072cf53ac473a0bd7dd8164e7fa6a011f42a196c.tar.gz")
set(PLASMAZONES_DEP_phosphor-libs_SHA256 "285b6f095c7ae1cf9ee4abac9dadc100cac35cea3cc1bc75f71c12516932c8ce")

# The phosphor-engine-libs commit (LGPL-2.1-or-later,
# phosphorworks/phosphor-engine-libs): the placement engines PlasmaZones runs,
# their zone, tiling-algorithm and workspace models, the zone overlays and the
# engine runtime the daemon embeds. Added as a subproject after phosphor-libs, so
# it builds on this tree's phosphor-libs and its own pin is not used. A commit, so
# VERSION is the commit hash.
set(PLASMAZONES_DEP_phosphor-engine-libs_VERSION "8e0c30942249d03965f07f57960e26e51de44a92")
set(PLASMAZONES_DEP_phosphor-engine-libs_URL "${PHOSPHOR_FORGE}/phosphor-engine-libs/archive/8e0c30942249d03965f07f57960e26e51de44a92.tar.gz")
set(PLASMAZONES_DEP_phosphor-engine-libs_FILE "phosphor-engine-libs-8e0c30942249d03965f07f57960e26e51de44a92.tar.gz")
set(PLASMAZONES_DEP_phosphor-engine-libs_SHA256 "717d20c80aa32ac81c3e0acfa05f630490f13fc856ee82d523ff11dd0e38383c")

# The phosphor-mode-scrolling commit (LGPL-2.1-or-later,
# phosphorworks/phosphor-mode-scrolling): the scrolling placement engine
# (PhosphorScrollEngine) and placement-engine mode plugin (scrolling.so). Added
# as a subproject after phosphor-engine-libs, so it builds on this tree's
# phosphor-libs and phosphor-engine-libs and its own pins are not used. A
# commit, so VERSION is the commit hash.
set(PLASMAZONES_DEP_phosphor-mode-scrolling_VERSION "8466db98f3362b282402957b76ec11b4118b380f")
set(PLASMAZONES_DEP_phosphor-mode-scrolling_URL "${PHOSPHOR_FORGE}/phosphor-mode-scrolling/archive/8466db98f3362b282402957b76ec11b4118b380f.tar.gz")
set(PLASMAZONES_DEP_phosphor-mode-scrolling_FILE "phosphor-mode-scrolling-8466db98f3362b282402957b76ec11b4118b380f.tar.gz")
set(PLASMAZONES_DEP_phosphor-mode-scrolling_SHA256 "eccac9df62b6b4b5e9979ab87ade3b8377b9e778b412f7f1e9a2e689e05ac789")

# The phosphor-mode-tiling commit (LGPL-2.1-or-later,
# phosphorworks/phosphor-mode-tiling): the tiling placement engine
# (PhosphorTileEngine) and placement-engine mode plugin (autotile.so). Added as
# a subproject after phosphor-engine-libs, so it builds on this tree's
# phosphor-libs and phosphor-engine-libs and its own pins are not used. A
# commit, so VERSION is the commit hash.
set(PLASMAZONES_DEP_phosphor-mode-tiling_VERSION "2b82d26e4ed8dee9f978bed6dd501d5b594da63f")
set(PLASMAZONES_DEP_phosphor-mode-tiling_URL "${PHOSPHOR_FORGE}/phosphor-mode-tiling/archive/2b82d26e4ed8dee9f978bed6dd501d5b594da63f.tar.gz")
set(PLASMAZONES_DEP_phosphor-mode-tiling_FILE "phosphor-mode-tiling-2b82d26e4ed8dee9f978bed6dd501d5b594da63f.tar.gz")
set(PLASMAZONES_DEP_phosphor-mode-tiling_SHA256 "b7c55b71ac2906380d47c7f931888b0611af8e6cfdf85b946fc0112b0a57aa3e")

# The phosphor-components commit (LGPL-2.1-or-later,
# phosphorworks/phosphor-components): the Phosphor.Components QML module the
# overlays, the settings app and the editor draw layout cards, zone previews,
# badges and the shader parameter editor with, and its catalog. Added as a
# subproject after phosphor-libs, so it builds on this tree's phosphor-libs. A
# commit, so VERSION is the commit hash.
set(PLASMAZONES_DEP_phosphor-components_VERSION "7de49d94aeb0e34bdfa95fa5a8123073c1cd41ab")
set(PLASMAZONES_DEP_phosphor-components_URL "${PHOSPHOR_FORGE}/phosphor-components/archive/7de49d94aeb0e34bdfa95fa5a8123073c1cd41ab.tar.gz")
set(PLASMAZONES_DEP_phosphor-components_FILE "phosphor-components-7de49d94aeb0e34bdfa95fa5a8123073c1cd41ab.tar.gz")
set(PLASMAZONES_DEP_phosphor-components_SHA256 "ad9f4f770f7d8dc20e05965b8c7ffd2f854b0946579ced879d35b437d92cb290")

# The suite's branding release (CC-BY-SA-4.0, phosphorworks/branding): the app
# icons, installed from it with its cmake/PhosphorBranding.cmake. No app keeps
# icon files of its own.
set(PLASMAZONES_DEP_branding_VERSION "0.3.1")
set(PLASMAZONES_DEP_branding_URL "${PHOSPHOR_FORGE}/branding/releases/download/v0.3.1/phosphor-branding-0.3.1.tar.gz")
set(PLASMAZONES_DEP_branding_FILE "phosphor-branding-0.3.1.tar.gz")
set(PLASMAZONES_DEP_branding_SHA256 "d6ec9261d4391148f5c21dfb02be410214d42ea675f1558a826042d63f495094")

# The shader packs commit (LGPL-2.1-or-later with GPL-3.0-or-later and a few
# BSD-3-Clause files, phosphorworks/phosphor-shader-packs): the surface,
# animation, overlay and pointer packs and the animation curves that the apps
# share, installed from it with its cmake/PhosphorShaderPacks.cmake. A commit,
# so VERSION is the commit hash.
set(PLASMAZONES_DEP_phosphor-shader-packs_VERSION "d169d3ca3213acb2ccdfd3608eb3fb12663e199c")
set(PLASMAZONES_DEP_phosphor-shader-packs_URL "${PHOSPHOR_FORGE}/phosphor-shader-packs/archive/d169d3ca3213acb2ccdfd3608eb3fb12663e199c.tar.gz")
set(PLASMAZONES_DEP_phosphor-shader-packs_FILE "phosphor-shader-packs-d169d3ca3213acb2ccdfd3608eb3fb12663e199c.tar.gz")
set(PLASMAZONES_DEP_phosphor-shader-packs_SHA256 "2f8b6b149d38b99062cb05a27c44689505258875072b4b22fe0e0852ab89df40")

# glslang's prebuilt tools, a test-time program and not a source dependency, so
# not in PLASMAZONES_DEPS: no packaging build runs the tests. Khronos publishes
# a Linux build for x86-64 only. See phosphor_put_glslang_on_test_path().
set(PHOSPHOR_GLSLANG_VERSION "16.6.0")
set(PHOSPHOR_GLSLANG_URL
    "https://github.com/KhronosGroup/glslang/releases/download/16.6.0/glslang-16.6.0-linux-x86_64-release.tar.gz")
set(PHOSPHOR_GLSLANG_SHA256 "2c34071f56ecf39d16233294d3739cf43f981fd39080f2fd9dccb782101191ce")

# CPM.cmake itself. Loaded here first, so the phosphor-libs tree, which pins the
# same file, uses this copy.
set(PHOSPHOR_CPM_VERSION "0.43.2")
set(PHOSPHOR_CPM_SHA256 "49a3bef91ceb65bb66d57255e12d1ffd22abc2f6408fa9fe4534c544a2f232aa")

# The repository root: this file sits in its cmake/ directory. Captured here,
# at include time, because CMAKE_CURRENT_LIST_DIR names the caller inside a
# function.
get_filename_component(_PLASMAZONES_DEPS_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# _plasmazones_download(<name> <dir>): the archive pinned as <name> into <dir>
# under its FILE name, kept when one with the right hash is already there.
function(_plasmazones_download name dir)
    set(_file "${dir}/${PLASMAZONES_DEP_${name}_FILE}")
    set(_have "")
    if(EXISTS "${_file}")
        file(SHA256 "${_file}" _have)
    endif()
    if(NOT _have STREQUAL PLASMAZONES_DEP_${name}_SHA256)
        message(STATUS "Downloading ${PLASMAZONES_DEP_${name}_URL}")
        _plasmazones_download_file("${PLASMAZONES_DEP_${name}_URL}" "${_file}"
            "${PLASMAZONES_DEP_${name}_SHA256}"
            "Run the script again: it keeps the archives that it has." INACTIVITY_TIMEOUT 60)
    endif()
    message(STATUS "${PLASMAZONES_DEP_${name}_FILE}: ok")
endfunction()

# _plasmazones_extract(<archive> <dest>): <archive> unpacked into <dest> with its
# single top-level directory removed. The stamp is written after the extraction
# finishes, so one cut short (disk full, ^C) is redone next time instead of
# passing as complete.
function(_plasmazones_extract archive dest stamp)
    if(EXISTS "${stamp}")
        return()
    endif()
    file(REMOVE_RECURSE "${dest}" "${dest}.tmp")
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${dest}.tmp")
    file(GLOB _top LIST_DIRECTORIES true "${dest}.tmp/*")
    list(LENGTH _top _count)
    if(_count EQUAL 1 AND IS_DIRECTORY "${_top}")
        file(RENAME "${_top}" "${dest}")
        file(REMOVE_RECURSE "${dest}.tmp")
    else()
        file(RENAME "${dest}.tmp" "${dest}")
    endif()
    file(TOUCH "${stamp}")
endfunction()

# _plasmazones_download_file(<url> <file> <sha256> <hint> <limit>...): <url> as <file>.
# To a .part file, renamed only once its hash checks, so a broken download
# never sits under the real name. Three tries, because a network fault is often
# short. A wrong hash or an HTTP error such as 404 gets no second one. <hint>
# ends the message of a failed download, and <limit> is the time limit that
# file(DOWNLOAD) gets.
function(_plasmazones_download_file url file sha256 hint)
    foreach(try RANGE 1 3)
        file(DOWNLOAD "${url}" "${file}.part" ${ARGN} STATUS status LOG log)
        list(GET status 0 code)
        if(code EQUAL 0 OR try EQUAL 3
           OR (code EQUAL 22 AND NOT log MATCHES "returned error: (403|408|429|5[0-9][0-9])"))
            break()
        endif()
        message(STATUS "Could not download ${url} (${status}). Trying again in 5 seconds")
        execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 5)
    endforeach()
    if(NOT code EQUAL 0)
        file(REMOVE "${file}.part")
        list(GET status 1 why)
        message(FATAL_ERROR "Could not download ${url}: ${why}. ${hint}")
    endif()
    file(SHA256 "${file}.part" have)
    if(NOT have STREQUAL sha256)
        file(REMOVE "${file}.part")
        message(FATAL_ERROR "${url} does not match its pin:\n  expected ${sha256}\n  got      ${have}")
    endif()
    file(RENAME "${file}.part" "${file}")
endfunction()

# ─── Script mode: download every archive ─────────────────────────────────────
if(CMAKE_SCRIPT_MODE_FILE)
    if(NOT PHOSPHOR_DEPS_FETCH)
        message(FATAL_ERROR "usage: cmake -DPHOSPHOR_DEPS_FETCH=<dir> -P ${CMAKE_CURRENT_LIST_FILE}")
    endif()
    get_filename_component(_dir "${PHOSPHOR_DEPS_FETCH}" ABSOLUTE)
    file(MAKE_DIRECTORY "${_dir}")
    foreach(_name IN LISTS PLASMAZONES_DEPS)
        _plasmazones_download(${_name} "${_dir}")
    endforeach()
    # The library tree's own pins, read from the pinned tree itself, so the
    # list here can never fall behind a phosphor-libs bump.
    set(_libs_tmp "${_dir}/.phosphor-libs-${PLASMAZONES_DEP_phosphor-libs_VERSION}")
    _plasmazones_extract("${_dir}/${PLASMAZONES_DEP_phosphor-libs_FILE}" "${_libs_tmp}" "${_libs_tmp}.stamp")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" "-DPHOSPHOR_DEPS_FETCH=${_dir}"
                "-DPHOSPHOR_FORGE=${PHOSPHOR_FORGE}"
                -P "${_libs_tmp}/cmake/PhosphorDependencies.cmake"
        RESULT_VARIABLE _rc)
    file(REMOVE_RECURSE "${_libs_tmp}" "${_libs_tmp}.stamp")
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "Fetching the archives phosphor-libs ${PLASMAZONES_DEP_phosphor-libs_VERSION} pins failed")
    endif()
    return()
endif()

# ─── Configure mode ──────────────────────────────────────────────────────────
set(PHOSPHOR_DEPS_ARCHIVES "" CACHE PATH
    "Directory holding the pinned dependency archives (cmake/PlasmaZonesDependencies.cmake), for an offline build. Empty: download them with CPM")
set(PHOSPHOR_LIBS_GIT_REF "" CACHE STRING
    "Build phosphor-libs from this git branch, tag or commit instead of the pinned archive. Empty: the pin")
set(PHOSPHOR_MODE_SCROLLING_GIT_REF "" CACHE STRING
    "Build phosphor-mode-scrolling from this git branch, tag or commit instead of the pinned archive. Empty: the pin")
set(PHOSPHOR_MODE_TILING_GIT_REF "" CACHE STRING
    "Build phosphor-mode-tiling from this git branch, tag or commit instead of the pinned archive. Empty: the pin")

# CPM.cmake, loaded here at the including directory's scope rather than from
# inside a function: CPM keeps part of its state in ordinary variables of the
# scope that includes it, which a function scope would drop. Not loaded at all
# for an offline build (PHOSPHOR_DEPS_ARCHIVES), which must not reach the
# network even for CPM itself. The cached copy is checked against its hash on
# every configure, not only after a download, so a broken-off download left in
# the cache is replaced rather than included.
if(NOT PHOSPHOR_DEPS_ARCHIVES AND NOT COMMAND CPMAddPackage)
    if(NOT DEFINED CPM_SOURCE_CACHE AND NOT DEFINED ENV{CPM_SOURCE_CACHE})
        set(CPM_SOURCE_CACHE "${_PLASMAZONES_DEPS_ROOT}/.cache/cpm" CACHE PATH
            "Where CPM.cmake keeps downloaded packages, shared by every build directory")
    endif()
    if(DEFINED CPM_SOURCE_CACHE)
        set(_phosphor_cpm_file "${CPM_SOURCE_CACHE}/cpm/CPM_${PHOSPHOR_CPM_VERSION}.cmake")
    else()
        set(_phosphor_cpm_file "$ENV{CPM_SOURCE_CACHE}/cpm/CPM_${PHOSPHOR_CPM_VERSION}.cmake")
    endif()
    set(_phosphor_cpm_have "")
    if(EXISTS "${_phosphor_cpm_file}")
        file(SHA256 "${_phosphor_cpm_file}" _phosphor_cpm_have)
    endif()
    if(NOT _phosphor_cpm_have STREQUAL PHOSPHOR_CPM_SHA256)
        _plasmazones_download_file(
            "https://github.com/cpm-cmake/CPM.cmake/releases/download/v${PHOSPHOR_CPM_VERSION}/CPM.cmake"
            "${_phosphor_cpm_file}" "${PHOSPHOR_CPM_SHA256}"
            "Configure with network access once, or pass -DPHOSPHOR_DEPS_ARCHIVES=<dir> with the archives cmake/PlasmaZonesDependencies.cmake pins."
            TIMEOUT 60)
    endif()
    include("${_phosphor_cpm_file}")
endif()

# plasmazones_fetch_dependency(<name>)
#
# Makes the pinned archive <name> (one of PLASMAZONES_DEPS) available and sets
# <name>_SOURCE_DIR in the caller's scope to its unpacked tree. Only fetches the
# source. What to build from it is the caller's business.
function(plasmazones_fetch_dependency name)
    if(NOT name IN_LIST PLASMAZONES_DEPS)
        message(FATAL_ERROR "plasmazones_fetch_dependency: '${name}' is not pinned in ${CMAKE_CURRENT_FUNCTION_LIST_FILE}")
    endif()
    set(_version "${PLASMAZONES_DEP_${name}_VERSION}")
    set(_sha "${PLASMAZONES_DEP_${name}_SHA256}")

    if(PHOSPHOR_DEPS_ARCHIVES)
        set(_archive "${PHOSPHOR_DEPS_ARCHIVES}/${PLASMAZONES_DEP_${name}_FILE}")
        if(NOT EXISTS "${_archive}")
            message(FATAL_ERROR
                "PHOSPHOR_DEPS_ARCHIVES is ${PHOSPHOR_DEPS_ARCHIVES}, which has no ${PLASMAZONES_DEP_${name}_FILE}. "
                "Fetch it from ${PLASMAZONES_DEP_${name}_URL}, or fill the directory with "
                "cmake -DPHOSPHOR_DEPS_FETCH=<dir> -P cmake/PlasmaZonesDependencies.cmake")
        endif()
        file(SHA256 "${_archive}" _have)
        if(NOT _have STREQUAL _sha)
            message(FATAL_ERROR
                "${_archive} does not match its pin:\n  expected ${_sha}\n  got      ${_have}")
        endif()
        # Extracted once per pinned version. The hash is part of the stamp, so
        # a re-pinned archive under the same version is extracted again.
        set(_root "${CMAKE_BINARY_DIR}/_phosphor_deps")
        set(_dest "${_root}/${name}-${_version}")
        _plasmazones_extract("${_archive}" "${_dest}" "${_root}/.${name}-${_version}-${_sha}")
        set(${name}_SOURCE_DIR "${_dest}" PARENT_SCOPE)
        return()
    endif()

    CPMAddPackage(NAME ${name}
                  URL "${PLASMAZONES_DEP_${name}_URL}"
                  URL_HASH SHA256=${_sha}
                  DOWNLOAD_ONLY YES)
    set(${name}_SOURCE_DIR "${${name}_SOURCE_DIR}" PARENT_SCOPE)
endfunction()

# A package build that builds phosphor-libs on its own, from the commit pinned
# above, turns this on: PlasmaZones, phosphor-engine-libs and
# phosphor-components then link that installed phosphor-libs, and the tree is
# not built. The Nix package does this (nix/package.nix), so that
# phosphor-libs is a derivation of its own, which CI caches. Nothing checks the
# commit of the installed libraries: the build that installs them must take the
# pin from this file.
option(PHOSPHOR_LIBS_INSTALLED
    "Link an installed phosphor-libs, built from the pinned commit, instead of building the pinned tree" OFF)
# The CMake packages of the installed phosphor-libs that PlasmaZones links.
# Each finds the packages that it needs itself, and each library of
# phosphor-engine-libs and phosphor-components finds those that it links.
set(PLASMAZONES_PHOSPHOR_PACKAGES
    PhosphorAnimation PhosphorAudio PhosphorCompositor PhosphorConfig PhosphorControl PhosphorFsLoader
    PhosphorGeometry PhosphorIdentity PhosphorIpc PhosphorLayer PhosphorLayoutApi PhosphorOverlay PhosphorPaths
    PhosphorPointer PhosphorProtocol PhosphorRegistry PhosphorRendering PhosphorRules PhosphorScreens
    PhosphorScripting PhosphorServiceIdle PhosphorShaders PhosphorShellPatterns PhosphorShortcuts PhosphorSurface
    PhosphorSurfaceQuick PhosphorSurfaces PhosphorWayland)

# plasmazones_add_phosphor_libs()
#
# Adds the phosphor-libs tree as a subproject, so every find_package and
# target_link_libraries call for a Phosphor library resolves to its targets, and
# leaves phosphor-libs_SOURCE_DIR and phosphor-libs_BINARY_DIR set in the
# caller's scope for the tests that reach into the library tree. A macro, so CPM
# sets those two in the caller's scope directly. Call it from the top-level
# CMakeLists, once ECM, Qt and the compile definitions every library must share
# are set up.
#
# With PHOSPHOR_LIBS_INSTALLED, it finds the installed packages instead
# (PLASMAZONES_PHOSPHOR_PACKAGES), and only unpacks the pinned tree, for its
# CMake modules and the sources that the translations read. PlasmaZones then
# installs no copy of those libraries. Their layer-shell plugin is in Qt's
# plugin directory of that installation, where the wrapper of the Nix package
# points Qt.
macro(plasmazones_add_phosphor_libs)
    # Build the SHARED forms of these modules for the control module QML
    # compiler and build-tree module tests (settings/CMakeLists.txt). A plain
    # variable, not a cache entry, so that an OFF that an older build cached
    # cannot turn them off.
    set(PHOSPHOR_ANIMATION_QML_INSTALL ON)
    set(PHOSPHOR_CONTROL_QML_INSTALL ON)
    set(PHOSPHOR_SURFACE_QUICK_QML_INSTALL ON)
    if(PHOSPHOR_LIBS_INSTALLED)
        foreach(_plasmazones_package IN LISTS PLASMAZONES_PHOSPHOR_PACKAGES)
            find_package(${_plasmazones_package} CONFIG REQUIRED)
        endforeach()
        message(STATUS "PlasmaZones: links the installed phosphor-libs in ${PhosphorPaths_DIR}")
        plasmazones_fetch_dependency(phosphor-libs)
        set(PHOSPHOR_LIBS_CMAKE_DIR "${phosphor-libs_SOURCE_DIR}/cmake")
    elseif(PHOSPHOR_DEPS_ARCHIVES)
        plasmazones_fetch_dependency(phosphor-libs)
        set(phosphor-libs_BINARY_DIR "${CMAKE_BINARY_DIR}/_deps/phosphor-libs-build")
        add_subdirectory("${phosphor-libs_SOURCE_DIR}" "${phosphor-libs_BINARY_DIR}")
    elseif(PHOSPHOR_LIBS_GIT_REF)
        CPMAddPackage(NAME phosphor-libs
                      GIT_REPOSITORY "${PHOSPHOR_FORGE}/phosphor-libs.git"
                      GIT_TAG "${PHOSPHOR_LIBS_GIT_REF}"
                      GIT_SHALLOW NO)
    else()
        CPMAddPackage(NAME phosphor-libs
                      URL "${PLASMAZONES_DEP_phosphor-libs_URL}"
                      URL_HASH SHA256=${PLASMAZONES_DEP_phosphor-libs_SHA256})
    endif()
    if(NOT PHOSPHOR_LIBS_CMAKE_DIR)
        message(FATAL_ERROR
            "phosphor-libs at ${phosphor-libs_SOURCE_DIR} did not set PHOSPHOR_LIBS_CMAKE_DIR. "
            "It is older than the commit cmake/PlasmaZonesDependencies.cmake pins.")
    endif()
    # The library tree's helper modules (PhosphorTestIsolation, PhosphorTestPch),
    # reachable by name from here on.
    list(APPEND CMAKE_MODULE_PATH "${PHOSPHOR_LIBS_CMAKE_DIR}")
endmacro()

# plasmazones_add_phosphor_engine_libs()
#
# Adds the phosphor-engine-libs tree as a subproject, after phosphor-libs, which
# it then builds on rather than fetching its own: its pin is not used here. The
# engine QML firewall runs inside it, next to the engines it guards. Leaves
# phosphor-engine-libs_SOURCE_DIR and phosphor-engine-libs_BINARY_DIR set in the
# caller's scope for the tests and translations that reach into the tree. A
# macro, like plasmazones_add_phosphor_libs.
macro(plasmazones_add_phosphor_engine_libs)
    if(NOT TARGET PhosphorIpc::PhosphorIpc)
        message(FATAL_ERROR "plasmazones_add_phosphor_engine_libs() needs phosphor-libs added first "
                            "(plasmazones_add_phosphor_libs)")
    endif()
    # The SHARED org.phosphor.zonerendering, for build-tree module tests (see
    # plasmazones_add_phosphor_libs).
    set(PHOSPHOR_ZONE_RENDERING_QML_INSTALL ON)
    if(PHOSPHOR_DEPS_ARCHIVES)
        plasmazones_fetch_dependency(phosphor-engine-libs)
        set(phosphor-engine-libs_BINARY_DIR "${CMAKE_BINARY_DIR}/_deps/phosphor-engine-libs-build")
        add_subdirectory("${phosphor-engine-libs_SOURCE_DIR}" "${phosphor-engine-libs_BINARY_DIR}")
    else()
        CPMAddPackage(NAME phosphor-engine-libs
                      URL "${PLASMAZONES_DEP_phosphor-engine-libs_URL}"
                      URL_HASH SHA256=${PLASMAZONES_DEP_phosphor-engine-libs_SHA256})
    endif()
    if(NOT TARGET PhosphorEngineRuntime::PhosphorEngineRuntime OR NOT TARGET PhosphorEngineRules::PhosphorEngineRules
       OR NOT TARGET PhosphorPlacementIpc::PhosphorPlacementIpc
       OR NOT TARGET PhosphorPlacementIpcBridge::PhosphorPlacementIpcBridge
       OR NOT TARGET PhosphorPlacementIpcHost::PhosphorPlacementIpcHost)
        message(FATAL_ERROR "phosphor-engine-libs at ${phosphor-engine-libs_SOURCE_DIR} defines no "
                            "PhosphorEngineRuntime::PhosphorEngineRuntime, PhosphorEngineRules::PhosphorEngineRules, "
                            "PhosphorPlacementIpc::PhosphorPlacementIpc, "
                            "PhosphorPlacementIpcBridge::PhosphorPlacementIpcBridge, "
                            "or PhosphorPlacementIpcHost::PhosphorPlacementIpcHost")
    endif()
endmacro()

# plasmazones_add_phosphor_mode_scrolling()
#
# Adds the phosphor-mode-scrolling tree as a subproject, after
# phosphor-engine-libs, which it then builds on rather than fetching its own:
# its pins are not used here. Leaves phosphor-mode-scrolling_SOURCE_DIR and
# phosphor-mode-scrolling_BINARY_DIR set in the caller's scope for the tests
# that reach into the tree. A macro, like plasmazones_add_phosphor_engine_libs.
macro(plasmazones_add_phosphor_mode_scrolling)
    if(NOT TARGET PhosphorEngine::PhosphorEngine)
        message(FATAL_ERROR "plasmazones_add_phosphor_mode_scrolling() needs phosphor-engine-libs added first "
                            "(plasmazones_add_phosphor_engine_libs)")
    endif()
    # PlasmaZones does not ship or test the placement-scrolling settings control
    # module (the phosphor-mode-scrolling package owns it). Disable it for
    # standalone PlasmaZones builds, while leaving the default ON inside a
    # superbuild.
    if(PROJECT_IS_TOP_LEVEL AND NOT DEFINED PHOSPHOR_MODE_SCROLLING_BUILD_SETTINGS)
        set(PHOSPHOR_MODE_SCROLLING_BUILD_SETTINGS OFF)
    endif()
    if(PHOSPHOR_DEPS_ARCHIVES)
        plasmazones_fetch_dependency(phosphor-mode-scrolling)
        set(phosphor-mode-scrolling_BINARY_DIR "${CMAKE_BINARY_DIR}/_deps/phosphor-mode-scrolling-build")
        add_subdirectory("${phosphor-mode-scrolling_SOURCE_DIR}" "${phosphor-mode-scrolling_BINARY_DIR}")
    elseif(PHOSPHOR_MODE_SCROLLING_GIT_REF)
        CPMAddPackage(NAME phosphor-mode-scrolling
                      GIT_REPOSITORY "${PHOSPHOR_FORGE}/phosphor-mode-scrolling.git"
                      GIT_TAG "${PHOSPHOR_MODE_SCROLLING_GIT_REF}"
                      GIT_SHALLOW NO)
    else()
        CPMAddPackage(NAME phosphor-mode-scrolling
                      URL "${PLASMAZONES_DEP_phosphor-mode-scrolling_URL}"
                      URL_HASH SHA256=${PLASMAZONES_DEP_phosphor-mode-scrolling_SHA256})
    endif()
    if(NOT TARGET PhosphorScrollEngine::PhosphorScrollEngine OR NOT TARGET PhosphorScrollModePlugin)
        message(FATAL_ERROR "phosphor-mode-scrolling at ${phosphor-mode-scrolling_SOURCE_DIR} defines no "
                            "PhosphorScrollEngine::PhosphorScrollEngine or PhosphorScrollModePlugin")
    endif()
endmacro()

# plasmazones_add_phosphor_mode_tiling()
#
# Adds the phosphor-mode-tiling tree as a subproject, after
# phosphor-engine-libs, which it then builds on rather than fetching its own:
# its pins are not used here. Leaves phosphor-mode-tiling_SOURCE_DIR and
# phosphor-mode-tiling_BINARY_DIR set in the caller's scope for the tests
# that reach into the tree. A macro, like plasmazones_add_phosphor_engine_libs.
macro(plasmazones_add_phosphor_mode_tiling)
    if(NOT TARGET PhosphorEngine::PhosphorEngine)
        message(FATAL_ERROR "plasmazones_add_phosphor_mode_tiling() needs phosphor-engine-libs added first "
                            "(plasmazones_add_phosphor_engine_libs)")
    endif()
    # PlasmaZones does not ship or test the placement-tiling settings control
    # module (the phosphor-mode-tiling package owns it). Disable it for
    # standalone PlasmaZones builds, while leaving the default ON inside a
    # superbuild.
    if(PROJECT_IS_TOP_LEVEL AND NOT DEFINED PHOSPHOR_MODE_TILING_BUILD_SETTINGS)
        set(PHOSPHOR_MODE_TILING_BUILD_SETTINGS OFF)
    endif()
    if(PHOSPHOR_DEPS_ARCHIVES)
        plasmazones_fetch_dependency(phosphor-mode-tiling)
        set(phosphor-mode-tiling_BINARY_DIR "${CMAKE_BINARY_DIR}/_deps/phosphor-mode-tiling-build")
        add_subdirectory("${phosphor-mode-tiling_SOURCE_DIR}" "${phosphor-mode-tiling_BINARY_DIR}")
    elseif(PHOSPHOR_MODE_TILING_GIT_REF)
        CPMAddPackage(NAME phosphor-mode-tiling
                      GIT_REPOSITORY "${PHOSPHOR_FORGE}/phosphor-mode-tiling.git"
                      GIT_TAG "${PHOSPHOR_MODE_TILING_GIT_REF}"
                      GIT_SHALLOW NO)
    else()
        CPMAddPackage(NAME phosphor-mode-tiling
                      URL "${PLASMAZONES_DEP_phosphor-mode-tiling_URL}"
                      URL_HASH SHA256=${PLASMAZONES_DEP_phosphor-mode-tiling_SHA256})
    endif()
    if(NOT TARGET PhosphorTileEngine::PhosphorTileEngine OR NOT TARGET PhosphorAutotileModePlugin)
        message(FATAL_ERROR "phosphor-mode-tiling at ${phosphor-mode-tiling_SOURCE_DIR} defines no "
                            "PhosphorTileEngine::PhosphorTileEngine or PhosphorAutotileModePlugin")
    endif()
endmacro()

# plasmazones_add_phosphor_components()
#
# Adds the phosphor-components tree as a subproject, after phosphor-libs, which
# it then builds on rather than fetching its own: its pin is not used here. A
# macro, like plasmazones_add_phosphor_libs. The daemon links the static
# module. The control module QML compiler and build-tree module tests use the
# shared form (PHOSPHOR_COMPONENTS_QML_INSTALL). Its catalogs are installed too.
macro(plasmazones_add_phosphor_components)
    if(NOT TARGET PhosphorAnimation::PhosphorAnimation)
        message(FATAL_ERROR "plasmazones_add_phosphor_components() needs phosphor-libs added first "
                            "(plasmazones_add_phosphor_libs)")
    endif()
    # The SHARED Phosphor.Components, for the control module and build-tree
    # module tests (see plasmazones_add_phosphor_libs).
    set(PHOSPHOR_COMPONENTS_QML_INSTALL ON)
    if(PHOSPHOR_DEPS_ARCHIVES)
        plasmazones_fetch_dependency(phosphor-components)
        add_subdirectory("${phosphor-components_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/_deps/phosphor-components-build")
    else()
        CPMAddPackage(NAME phosphor-components
                      URL "${PLASMAZONES_DEP_phosphor-components_URL}"
                      URL_HASH SHA256=${PLASMAZONES_DEP_phosphor-components_SHA256})
    endif()
    if(NOT TARGET PhosphorComponents::PhosphorComponentsQml)
        message(FATAL_ERROR "phosphor-components at ${phosphor-components_SOURCE_DIR} defines no "
                            "PhosphorComponents::PhosphorComponentsQml")
    endif()
endmacro()

# phosphor_put_glslang_on_test_path(<test>...)
#
# Puts a directory holding glslangValidator at the front of PATH for each named
# test, for the shader tests that shell out to it (phosphor-pack-validate
# looks it up on PATH). The directory is PHOSPHOR_GLSLANG_DIR when that is set.
# Otherwise, on an x86-64 Linux host and outside an offline build (which must
# not download), it is Khronos's release build pinned above, fetched with CPM.
# Anywhere else PATH is left alone: the system's glslang package then has to be
# installed, and the tests that need it fail and say so when it is not.
function(phosphor_put_glslang_on_test_path)
    set(PHOSPHOR_GLSLANG_DIR "" CACHE PATH
        "Directory with glslangValidator for the shader tests. Empty: the pinned release, or PATH")
    get_property(_dir GLOBAL PROPERTY _phosphor_glslang_dir)
    get_property(_resolved GLOBAL PROPERTY _phosphor_glslang_resolved)
    if(NOT _resolved)
        set(_dir "${PHOSPHOR_GLSLANG_DIR}")
        if(NOT _dir AND NOT PHOSPHOR_DEPS_ARCHIVES AND CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux"
           AND CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
            CPMAddPackage(NAME glslang-tools VERSION ${PHOSPHOR_GLSLANG_VERSION}
                          URL "${PHOSPHOR_GLSLANG_URL}"
                          URL_HASH SHA256=${PHOSPHOR_GLSLANG_SHA256}
                          DOWNLOAD_ONLY YES)
            set(_dir "${glslang-tools_SOURCE_DIR}/bin")
        endif()
        set_property(GLOBAL PROPERTY _phosphor_glslang_dir "${_dir}")
        set_property(GLOBAL PROPERTY _phosphor_glslang_resolved TRUE)
    endif()
    if(NOT _dir)
        return()
    endif()
    foreach(_test IN LISTS ARGN)
        set_property(TEST ${_test} APPEND PROPERTY ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_dir}")
    endforeach()
endfunction()
