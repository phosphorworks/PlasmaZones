# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# PlasmaZones' control module for Facet (modules/plasmazones/) and its tests
# (tests/). The standalone Facet app hosts the window shell and placement
# module. PlasmaZones provides its About page, KWin/Plasma sections, daemon
# header toggle, legacy page aliases, shortcut reference, release notes, and
# PlacementSettingsHost bridge as the `plasmazones` control module plugin.

find_package(KF6Kirigami REQUIRED)

# Suppress -Wmissing-include-dirs for Qt-managed AUTOMOC scratch dirs.
# KDECompilerSettings enables the warning globally, and qt_add_qml_module
# adds `<target>_autogen/include` to each generated sub-target's -I list;
# the no-Q_OBJECT sub-targets (qmltyperegistration, resource init) leave
# that dir empty or — after `--clean-first` — missing, so cc1plus fires
# before AUTOMOC recreates it. DIRECTORY level so every implicitly-named
# sub-target inherits it.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

# The QML compiler of the plugin reads the types of each shared module that it
# imports from where they are built (qml_install/). With an installed
# phosphor-libs, its modules' types are in its static import directory.
set(_pz_settings_qml_import_paths "${CMAKE_BINARY_DIR}/qml_install")
if(PHOSPHOR_LIBS_INSTALLED)
    list(APPEND _pz_settings_qml_import_paths "${PhosphorControl_STATIC_QML_IMPORT_PATH}")
endif()

# The `plasmazones` control module plugin (modules/plasmazones/).
add_subdirectory(modules/plasmazones)

# Copy the control module into <build>/plugins/control/, where
# PHOSPHOR_WORKS_PLUGIN_PATH=<build>/plugins finds it when running Facet
# against a build tree (docs/DEVELOPMENT.md). The plugin catalog refuses a
# symbolic link, and a file or directory that the group or others can write,
# so the plugin is copied and made writable by its owner only, whatever the
# umask.
set(PLASMAZONES_SETTINGS_PLUGIN_PATH "${CMAKE_BINARY_DIR}/plugins")
add_custom_target(plasmazones_control_module_stage ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${PLASMAZONES_SETTINGS_PLUGIN_PATH}/control"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:plasmazones_control_module>
        "${PLASMAZONES_SETTINGS_PLUGIN_PATH}/control/"
    COMMAND chmod go-w "${PLASMAZONES_SETTINGS_PLUGIN_PATH}" "${PLASMAZONES_SETTINGS_PLUGIN_PATH}/control"
        "${PLASMAZONES_SETTINGS_PLUGIN_PATH}/control/$<TARGET_FILE_NAME:plasmazones_control_module>"
    DEPENDS plasmazones_control_module
    COMMENT "Copying the plasmazones control module to ${PLASMAZONES_SETTINGS_PLUGIN_PATH}/control"
    VERBATIM)

# update-ts refreshes control-module-plasmazones_*.ts from the sources of
# modules/plasmazones/: C++, QML through tools/qml-i18n-stubs.py, and module
# metadata strings (MODULE_STRINGS_FILE, context PhosphorControlModule).
# See cmake/PhosphorTranslations.cmake for the main catalog and merge step.
find_package(Qt6LinguistTools QUIET)
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Qt6LinguistTools_FOUND AND Python3_Interpreter_FOUND AND TARGET update-ts)
    set(_pz_ts_dir "${PROJECT_SOURCE_DIR}/plasmazones/data/translations")
    set(_pz_stub_dir "${_pz_ts_dir}/.qml-stubs")
    file(GLOB _pz_module_cpp CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/modules/plasmazones/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/modules/plasmazones/*.h")
    file(GLOB _pz_module_qml CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/modules/plasmazones/qml/*.qml")
    get_target_property(_pz_module_extra plasmazones_control_module MODULE_STRINGS_FILE)
    file(GLOB _pz_module_ts CONFIGURE_DEPENDS "${_pz_ts_dir}/control-module-plasmazones_*.ts")
    phosphor_ts_work_files(_pz_module_work ${_pz_module_ts})
    set(_pz_list "${_pz_stub_dir}/settings-plasmazones.txt")
    add_custom_target(update-ts-settings
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${_pz_stub_dir}
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/qml-i18n-stubs.py
            --source-root ${PROJECT_SOURCE_DIR} --out-dir ${_pz_stub_dir}/plasmazones --list ${_pz_list}
            ${_pz_module_qml}
        COMMAND ${Python3_EXECUTABLE} ${PHOSPHOR_TS_UPDATE_TOOL} prepare --work-dir ${PHOSPHOR_TS_WORK_DIR}
            ${_pz_module_ts}
        COMMAND Qt6::lupdate -no-obsolete
            -I ${PROJECT_SOURCE_DIR}/libs/plasmazones-core/src
            -I ${CMAKE_CURRENT_SOURCE_DIR}/modules/plasmazones
            -I ${phosphor-libs_SOURCE_DIR}/libs/phosphor-control/include
            ${_pz_module_cpp} ${_pz_module_extra} "@${_pz_list}"
            -ts ${_pz_module_work}
        COMMENT "Updating the control-module-plasmazones catalog from its sources (lupdate)"
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        VERBATIM)
    add_dependencies(update-ts-settings plasmazones_control_module_module_metadata)
    add_dependencies(update-ts update-ts-settings)
endif()

if(PROJECT_IS_TOP_LEVEL AND BUILD_TESTING)
    add_subdirectory(tests)
endif()
