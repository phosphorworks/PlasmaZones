# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The app of the host firewall fixture. It has the shape of PlasmaZones: an
# include directory for every target (as the generated headers of the root
# CMakeLists.txt), an app library and a page library, the library trees below
# _deps as CPM adds them, and the host as a project of its own. FIXTURE_CASE
# picks the link or include directory that breaks the rule
# (../../CMakeLists.txt lists the cases).

cmake_minimum_required(VERSION 3.25)
project(FixtureApp LANGUAGES CXX)

include("${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorLinkFirewall.cmake")
include("${SETTINGS_HOST_CMAKE_DIR}/SettingsHostFirewall.cmake")

set(FIXTURE_EMPTY_SOURCE "${CMAKE_BINARY_DIR}/empty.cpp")
file(WRITE "${FIXTURE_EMPTY_SOURCE}" "")

include_directories("${CMAKE_CURRENT_SOURCE_DIR}/app-include")

add_library(app_core STATIC "${FIXTURE_EMPTY_SOURCE}")
add_library(app_pages STATIC "${FIXTURE_EMPTY_SOURCE}")
target_link_libraries(app_pages PUBLIC app_core)

# A stand-in for Qt, which is imported.
add_library(Qt6::FakeCore INTERFACE IMPORTED)
# Stand-ins for an installed phosphor-libs (FakePkg, which the packages cases
# name) and for another installed package (OtherPkg).
add_library(FakePkg::Lib INTERFACE IMPORTED)
target_link_libraries(FakePkg::Lib INTERFACE Qt6::FakeCore)
add_library(OtherPkg::Lib INTERFACE IMPORTED)

# The library trees, as CPM adds them: phosphor-libs, and another library
# tree (as phosphor-engine-libs) with a shared QML module.
add_subdirectory(libs "${CMAKE_BINARY_DIR}/_deps/fakelibs-build")
add_subdirectory(engine "${CMAKE_BINARY_DIR}/_deps/fakeengine-build")

add_subdirectory(host)
