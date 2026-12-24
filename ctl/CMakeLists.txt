# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# plasmazonesctl, the command-line IPC client for the PlasmaZones daemon.
# Links only PhosphorIpcCli, PhosphorIpcCore, and Qt6::Core so scripts and
# keybindings start quickly without GUI, QML, D-Bus, or KF6 libraries.

add_executable(plasmazonesctl
    src/main.cpp
    src/socketdiscovery.cpp
    src/socketdiscovery.h
)

target_include_directories(plasmazonesctl
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_features(plasmazonesctl PRIVATE cxx_std_20)
target_compile_definitions(plasmazonesctl PRIVATE PLASMAZONES_VERSION="${PROJECT_VERSION}")

target_link_libraries(plasmazonesctl
    PRIVATE
        PhosphorIpc::PhosphorIpcCli
        PhosphorIpc::PhosphorIpcCore
        Qt6::Core
)

install(TARGETS plasmazonesctl DESTINATION ${KDE_INSTALL_BINDIR})
phosphor_install_embedded(FOR plasmazonesctl)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
