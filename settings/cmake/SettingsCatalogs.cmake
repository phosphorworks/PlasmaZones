# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The catalogs of the settings app. Each module has one catalog,
# control-module-<module>_<lang>.ts, with the strings of its code (context
# "plasmazones", and the file contexts of qsTr) and of its metadata (context
# PhosphorControlModule). The app shell, Facet, has facet_<lang>.ts, which
# also holds the chrome of phosphor-control. A string that several parts use
# is in the catalog of each of them.
#
# A file belongs to the placement module unless the lists below name it.
# Included from settings/CMakeLists.txt after the module targets.

# The plasmazones module: what only KWin and Plasma have. The list also holds
# its plugin (modules/plasmazones/), what the app gives the placement module
# (placementhost/), and the pages of the app that the plugin replaces.
file(GLOB _pz_i18n_plasmazones_module RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/modules/plasmazones/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/modules/plasmazones/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/modules/plasmazones/qml/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/placementhost/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/placementhost/*.h
)
set(PLASMAZONES_SETTINGS_I18N_plasmazones
    ${_pz_i18n_plasmazones_module}
    qml/AboutPage.qml
    qml/WhatsNewPage.qml
    qml/RenderingCard.qml
    qml/pages/animations/AnimationsShellPage.qml
    qml/pages/decoration/DecorationShellPage.qml
    qml/pages/layouts/KZonesImportLabels.qml
    qml/pages/workspaces/KWinDesktopShortcutsRow.qml
    qml/pages/workspaces/KWinPerOutputConsentMessage.qml
    src/appstate/whatsnewhistory.cpp
    src/appstate/whatsnewhistory.h
    src/pages/hostrendering.cpp
    src/pages/hostrendering.h
    src/utils/gpudevicelist.cpp
    src/utils/gpudevicelist.h
    src/utils/kzonesimporter.cpp
    src/utils/kzonesimporter.h
)

# The app shell: the host tier (host/), the window, the shared widgets and
# dialogs, and the app services.
file(GLOB _pz_i18n_host_globbed RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/qml/components/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/qml/dialogs/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/appstate/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/appstate/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/host/src/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/host/src/*.h
)
# The shared widgets that hold a placement concept stay with that module.
list(FILTER _pz_i18n_host_globbed EXCLUDE REGEX
    "/(TriggerGraceRow|TriggerLabels|ConfigTriggerGraceRow|WindowFilterCard|GlobalTimingDefaultsCard|MatchValueCombo|ModifierAndMouseCheckBoxes)\\.qml$")
set(PLASMAZONES_SETTINGS_I18N_host
    ${_pz_i18n_host_globbed}
    qml/Main.qml
    src/main.cpp
    src/daemoncontroller.cpp
    src/daemoncontroller.h
    src/pageadapter.cpp
    src/pageadapter.h
    src/search/searchcatalog.cpp
    src/search/searchcatalog.h
)
list(REMOVE_ITEM PLASMAZONES_SETTINGS_I18N_host ${PLASMAZONES_SETTINGS_I18N_plasmazones})

# The placement module: every other file.
file(GLOB_RECURSE PLASMAZONES_SETTINGS_I18N_placement RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.h
)
list(REMOVE_ITEM PLASMAZONES_SETTINGS_I18N_placement
    ${PLASMAZONES_SETTINGS_I18N_plasmazones} ${PLASMAZONES_SETTINGS_I18N_host})
