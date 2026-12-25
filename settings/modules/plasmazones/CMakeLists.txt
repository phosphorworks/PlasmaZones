# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The `plasmazones` control module: a plugin of the `control` seam that a
# phosphor-control ModuleHost loads. It holds what only PlasmaZones has: its
# About page and the sections that it adds to pages of the `placement`
# module. It links the static QML module of this directory, so the plugin
# carries its QML and its types. It does not link the placement library. The
# two modules meet only through extension slots and the config file.

# phosphor_install_seam_plugin.
include("${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorSuite.cmake")

# The objects of a static QML module go into the plugin, a shared object.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# The QML of the module and the singleton that translates it.
add_library(plasmazones_control_module_qml STATIC
    plasmazonesqmli18n.cpp
    plasmazonesqmli18n.h
)
target_link_libraries(plasmazones_control_module_qml PUBLIC Qt6::Core Qt6::Qml)
qt_add_qml_module(plasmazones_control_module_qml
    URI org.plasmazones.controlmodule
    VERSION 1.0
    IMPORT_PATH ${_pz_settings_qml_import_paths}
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/org/plasmazones/controlmodule
    QML_FILES
        qml/AboutPage.qml
        qml/FocusedModeSection.qml
        qml/KWinConsentSection.qml
        qml/KWinDesktopShortcutsSection.qml
        qml/RenderingSection.qml
)
# The compiler of this QML reads the types of org.phosphor.control and
# Phosphor.Design from qml_install/ (IMPORT_PATH above), so those modules are
# built first.
foreach(_pz_qml_shared IN ITEMS PhosphorControlQmlSharedplugin PhosphorDesignQmlSharedplugin)
    if(TARGET ${_pz_qml_shared})
        add_dependencies(plasmazones_control_module_qml ${_pz_qml_shared})
    endif()
endforeach()
# The type registration includes the header of each type by its file name.
target_include_directories(plasmazones_control_module_qml PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_library(plasmazones_control_module MODULE
    aboutpagecontroller.cpp
    aboutpagecontroller.h
    daemonwatcher.cpp
    daemonwatcher.h
    hostkeydomain.cpp
    hostkeydomain.h
    plasmazonescomposition.cpp
    plasmazonescomposition.h
    plasmazonesmodule.cpp
    plasmazonesmodule.h
    plasmazonesmodulelogging.h
    sectiondomains.cpp
    sectiondomains.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../../src/utils/gpudevicelist.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../src/utils/gpudevicelist.h
)
target_include_directories(plasmazones_control_module PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src)
target_link_libraries(plasmazones_control_module
    PRIVATE
        plasmazones_control_module_qml
        plasmazones_control_module_qmlplugin
        plasmazones_core
        PhosphorControl::PhosphorControl
        PhosphorIpc::PhosphorIpcCore
        PhosphorPlacementIpc::PhosphorPlacementIpc
        Qt6::Core
)
set_target_properties(plasmazones_control_module PROPERTIES
    PREFIX ""
    OUTPUT_NAME plasmazones
    AUTOMOC ON
)

# The metadata: the page, the sections and their search entries. The
# function writes the module_metadata.json that Q_PLUGIN_METADATA embeds,
# with the names translated from the catalogs of the module (context
# PhosphorControlModule). The English catalog is the source template, with
# no translations. UNFINISHED: the catalogs ship their unfinished
# translations, as the code strings do.
file(GLOB _pz_module_ts CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/plasmazones/data/translations/control-module-plasmazones_*.ts")
list(FILTER _pz_module_ts EXCLUDE REGEX "_en\\.ts$")
phosphor_add_control_module_metadata(plasmazones_control_module
    METADATA ${CMAKE_CURRENT_SOURCE_DIR}/plasmazones-module.json
    VERSION ${PROJECT_VERSION}
    TS_FILES ${_pz_module_ts}
    UNFINISHED)

# Installs the plugin under the `control` seam and writes the ABI stamp,
# without which the plugin catalog refuses it.
phosphor_install_seam_plugin(plasmazones_control_module SEAM control)

# The two modules meet only through extension slots and the config file. The
# configure fails when the plugin reaches the placement library through its
# links.
include("${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorLinkFirewall.cmake")
phosphor_link_firewall(plasmazones_control_module_placement
    TARGETS plasmazones_control_module plasmazones_control_module_qml
    FORBID "^PhosphorPlacementSettings"
    REASON "the plasmazones module meets the placement module only through extension slots and the config file")
