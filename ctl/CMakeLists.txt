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

# The completion scripts. At each Tab, a script asks plasmazonesctl for the
# words, and plasmazonesctl asks the daemon that runs. So the scripts name no
# function.
foreach(_plasmazonesctl_shell bash zsh fish)
    add_custom_command(OUTPUT plasmazonesctl.${_plasmazonesctl_shell}
        COMMAND plasmazonesctl completion ${_plasmazonesctl_shell} > plasmazonesctl.${_plasmazonesctl_shell}
        DEPENDS plasmazonesctl
        VERBATIM)
endforeach()
add_custom_target(plasmazonesctl_completions ALL
    DEPENDS plasmazonesctl.bash plasmazonesctl.zsh plasmazonesctl.fish)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/plasmazonesctl.bash
    DESTINATION ${KDE_INSTALL_DATADIR}/bash-completion/completions RENAME plasmazonesctl)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/plasmazonesctl.zsh
    DESTINATION ${PLASMAZONES_ZSH_COMPLETION_INSTALL_DIR} RENAME _plasmazonesctl)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/plasmazonesctl.fish
    DESTINATION ${KDE_INSTALL_DATADIR}/fish/vendor_completions.d)

# The man page and docs/plasmazonesctl.md, from two files: the text about the
# program, and the schemas of the targets of the daemon.
# test_plasmazonesctl_reference compares the schemas with the real targets, and
# writes them with PLASMAZONES_WRITE_SCHEMAS=1.
set(_plasmazonesctl_program ${CMAKE_CURRENT_SOURCE_DIR}/plasmazonesctl.program.json)
set(_plasmazonesctl_schemas ${PROJECT_SOURCE_DIR}/docs/plasmazonesctl.schemas.json)
set(_plasmazonesctl_page ${PROJECT_SOURCE_DIR}/docs/plasmazonesctl.md)

add_custom_command(OUTPUT plasmazonesctl.1
    COMMAND PhosphorIpc::phosphor-ipc-reference man ${_plasmazonesctl_program} ${_plasmazonesctl_schemas}
        --output plasmazonesctl.1
    DEPENDS PhosphorIpc::phosphor-ipc-reference ${_plasmazonesctl_program} ${_plasmazonesctl_schemas}
    VERBATIM)
add_custom_target(plasmazonesctl_man ALL DEPENDS plasmazonesctl.1)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/plasmazonesctl.1 DESTINATION ${KDE_INSTALL_MANDIR}/man1)

# `cmake --build build --target plasmazonesctl_page` writes the page. The test
# test_plasmazonesctl_page fails when the page does not match the two files.
add_custom_target(plasmazonesctl_page
    COMMAND PhosphorIpc::phosphor-ipc-reference markdown ${_plasmazonesctl_program} ${_plasmazonesctl_schemas}
        --output ${_plasmazonesctl_page}
    VERBATIM)

if(BUILD_TESTING)
    add_subdirectory(tests)
    add_test(NAME test_plasmazonesctl_page
        COMMAND PhosphorIpc::phosphor-ipc-reference markdown ${_plasmazonesctl_program} ${_plasmazonesctl_schemas}
            --check ${_plasmazonesctl_page})
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
    phosphor_apply_command_test_isolation(test_plasmazonesctl_page)
endif()
