# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The host of the fixture, set up as settings/host/CMakeLists.txt sets up the
# real host: a project of its own, without the include directories of the
# directories above, and the host firewall.

project(FixtureHost LANGUAGES CXX)

if(NOT FIXTURE_CASE STREQUAL "app_include_inherited")
    set_property(DIRECTORY PROPERTY INCLUDE_DIRECTORIES "")
endif()

add_library(fixture_host STATIC "${FIXTURE_EMPTY_SOURCE}")
if(FIXTURE_CASE MATCHES "^packages_")
    # An installed phosphor-libs, as with PHOSPHOR_LIBS_INSTALLED.
    target_link_libraries(fixture_host PUBLIC FakePkg::Lib Qt6::FakeCore)
    set(_libraries LIBRARY_PACKAGES FakePkg)
else()
    target_link_libraries(fixture_host PUBLIC PhosphorFakeControl::PhosphorFakeControl Qt6::FakeCore)
    set(_libraries LIBRARY_DIRS "${CMAKE_SOURCE_DIR}/libs")
endif()

if(FIXTURE_CASE STREQUAL "qml_module_link")
    target_link_libraries(fixture_host PRIVATE FakeQmlShared)
elseif(FIXTURE_CASE STREQUAL "app_link")
    target_link_libraries(fixture_host PRIVATE app_core)
elseif(FIXTURE_CASE STREQUAL "page_link")
    target_link_libraries(fixture_host PRIVATE app_pages)
elseif(FIXTURE_CASE STREQUAL "library_link")
    target_link_libraries(fixture_host PRIVATE PhosphorFakeEngine)
elseif(FIXTURE_CASE STREQUAL "packages_other_link")
    target_link_libraries(fixture_host PRIVATE OtherPkg::Lib)
elseif(FIXTURE_CASE STREQUAL "app_include")
    target_include_directories(fixture_host PRIVATE "${CMAKE_SOURCE_DIR}/app-include")
endif()

plasmazones_settings_host_firewall(TARGETS fixture_host ${_libraries})
