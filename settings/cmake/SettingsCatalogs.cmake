# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The catalogs of the settings app. Each module has one catalog,
# control-module-<module>_<lang>.ts, with the strings of its code and of its
# metadata (context PhosphorControlModule). The app shell, Facet, has
# facet_<lang>.ts, which also holds the chrome and the page kit of
# phosphor-control. A string that several parts use is in the catalog of each
# of them.
#
# - placement: the placement settings module of phosphor-engine-libs
#   (libs/phosphor-placement-settings), context PhosphorPlacementSettings.
#   settings/CMakeLists.txt reads its sources from that tree.
# - plasmazones: the files of PLASMAZONES_SETTINGS_I18N_plasmazones below.
# - host: the files of PLASMAZONES_SETTINGS_I18N_host below.
#
# Included from settings/CMakeLists.txt after the module targets.

# The plasmazones module: what only KWin and Plasma have. The list also holds
# its plugin (modules/plasmazones/), what the app gives the placement module
# (placementhost/ and the KZones import), and What's New.
file(GLOB _pz_i18n_plasmazones_module RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/modules/plasmazones/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/modules/plasmazones/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/modules/plasmazones/qml/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/placementhost/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/placementhost/*.h
)
set(PLASMAZONES_SETTINGS_I18N_plasmazones
    ${_pz_i18n_plasmazones_module}
    qml/WhatsNewPage.qml
    src/appstate/whatsnewhistory.cpp
    src/appstate/whatsnewhistory.h
    src/utils/gpudevicelist.cpp
    src/utils/gpudevicelist.h
    src/utils/kzonesimporter.cpp
    src/utils/kzonesimporter.h
)

# The app shell: the host tier (host/), the window, its widgets and dialogs.
file(GLOB _pz_i18n_host_globbed RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/qml/components/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/qml/dialogs/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/host/src/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/host/src/*.h
)
set(PLASMAZONES_SETTINGS_I18N_host
    ${_pz_i18n_host_globbed}
    qml/Main.qml
    src/main.cpp
    src/appstate/windowgeometry.cpp
    src/appstate/windowgeometry.h
    src/daemoncontroller.cpp
    src/daemoncontroller.h
)
