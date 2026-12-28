# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The tests of the settings app: its app-neutral shell, its host tier, its
# catalogs and the page check, and the name clamp of a layout copy
# (test_layoutadaptor_nameclamp). The pages are in the control modules. The
# tests in module/ test the `plasmazones` module plugin, its pre-load prepare
# phase in a neutral host, and the host registrations of PlasmaZones.
# phosphor-engine-libs tests the placement module.

include(${PLASMAZONES_TEST_SUPPORT_DIR}/cmake/PlasmaZonesTestSupport.cmake)
plasmazones_test_directory()

# The settings sources that the tests compile, and this folder for its own
# helpers.
include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/settings/src
)

# clampName is header-only in PhosphorEngineRuntime/Constants.h, so the test
# compiles no other source. plasmazones_core carries PhosphorEngineRuntime, whose
# LayoutService::duplicateLayout clamps the name that the test checks.
# PhosphorZones gives the LayoutRegistry and Layout symbols that the duplicate
# cases construct.
add_executable(test_layoutadaptor_nameclamp
    test_layoutadaptor_nameclamp.cpp
)
target_link_libraries(test_layoutadaptor_nameclamp PRIVATE Qt6::Test Qt6::Core plasmazones_core
    PhosphorZones::PhosphorZones)
add_test(NAME test_layoutadaptor_nameclamp COMMAND test_layoutadaptor_nameclamp)

# The app-neutral shell of the window: window geometry, UI mode persistence,
# shell search actions, app-neutral release notes wrapper, and static QML
# contract checks between main.cpp, Main.qml and the hosted dialogs.
add_executable(test_settings_shell
    test_settings_shell.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/app/shellsearch.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/uimode.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/whatsnewhistory.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/windowgeometry.cpp
)
target_link_libraries(test_settings_shell PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml
    plasmazones_settings_host PhosphorControl::PhosphorControl PhosphorPaths::PhosphorPaths)
add_dependencies(test_settings_shell plasmazones_control_module_module_metadata)
target_compile_definitions(test_settings_shell PRIVATE
    "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
    "P_PROJECT_VERSION=\"${PROJECT_VERSION}\""
    "P_PLASMAZONES_MODULE_METADATA_JSON=\"$<TARGET_PROPERTY:plasmazones_control_module,MODULE_METADATA_FILE>\"")
add_test(NAME test_settings_shell COMMAND test_settings_shell)

# Staging dir under the build tree for plugin tests (exec-safe where /tmp may be noexec).
set(PZ_MODULE_STAGING_DIR ${CMAKE_CURRENT_BINARY_DIR}/module-staging)
file(MAKE_DIRECTORY ${PZ_MODULE_STAGING_DIR})

# Offscreen QML test of WhatsNewDialog (Popup + Phosphor.Design.DialogCard +
# Phosphor.Design.ReleaseNotes): verifies bundled entries rendered via
# ModuleReleaseNotes + WhatsNew with zero QML warnings, clicks inside the card
# do not dismiss, Return in SearchField keeps the dialog open, Escape closes
# cleanly, and issue activation opens the right URL.
add_executable(test_whatsnew_dialog
    test_whatsnew_dialog.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/app/shellqmli18n.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/whatsnewhistory.cpp
)
target_link_libraries(test_whatsnew_dialog PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick
    Qt6::QuickControls2 plasmazones_settings_host PhosphorControl::PhosphorControl
    PhosphorPaths::PhosphorPaths PhosphorRegistry::PhosphorRegistry)
add_dependencies(test_whatsnew_dialog plasmazones_control_module)
if(TARGET PhosphorDesignQmlSharedplugin)
    add_dependencies(test_whatsnew_dialog PhosphorDesignQmlSharedplugin)
endif()
target_compile_definitions(test_whatsnew_dialog PRIVATE
    "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
    "P_PLASMAZONES_MODULE_PLUGIN=\"$<TARGET_FILE:plasmazones_control_module>\""
    "P_MODULE_STAGING_DIR=\"${PZ_MODULE_STAGING_DIR}\""
    "P_QML_IMPORT_DIR=\"${CMAKE_BINARY_DIR}/qml_install\"")
add_test(NAME test_whatsnew_dialog COMMAND test_whatsnew_dialog)

# The compiled catalogs of the parts of the settings app (settings/cmake/SettingsCatalogs.cmake),
# read from the build tree, where lrelease writes them.
if(TARGET plasmazones_settings_translations AND TARGET plasmazones_translations)
    add_executable(test_settings_catalogs test_settings_catalogs.cpp)
    target_compile_definitions(test_settings_catalogs PRIVATE "P_QM_DIR=\"${PROJECT_BINARY_DIR}\"")
    target_link_libraries(test_settings_catalogs PRIVATE Qt6::Test Qt6::Core)
    add_dependencies(test_settings_catalogs plasmazones_settings_translations plasmazones_translations)
    add_test(NAME test_settings_catalogs COMMAND test_settings_catalogs)
endif()

# The page check of the app: every QML file compiles, every discovered module
# loads through the loader from the build tree, and every page and every section
# that a module adds shows in both modes with no QML warning, on the Qt of the
# CI job. A QML file that uses a type or a property that this Qt does not have
# fails here, and only on that Qt (PlasmaZones#100). The test name is not the
# name of its target, so the sweep below does not reach it, and it gets the
# isolation here. The platform is offscreen, so no window opens on the desktop
# of the user.
#
# The check also shows each page in a window 940 px and 1600 px wide, with
# every row and section expanded, and fails on a text or a control that
# reaches past the edge of the area that shows it. So that the decoration
# pages show pack rows with their parameter editors, the test gets the pinned
# shader packs as a system data dir, laid out as the install lays them out,
# the PlasmaZones placement host descriptor for HostDirectory discovery,
# and a config that gives four surfaces a chain of packs.
set(_pz_page_check_data "${CMAKE_CURRENT_BINARY_DIR}/page-check-data")
file(MAKE_DIRECTORY "${_pz_page_check_data}/phosphor-works/shaders")
file(CREATE_LINK "${PROJECT_SOURCE_DIR}/plasmazones/data/placement-hosts"
                 "${_pz_page_check_data}/phosphor-works/placement-hosts" SYMBOLIC)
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
phosphor_add_test_data_dirs(test_settings_page_check "${_pz_page_check_data}")
phosphor_append_test_environment(test_settings_page_check "QT_QPA_PLATFORM=offscreen" "QT_FORCE_STDERR_LOGGING=1"
                                 "QML_DISABLE_DISK_CACHE=1"
                                 "PHOSPHOR_PLACEMENT_SOCKET=/nonexistent/phosphor-placement-page-check.sock"
                                 "PHOSPHOR_WORKS_PLUGIN_PATH=${PLASMAZONES_SETTINGS_PLUGIN_PATH}")

# The host tier (settings/host): the deep-link address of the command line,
# the navigation, and single-instance activation over SingleInstanceSocket. It
# links the host, phosphor-control, phosphor-ipc and Qt, and no source of the
# app. This test also links Qt6::DBus to assert that the host claims no D-Bus
# name.
add_executable(test_settings_host host/test_settings_host.cpp)
target_link_libraries(test_settings_host PRIVATE Qt6::Test Qt6::Core Qt6::DBus plasmazones_settings_host
    PhosphorControl::PhosphorControl PhosphorIpc::PhosphorIpcCore)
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
foreach(_pz_test test_plasmazones_module_testhost test_plasmazones_module_domains)
    add_executable(${_pz_test} module/${_pz_test}.cpp module/PlasmaZonesModuleHarness.cpp
        module/PlasmaZonesModuleHarness.h)
    target_include_directories(${_pz_test} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/module)
    target_link_libraries(${_pz_test} PRIVATE Qt6::Test Qt6::Core Qt6::Gui plasmazones_core
        plasmazones_settings_host PhosphorControl::PhosphorControl
        PhosphorControl::PhosphorControlTest PhosphorIpc::PhosphorIpcCore
        PhosphorPlacementIpc::PhosphorPlacementIpc
        PhosphorRegistry::PhosphorRegistry Qt6::Qml Qt6::Quick)
    add_dependencies(${_pz_test} plasmazones_control_module PhosphorPlacementSettingsModule)
    # The QML of the module imports org.phosphor.control (which imports
    # org.phosphor.animation) and Phosphor.Design. The test loads them from qml_install/.
    foreach(_pz_qml_shared IN ITEMS PhosphorControlQmlSharedplugin PhosphorAnimationQmlSharedplugin
                                    PhosphorDesignQmlSharedplugin)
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

# End-to-end neutral-host test of PlasmaZonesModule::prepare(): 3.x INI config
# migration, HostDirectory discovery by `placement`, legacy page aliases,
# shortcut references, release notes, and DaemonHeaderControl QML loading.
add_executable(test_plasmazones_module_prepare
    module/test_plasmazones_module_prepare.cpp
    ${PROJECT_SOURCE_DIR}/settings/src/appstate/whatsnewhistory.cpp
)
target_link_libraries(test_plasmazones_module_prepare PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick
    Qt6::QuickControls2 plasmazones_core plasmazones_settings_host
    PhosphorConfig::PhosphorConfig PhosphorControl::PhosphorControl
    PhosphorPaths::PhosphorPaths PhosphorRegistry::PhosphorRegistry)
add_dependencies(test_plasmazones_module_prepare plasmazones_control_module PhosphorPlacementSettingsModule)
foreach(_pz_qml_shared IN ITEMS PhosphorControlQmlSharedplugin PhosphorAnimationQmlSharedplugin
                                PhosphorDesignQmlSharedplugin)
    if(TARGET ${_pz_qml_shared})
        add_dependencies(test_plasmazones_module_prepare ${_pz_qml_shared})
    endif()
endforeach()
target_compile_definitions(test_plasmazones_module_prepare PRIVATE
    "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
    "P_PLACEMENT_MODULE_JSON=\"${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-placement-settings/module/placement-module.json\""
    "P_PLASMAZONES_MODULE_PLUGIN=\"$<TARGET_FILE:plasmazones_control_module>\""
    "P_PLACEMENT_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementSettingsModule>\""
    "P_MODULE_STAGING_DIR=\"${PZ_MODULE_STAGING_DIR}\""
    "P_QML_IMPORT_DIR=\"${CMAKE_BINARY_DIR}/qml_install\"")
set_target_properties(test_plasmazones_module_prepare PROPERTIES PLASMAZONES_NEUTRAL_HOST_TEST TRUE)
add_test(NAME test_plasmazones_module_prepare COMMAND test_plasmazones_module_prepare)

add_executable(test_plasmazones_host_registrations module/test_plasmazones_host_registrations.cpp)
target_link_libraries(test_plasmazones_host_registrations PRIVATE Qt6::Test Qt6::Core plasmazones_core
    plasmazones_placement_host)
add_test(NAME test_plasmazones_host_registrations COMMAND test_plasmazones_host_registrations)

# Async placement IPC presence watching (DaemonWatcher) and systemd/IPC
# lifecycle sequencing (DaemonController) over an isolated IpcRouter.
add_executable(test_daemon_watcher_controller
    test_daemon_watcher_controller.cpp
    ${PROJECT_SOURCE_DIR}/settings/modules/plasmazones/daemoncontroller.cpp
    ${PROJECT_SOURCE_DIR}/settings/modules/plasmazones/daemoncontroller.h
    ${PROJECT_SOURCE_DIR}/settings/modules/plasmazones/daemonwatcher.cpp
    ${PROJECT_SOURCE_DIR}/settings/modules/plasmazones/daemonwatcher.h
)
target_include_directories(test_daemon_watcher_controller PRIVATE
    ${PROJECT_SOURCE_DIR}/settings/modules/plasmazones
)
target_link_libraries(test_daemon_watcher_controller PRIVATE Qt6::Test Qt6::Core plasmazones_core
    PhosphorIpc::PhosphorIpcCore PhosphorPlacementIpc::PhosphorPlacementIpc)
add_test(NAME test_daemon_watcher_controller COMMAND test_daemon_watcher_controller)

# KZones importer: disk-backed LayoutRegistry and RuleStore persistence with
# zero D-Bus or daemon dependency.
add_executable(test_kzones_importer test_kzones_importer.cpp)
target_link_libraries(test_kzones_importer PRIVATE Qt6::Test Qt6::Core plasmazones_core
    plasmazones_placement_host PhosphorRules::PhosphorRules PhosphorZones::PhosphorZones)
add_test(NAME test_kzones_importer COMMAND test_kzones_importer)

# ─── ABOVE THIS LINE: ADD NEW TESTS ───
# The isolation reads the TESTS of this folder, so a test registered below it
# runs on the user's session bus and in the user's XDG folders. The root
# CMakeLists.txt stops the configure when that happens.
phosphor_apply_directory_test_isolation()
plasmazones_finish_test_directory()
