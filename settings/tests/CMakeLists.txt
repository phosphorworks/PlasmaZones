# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Tests of PlasmaZones' control module plugin (`modules/plasmazones/`):
# its ModuleTestHost contract, staging domains, pre-load prepare phase in a
# neutral host, host registrations, daemon watcher/controller, KZones importer,
# translation catalog, and layout copy name clamp.

include(${PLASMAZONES_TEST_SUPPORT_DIR}/cmake/PlasmaZonesTestSupport.cmake)
plasmazones_test_directory()

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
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

# Staging dir under the build tree for plugin tests (exec-safe where /tmp may be noexec).
set(PZ_MODULE_STAGING_DIR ${CMAKE_CURRENT_BINARY_DIR}/module-staging)
file(MAKE_DIRECTORY ${PZ_MODULE_STAGING_DIR})

# The compiled control-module-plasmazones catalog and main plasmazones catalog,
# read from the build tree where lrelease writes them.
if(TARGET plasmazones_control_module_translations AND TARGET plasmazones_translations)
    add_executable(test_settings_catalogs test_settings_catalogs.cpp)
    target_compile_definitions(test_settings_catalogs PRIVATE "P_QM_DIR=\"${PROJECT_BINARY_DIR}\"")
    target_link_libraries(test_settings_catalogs PRIVATE Qt6::Test Qt6::Core)
    add_dependencies(test_settings_catalogs plasmazones_control_module_translations plasmazones_translations)
    add_test(NAME test_settings_catalogs COMMAND test_settings_catalogs)
endif()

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
        PhosphorControl::PhosphorControl
        PhosphorControl::PhosphorControlTest PhosphorIpc::PhosphorIpcCore
        PhosphorPlacementIpc::PhosphorPlacementIpc
        PhosphorRegistry::PhosphorRegistry Qt6::Qml Qt6::Quick)
    add_dependencies(${_pz_test} plasmazones_control_module PhosphorPlacementSettingsModule)
    # The QML of the module imports org.phosphor.control, Phosphor.Design,
    # Phosphor.Settings and Phosphor.Style. The test loads them from qml_install/.
    foreach(_pz_qml_shared IN ITEMS PhosphorControlQmlSharedplugin PhosphorAnimationQmlSharedplugin
                                    PhosphorDesignQmlSharedplugin PhosphorSettingsQmlSharedplugin
                                    PhosphorStyleQmlSharedplugin)
        if(TARGET ${_pz_qml_shared})
            add_dependencies(${_pz_test} ${_pz_qml_shared})
        endif()
    endforeach()
    target_compile_definitions(${_pz_test} PRIVATE
        "P_PLASMAZONES_MODULE_PLUGIN=\"$<TARGET_FILE:plasmazones_control_module>\""
        "P_PLACEMENT_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementSettingsModule>\""
        "P_MODULE_STAGING_DIR=\"${PZ_MODULE_STAGING_DIR}\""
        # The shared QML modules of the build, such as org.phosphor.control,
        # where the tests load them from in the build tree.
        "P_QML_IMPORT_DIR=\"${CMAKE_BINARY_DIR}/qml_install\"")
    add_test(NAME ${_pz_test} COMMAND ${_pz_test})
endforeach()

# End-to-end neutral-host test of PlasmaZonesModule::prepare(): 3.x INI config
# migration, HostDirectory discovery by `placement`, foreign-host gating,
# legacy page aliases, shortcut references, release notes, and
# DaemonHeaderControl QML loading.
add_executable(test_plasmazones_module_prepare
    module/test_plasmazones_module_prepare.cpp
)
target_link_libraries(test_plasmazones_module_prepare PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick
    Qt6::QuickControls2 plasmazones_core
    PhosphorConfig::PhosphorConfig PhosphorControl::PhosphorControl
    PhosphorIpc::PhosphorIpcCore PhosphorPaths::PhosphorPaths
    PhosphorPlacementControlCore::PhosphorPlacementControlCore
    PhosphorRegistry::PhosphorRegistry)
add_dependencies(test_plasmazones_module_prepare plasmazones_control_module PhosphorPlacementSettingsModule)
if(TARGET plasmazones_control_module_translations)
    add_dependencies(test_plasmazones_module_prepare plasmazones_control_module_translations)
endif()
foreach(_pz_qml_shared IN ITEMS PhosphorControlQmlSharedplugin PhosphorAnimationQmlSharedplugin
                                PhosphorDesignQmlSharedplugin PhosphorSettingsQmlSharedplugin
                                PhosphorStyleQmlSharedplugin)
    if(TARGET ${_pz_qml_shared})
        add_dependencies(test_plasmazones_module_prepare ${_pz_qml_shared})
    endif()
endforeach()
target_compile_definitions(test_plasmazones_module_prepare PRIVATE
    "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
    "P_QM_DIR=\"${PROJECT_BINARY_DIR}\""
    "P_PLACEMENT_MODULE_JSON=\"${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-placement-settings/module/placement-module.json\""
    "P_PLASMAZONES_MODULE_PLUGIN=\"$<TARGET_FILE:plasmazones_control_module>\""
    "P_PLACEMENT_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementSettingsModule>\""
    "P_MODULE_STAGING_DIR=\"${PZ_MODULE_STAGING_DIR}\""
    "P_QML_IMPORT_DIR=\"${CMAKE_BINARY_DIR}/qml_install\"")
set_target_properties(test_plasmazones_module_prepare PROPERTIES PLASMAZONES_NEUTRAL_HOST_TEST TRUE)
add_test(NAME test_plasmazones_module_prepare COMMAND test_plasmazones_module_prepare)

add_executable(test_plasmazones_host_registrations module/test_plasmazones_host_registrations.cpp)
target_link_libraries(test_plasmazones_host_registrations PRIVATE Qt6::Test Qt6::Core plasmazones_core
    plasmazones_placement_host PhosphorIpc::PhosphorIpcCore)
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

# Offscreen non-GPU verification of all 6 QML files of `plasmazones.so`:
# static import purity, failOnWarning load over real module objects, interactive
# contracts, and dark/light software renders.
add_executable(test_plasmazones_control_module_qml
    module/test_plasmazones_control_module_qml.cpp
    module/PlasmaZonesModuleHarness.cpp
    module/PlasmaZonesModuleHarness.h
)
target_include_directories(test_plasmazones_control_module_qml PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/module)
target_link_libraries(test_plasmazones_control_module_qml PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick
    Qt6::QuickControls2 plasmazones_core
    PhosphorControl::PhosphorControl
    PhosphorIpc::PhosphorIpcCore
    PhosphorPlacementIpc::PhosphorPlacementIpc
    PhosphorRegistry::PhosphorRegistry)
add_dependencies(test_plasmazones_control_module_qml plasmazones_control_module PhosphorPlacementSettingsModule)
# The pages of `placement` that the test opens import org.phosphor.surface and
# org.phosphor.zonerendering too.
foreach(_pz_qml_shared IN ITEMS PhosphorControlQmlSharedplugin PhosphorAnimationQmlSharedplugin
                                PhosphorDesignQmlSharedplugin PhosphorSettingsQmlSharedplugin
                                PhosphorStyleQmlSharedplugin PhosphorSurfaceQuickQmlSharedplugin
                                PhosphorZoneRenderingQmlSharedplugin)
    if(TARGET ${_pz_qml_shared})
        add_dependencies(test_plasmazones_control_module_qml ${_pz_qml_shared})
    endif()
endforeach()
target_compile_definitions(test_plasmazones_control_module_qml PRIVATE
    "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
    "P_PLASMAZONES_MODULE_PLUGIN=\"$<TARGET_FILE:plasmazones_control_module>\""
    "P_PLACEMENT_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementSettingsModule>\""
    "P_MODULE_STAGING_DIR=\"${PZ_MODULE_STAGING_DIR}\""
    "P_QML_IMPORT_DIR=\"${CMAKE_BINARY_DIR}/qml_install\"")
add_test(NAME test_plasmazones_control_module_qml COMMAND test_plasmazones_control_module_qml)

# ─── ABOVE THIS LINE: ADD NEW TESTS ───
# The isolation reads the TESTS of this folder, so a test registered below it
# runs on the user's session bus and in the user's XDG folders. The root
# CMakeLists.txt stops the configure when that happens.
phosphor_apply_directory_test_isolation()
plasmazones_finish_test_directory()
