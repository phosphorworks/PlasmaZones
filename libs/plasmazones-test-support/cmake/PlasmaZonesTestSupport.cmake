# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The setup that every PlasmaZones tests folder shares. A tests CMakeLists.txt
# uses it in this order:
#
#   include(${PLASMAZONES_TEST_SUPPORT_DIR}/cmake/PlasmaZonesTestSupport.cmake)
#   plasmazones_test_directory()
#   ... every test of the folder ...
#   phosphor_apply_directory_test_isolation()
#   plasmazones_finish_test_directory()
#
# The isolation and the finish read the TESTS of the folder, so a test that is
# registered after them gets neither. plasmazones_check_test_isolation() in the
# root CMakeLists.txt stops the configure when that happens.

include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)

# A simple test gets Qt6::Test, Qt6::Core and plasmazones_core. A test that uses
# other components names them with target_link_libraries: what plasmazones_core
# links is not a contract. A QTEST_MAIN test that needs QGuiApplication links
# Qt6::Gui itself, which selects the application type.
macro(p_add_test _name _src)
    add_executable(${_name} ${_src})
    target_link_libraries(${_name} PRIVATE Qt6::Test Qt6::Core plasmazones_core)
    add_test(NAME ${_name} COMMAND ${_name})
endmacro()

# The settings that every test of the calling folder gets. A macro, so that the
# directory properties apply to the calling folder.
macro(plasmazones_test_directory)
    find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Test)
    # The shared helpers, included as "helpers/X.h" from any depth.
    include_directories(${PLASMAZONES_TEST_SUPPORT_DIR})
    # The shader packs are not in this tree: the tests that load them read the
    # pinned phosphor-shader-packs tree (the root CMakeLists.txt fetches it).
    add_compile_definitions(
        PHOSPHOR_SURFACE_PACKS_DIR="${PHOSPHOR_SURFACE_PACKS_DIR}"
        PHOSPHOR_ANIMATION_PACKS_DIR="${PHOSPHOR_ANIMATION_PACKS_DIR}"
        PHOSPHOR_OVERLAY_PACKS_DIR="${PHOSPHOR_OVERLAY_PACKS_DIR}"
        PHOSPHOR_POINTER_PACKS_DIR="${PHOSPHOR_POINTER_PACKS_DIR}")
    # The bundled layouts, Luau algorithms and scrolling templates are
    # phosphor-engine-libs' data. That tree names its data/ directory in
    # PHOSPHOR_ENGINE_LIBS_DATA_DIR, and the tests read it through
    # P_ENGINE_DATA_DIR.
    if(NOT PHOSPHOR_ENGINE_LIBS_DATA_DIR)
        message(FATAL_ERROR "PHOSPHOR_ENGINE_LIBS_DATA_DIR is not set: the phosphor-engine-libs tree this build adds "
                            "has no data/ tree. Move the pin in cmake/PlasmaZonesDependencies.cmake forward.")
    endif()
    add_compile_definitions("P_ENGINE_DATA_DIR=\"${PHOSPHOR_ENGINE_LIBS_DATA_DIR}\"")
endmacro()

# Call after phosphor_apply_directory_test_isolation(), as the last line of a
# tests CMakeLists.txt.
function(plasmazones_finish_test_directory)
    get_property(_pz_tests DIRECTORY . PROPERTY TESTS)
    # The compositor bake tests run glslang out of process, as the
    # shader_validate_* gates do. Every test gets the pinned glslang on PATH
    # (cmake/PlasmaZonesDependencies.cmake), not a hand-kept list, so a new
    # shader test cannot fall back to the glslang of the host, or to none.
    if(_pz_tests)
        phosphor_put_glslang_on_test_path(${_pz_tests})
    endif()
    # The persistent shader cache keys on the stage and the expanded source
    # only, not on the baker configuration, so a warm cache in a build tree
    # that was not wiped can answer a bake assertion with an old bake. Every
    # test runs with the disk cache off.
    foreach(_pz_test IN LISTS _pz_tests)
        phosphor_append_test_environment(${_pz_test} "PHOSPHOR_DISABLE_SHADER_DISK_CACHE=1")
        set_property(TEST ${_pz_test} APPEND PROPERTY ENVIRONMENT_MODIFICATION
            "PHOSPHOR_PLACEMENT_ENGINE_PLUGIN_DIR=unset:"
            "PHOSPHOR_WORKS_PLUGIN_PATH=unset:")
    endforeach()
    # The app directory name, in every test executable of the folder, also in
    # a test that reaches plasmazones_core only through another library. A test
    # that verifies neutral-host module loading sets PLASMAZONES_NEUTRAL_HOST_TEST
    # to opt out so it starts with no pre-registered PlasmaZones host hooks.
    get_property(_pz_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(_pz_target IN LISTS _pz_targets)
        get_target_property(_pz_type ${_pz_target} TYPE)
        get_target_property(_pz_neutral ${_pz_target} PLASMAZONES_NEUTRAL_HOST_TEST)
        if(_pz_type STREQUAL "EXECUTABLE" AND NOT _pz_neutral)
            target_link_libraries(${_pz_target} PRIVATE pz_test_app_directory_name)
        endif()
    endforeach()
    set_property(GLOBAL APPEND PROPERTY PLASMAZONES_TEST_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}")
endfunction()

# Stops the configure when a test of this tree runs without the isolation of
# phosphor_apply_test_isolation(): the private-bus launcher, the per-test XDG
# sandbox and a HOME of its own. phosphor_check_test_isolation() walks every
# directory of this tree, so a tests folder that forgets the isolation fails
# here too. Call it last in the root CMakeLists.txt.
function(plasmazones_check_test_isolation)
    # Tests that are not Qt Test targets: test_ts_update and
    # test_qml_i18n_stubs, Python tests that write only to their own temporary
    # directory.
    phosphor_check_test_isolation(EXCLUDE test_ts_update test_qml_i18n_stubs)
endfunction()
