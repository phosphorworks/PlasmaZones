# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# plasmazones-settings, the settings app: the shell of the window in src/ and
# qml/, the host tier in host/, the plasmazones module in modules/plasmazones/,
# and its desktop entry and AppStream metadata in data/. The pages come from
# the control modules, which the app loads as plugins: placement from
# phosphor-engine-libs, and plasmazones. Kirigami, no KDE System Settings
# dependency.

find_package(KF6Kirigami REQUIRED)

# Suppress -Wmissing-include-dirs for Qt-managed AUTOMOC scratch dirs.
# KDECompilerSettings enables the warning globally, and qt_add_qml_module
# adds `<target>_autogen/include` to each generated sub-target's -I list;
# the no-Q_OBJECT sub-targets (qmltyperegistration, resource init) leave
# that dir empty or — after `--clean-first` — missing, so cc1plus fires
# before AUTOMOC recreates it. DIRECTORY level so every implicitly-named
# sub-target inherits it.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

# ═══════════════════════════════════════════════════════════════════════════════
# Layer Shell Qt Plugin - now provided by PhosphorWayland library
# ═══════════════════════════════════════════════════════════════════════════════
# The QPA plugin (phosphorwayland-qpa) is built and installed by phosphor-libs/libs/phosphor-wayland/CMakeLists.txt.
# PhosphorWayland::registerLayerShellPlugin() sets
# QT_WAYLAND_SHELL_INTEGRATION=phosphorwayland. There is no PlasmaZones::
# forwarder; callers use the PhosphorWayland symbol directly.

# The host tier: the window's navigation, the ModuleHost, the deep links, the
# single-instance claim and the translations, behind a firewall that keeps it
# free of the app (host/CMakeLists.txt). The window shell of the app links it.
add_subdirectory(host)

set(plasmazones_settings_SRCS
    src/main.cpp
    src/daemoncontroller.h
    src/daemoncontroller.cpp
    # The page check of the test suite (--check-pages).
    src/app/pagecheck.h
    src/app/pagecheck.cpp
    # The addresses of the deep links of older versions.
    src/app/settingsaddress.h
    src/app/settingsaddress.cpp
    # The commands of the window in the global search.
    src/app/shellsearch.h
    src/app/shellsearch.cpp
    # The chords that the shortcut overlay lists.
    src/app/shortcutreference.h
    src/app/shortcutreference.cpp
    # The simple or advanced mode, kept between runs.
    src/appstate/uimode.h
    src/appstate/uimode.cpp
    src/appstate/whatsnewhistory.h
    src/appstate/whatsnewhistory.cpp
)

add_executable(plasmazones-settings ${plasmazones_settings_SRCS})

# plasmazones_placement_host holds what PlasmaZones gives the placement
# settings module (PhosphorEngineRuntime::PlacementSettingsHost):
#  - The wobble lattice of the move preview.
#  - The prerequisite of dynamic workspaces.
#  - The layout import from KZones.
# The settings app and the tests of the modules link it.
# Not in the host tier (host/), which links only phosphor-libs and Qt.
add_library(plasmazones_placement_host STATIC
    placementhost/plasmazonesplacementhost.cpp
    placementhost/plasmazonesplacementhost.h
    src/utils/kzonesimporter.cpp
    src/utils/kzonesimporter.h
)
target_include_directories(plasmazones_placement_host
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/placementhost
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(plasmazones_placement_host
    PUBLIC
        plasmazones_core
    PRIVATE
        plasmazones_mesh_sim
        PhosphorRules::PhosphorRules
        PhosphorZones::PhosphorZones
        Qt6::Core
)

# The QML compiler of the app and of the plugin reads the types of each
# shared module that it imports. It reads them from where they are built
# (qml_install/). With an installed phosphor-libs, its modules' types are in
# its static import directory.
set(_pz_settings_qml_import_paths "${CMAKE_BINARY_DIR}/qml_install")
if(PHOSPHOR_LIBS_INSTALLED)
    list(APPEND _pz_settings_qml_import_paths "${PhosphorControl_STATIC_QML_IMPORT_PATH}")
endif()

# The `plasmazones` control module plugin (modules/plasmazones/).
add_subdirectory(modules/plasmazones)

# The modules of the app in the build tree, below
# <build>/plugins/control/, where PHOSPHOR_WORKS_PLUGIN_PATH=<build>/plugins
# finds them (docs/DEVELOPMENT.md). The plugin catalog refuses a symbolic
# link, and a file or directory that the group or others can write, so each
# plugin is copied and then made writable by its owner only, whatever the
# umask. An installed app finds the installed modules without it.
set(PLASMAZONES_SETTINGS_PLUGIN_PATH "${CMAKE_BINARY_DIR}/plugins")
add_custom_target(plasmazones_settings_modules ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${PLASMAZONES_SETTINGS_PLUGIN_PATH}/control"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:PhosphorPlacementSettingsModule>
        $<TARGET_FILE:plasmazones_control_module> "${PLASMAZONES_SETTINGS_PLUGIN_PATH}/control/"
    COMMAND chmod go-w "${PLASMAZONES_SETTINGS_PLUGIN_PATH}" "${PLASMAZONES_SETTINGS_PLUGIN_PATH}/control"
        "${PLASMAZONES_SETTINGS_PLUGIN_PATH}/control/$<TARGET_FILE_NAME:PhosphorPlacementSettingsModule>"
        "${PLASMAZONES_SETTINGS_PLUGIN_PATH}/control/$<TARGET_FILE_NAME:plasmazones_control_module>"
    DEPENDS PhosphorPlacementSettingsModule plasmazones_control_module
    COMMENT "Copying the settings modules to ${PLASMAZONES_SETTINGS_PLUGIN_PATH}/control"
    VERBATIM)

# The catalog of each part of the settings app, and update-ts for them.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/SettingsCatalogs.cmake)

# update-ts refreshes the catalog of each part of the settings app
# (settings/cmake/SettingsCatalogs.cmake) from the sources of that part: the
# C++, the QML through the stubs of tools/qml-i18n-stubs.py, and for a module
# the strings of its metadata (MODULE_STRINGS_FILE, context
# PhosphorControlModule). The placement module is in phosphor-engine-libs. Its
# C++ and its QML translate in the context PhosphorPlacementSettings. One
# lupdate run for each catalog, so -no-obsolete drops only what the part no
# longer uses. See cmake/PhosphorTranslations.cmake for the main catalog.
find_package(Qt6LinguistTools QUIET)
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Qt6LinguistTools_FOUND AND Python3_Interpreter_FOUND AND TARGET update-ts)
    set(_pz_ts_dir "${PROJECT_SOURCE_DIR}/plasmazones/data/translations")
    set(_pz_stub_dir "${_pz_ts_dir}/.qml-stubs")
    set(_pz_placement_dir "${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-placement-settings")
    set(_pz_update "")
    foreach(_pz_part IN ITEMS placement plasmazones host)
        set(_pz_part_cpp "")
        set(_pz_part_qml "")
        set(_pz_stub_root "${PROJECT_SOURCE_DIR}")
        set(_pz_stub_context "")
        if(_pz_part STREQUAL "placement")
            set(_pz_catalog control-module-placement)
            file(GLOB_RECURSE _pz_part_cpp CONFIGURE_DEPENDS
                "${_pz_placement_dir}/src/*.cpp" "${_pz_placement_dir}/src/*.h"
                "${_pz_placement_dir}/module/*.cpp" "${_pz_placement_dir}/module/*.h")
            file(GLOB_RECURSE _pz_part_qml CONFIGURE_DEPENDS "${_pz_placement_dir}/qml/*.qml")
            get_target_property(_pz_part_extra PhosphorPlacementSettingsModule MODULE_STRINGS_FILE)
            # The stubs of the QML of phosphor-engine-libs keep its paths.
            set(_pz_stub_root "${phosphor-engine-libs_SOURCE_DIR}")
            set(_pz_stub_context --context PhosphorPlacementSettings)
        else()
            if(_pz_part STREQUAL "host")
                set(_pz_catalog facet)
                # The chrome and the page kit of phosphor-control are the
                # window of the app shell.
                file(GLOB_RECURSE _pz_part_extra CONFIGURE_DEPENDS
                    "${phosphor-libs_SOURCE_DIR}/libs/phosphor-control/src/*.cpp"
                    "${phosphor-libs_SOURCE_DIR}/libs/phosphor-control/qml/*.qml")
            else()
                set(_pz_catalog control-module-plasmazones)
                get_target_property(_pz_part_extra plasmazones_control_module MODULE_STRINGS_FILE)
            endif()
            foreach(_pz_file IN LISTS PLASMAZONES_SETTINGS_I18N_${_pz_part})
                if(_pz_file MATCHES "\\.qml$")
                    list(APPEND _pz_part_qml "${CMAKE_CURRENT_SOURCE_DIR}/${_pz_file}")
                else()
                    list(APPEND _pz_part_cpp "${CMAKE_CURRENT_SOURCE_DIR}/${_pz_file}")
                endif()
            endforeach()
        endif()
        file(GLOB _pz_part_ts CONFIGURE_DEPENDS "${_pz_ts_dir}/${_pz_catalog}_*.ts")
        # lupdate writes work copies. update-ts, which runs after this target,
        # merges the real message changes of every catalog back with
        # tools/ts-update.py (cmake/PhosphorTranslations.cmake says why).
        phosphor_ts_work_files(_pz_part_work ${_pz_part_ts})
        set(_pz_list "${_pz_stub_dir}/settings-${_pz_part}.txt")
        list(APPEND _pz_update
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/qml-i18n-stubs.py
                --source-root ${_pz_stub_root} --out-dir ${_pz_stub_dir}/${_pz_part} --list ${_pz_list}
                ${_pz_stub_context} ${_pz_part_qml}
            COMMAND ${Python3_EXECUTABLE} ${PHOSPHOR_TS_UPDATE_TOOL} prepare --work-dir ${PHOSPHOR_TS_WORK_DIR}
                ${_pz_part_ts}
            COMMAND Qt6::lupdate -no-obsolete
                -I ${PROJECT_SOURCE_DIR}/libs/plasmazones-core/src
                -I ${CMAKE_CURRENT_SOURCE_DIR}/src
                -I ${CMAKE_CURRENT_SOURCE_DIR}/host/src
                -I ${phosphor-libs_SOURCE_DIR}/libs/phosphor-control/include
                -I ${_pz_placement_dir}/src
                ${_pz_part_cpp} ${_pz_part_extra} "@${_pz_list}"
                -ts ${_pz_part_work})
    endforeach()
    add_custom_target(update-ts-settings
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${_pz_stub_dir}
        ${_pz_update}
        COMMENT "Updating the catalogs of the settings app from its sources (lupdate)"
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        VERBATIM)
    add_dependencies(update-ts-settings PhosphorPlacementSettingsModule_module_metadata
                     plasmazones_control_module_module_metadata)
    add_dependencies(update-ts update-ts-settings)
endif()

target_include_directories(plasmazones-settings PRIVATE
    ${PROJECT_BINARY_DIR}/generated
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    # qt_add_qml_module's generated type registration includes QML_ELEMENT
    # headers by bare basename (__has_include(<windowgeometry.h>)), so the
    # directory holding those sources must be an include dir.
    ${CMAKE_CURRENT_SOURCE_DIR}/src/appstate
)

# The QML of the settings is in settings/qml/, beside src/ as Afterglow
# keeps afterglow/qml/. Each file keeps the resource path that it had when it
# was in this directory (qml/<file>), so the qrc URLs and the qmldir do not
# change.
set(_pz_settings_qml ${CMAKE_CURRENT_SOURCE_DIR}/qml)
file(GLOB_RECURSE _pz_settings_qml_files RELATIVE ${_pz_settings_qml} CONFIGURE_DEPENDS ${_pz_settings_qml}/*.qml ${_pz_settings_qml}/*.js)
foreach(_pz_qml_file IN LISTS _pz_settings_qml_files)
    set_source_files_properties(${_pz_settings_qml}/${_pz_qml_file} PROPERTIES QT_RESOURCE_ALIAS qml/${_pz_qml_file})
endforeach()

qt_add_qml_module(plasmazones-settings
    URI org.plasmazones.settings
    VERSION 1.0
    IMPORT_PATH ${_pz_settings_qml_import_paths}
    RESOURCE_PREFIX /qt/qml
    SOURCES
        # WindowGeometry: a singleton of stateless helpers, exposed to QML
        # with QML_ELEMENT. The type registration needs its source here.
        src/appstate/windowgeometry.h
        src/appstate/windowgeometry.cpp
    QML_FILES
        ${_pz_settings_qml}/Main.qml
        ${_pz_settings_qml}/components/GlobalSearchField.qml
        ${_pz_settings_qml}/dialogs/ConfirmDialogs.qml
        ${_pz_settings_qml}/dialogs/KeyboardShortcutOverlay.qml
        ${_pz_settings_qml}/dialogs/WhatsNewDialog.qml
    NO_PLUGIN
)

# Embed What is new data at :/whatsnew.json for standalone and build-tree runs.
# PhosphorFsLoader::ReleaseNotesStore validates it on load against the
# canonical schema embedded in phosphor-fsloader.
qt_add_resources(plasmazones-settings "whatsnew_data"
    PREFIX "/"
    BASE "${PROJECT_SOURCE_DIR}/plasmazones/data"
    FILES
        ${PROJECT_SOURCE_DIR}/plasmazones/data/whatsnew.json
)

target_link_libraries(plasmazones-settings
    PRIVATE
        plasmazones_settings_host  # the host tier (host/)
        plasmazones_placement_host  # what PlasmaZones gives the placement module, and KZones
        plasmazones_core
        PhosphorShortcuts::PhosphorShortcuts  # releaseStrandedGlobalShortcutBlock
        PhosphorFsLoader::PhosphorFsLoader  # ReleaseNotesStore — loads and tracks whatsnew.json
        PhosphorPaths::PhosphorPaths  # appStateDir for shared release notes state
        PhosphorAnimation::PhosphorAnimation  # motion runtime
        # The backing library of the shared org.phosphor.animation module:
        # main.cpp sets the default curve registry and clock manager in it,
        # and the module that the QML engine loads reads the same copy.
        PhosphorAnimation::PhosphorAnimationQmlShared
        # The same for Phosphor.Design: main.cpp uses its rule for a font.
        PhosphorDesignQmlShared
        PhosphorControl::PhosphorControl  # ApplicationController, ModuleHost, SearchController
        PhosphorIpc::PhosphorIpcCore  # DaemonController IPC presence
        PhosphorPlacementIpc::PhosphorPlacementIpc  # roleSocketPath, placement/daemon targets
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::Widgets
        KF6::Kirigami
)

# The shared QML modules of the settings app. The app links none of them: the
# engine loads each one from the import directory in PlasmaZones' private
# library directory (main.cpp adds it), so the process has one copy of each,
# which a control module loaded as a plugin can import by URI too. A linked
# module would be a second copy of its types. The app links the backing
# libraries of org.phosphor.animation and Phosphor.Design only, for their C++
# API. phosphor-libs' own modules come from the system's QML path when
# PlasmaZones links an installed phosphor-libs (the Nix package).
set(_pz_settings_shared_qml_modules Phosphor.Components Phosphor.Design org.phosphor.zonerendering)
if(NOT PHOSPHOR_LIBS_INSTALLED)
    list(APPEND _pz_settings_shared_qml_modules org.phosphor.control org.phosphor.animation org.phosphor.surface)
endif()
# Built before the app, so that the compiler of the app's QML finds their
# types (IMPORT_PATH above), and a build-tree run finds them in qml_install/.
foreach(_pz_qml_shared IN ITEMS PhosphorComponentsQmlShared PhosphorDesignQmlShared
                                PhosphorZoneRenderingQmlShared
                                PhosphorControlQmlShared PhosphorAnimationQmlShared
                                PhosphorSurfaceQuickQmlShared)
    if(TARGET ${_pz_qml_shared})
        add_dependencies(plasmazones-settings ${_pz_qml_shared}plugin)
    endif()
endforeach()
# The import directory, relative to the program, for main.cpp.
phosphor_embedded_dirs(QMLDIR _pz_settings_qmldir)
foreach(_pz_dir_var IN ITEMS KDE_INSTALL_BINDIR _pz_settings_qmldir)
    if(IS_ABSOLUTE "${${_pz_dir_var}}")
        set(${_pz_dir_var}_full "${${_pz_dir_var}}")
    else()
        set(${_pz_dir_var}_full "${CMAKE_INSTALL_PREFIX}/${${_pz_dir_var}}")
    endif()
endforeach()
file(RELATIVE_PATH _pz_settings_qmldir_relative "${KDE_INSTALL_BINDIR_full}" "${_pz_settings_qmldir_full}")
target_compile_definitions(plasmazones-settings PRIVATE
    PLASMAZONES_SETTINGS_QML_IMPORT_DIR="${_pz_settings_qmldir_relative}")
# The same place in the build tree links to the directory where the shared
# modules are built, so the program also runs from the build tree. The link is
# made only inside the build tree.
get_target_property(_pz_settings_output_dir plasmazones-settings RUNTIME_OUTPUT_DIRECTORY)
if(NOT _pz_settings_output_dir)
    set(_pz_settings_output_dir "${CMAKE_CURRENT_BINARY_DIR}")
endif()
set(_pz_settings_build_qmldir "${_pz_settings_output_dir}/${_pz_settings_qmldir_relative}")
cmake_path(NORMAL_PATH _pz_settings_build_qmldir)
cmake_path(IS_PREFIX CMAKE_BINARY_DIR "${_pz_settings_build_qmldir}" NORMALIZE _pz_settings_build_qmldir_inside)
if(_pz_settings_build_qmldir_inside)
    cmake_path(GET _pz_settings_build_qmldir PARENT_PATH _pz_settings_build_qmldir_parent)
    add_custom_command(TARGET plasmazones-settings POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_pz_settings_build_qmldir_parent}"
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${_pz_settings_build_qmldir}"
        COMMAND ${CMAKE_COMMAND} -E create_symlink "${CMAKE_BINARY_DIR}/qml_install" "${_pz_settings_build_qmldir}"
        VERBATIM)
else()
    message(STATUS "plasmazones-settings: no import directory in the build tree. "
                   "Set QML_IMPORT_PATH to ${CMAKE_BINARY_DIR}/qml_install to run it from there.")
endif()

add_dependencies(plasmazones-settings plasmazones_settings_modules)

install(TARGETS plasmazones-settings DESTINATION ${KDE_INSTALL_BINDIR})
# The embedded Phosphor libraries that it links are installed with it, and the
# shared QML modules in the import directory.
phosphor_install_embedded(FOR plasmazones-settings QML_MODULES ${_pz_settings_shared_qml_modules})
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/data/org.phosphor_works.Facet.desktop DESTINATION ${KDE_INSTALL_APPDIR})
# AppStream metainfo: so Discover, GNOME Software and the KDE store list the
# settings app with its summary, screenshots and content rating.
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/data/org.phosphor_works.Facet.metainfo.xml
        DESTINATION ${KDE_INSTALL_METAINFODIR})

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
