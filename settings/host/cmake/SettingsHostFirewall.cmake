# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# plasmazones_settings_host_firewall(TARGETS <target>...
#                                    [LIBRARY_DIRS <dir>...]
#                                    [LIBRARY_PACKAGES <package>...])
#
# The firewall of the settings host (settings/host). The host is the part of
# the settings app that every module plugin runs in, so it builds on
# phosphor-libs and Qt only. It loads the shared QML modules at run time from
# the import directory and links none of them. Its link closure reaches
# nothing else, and it compiles with no include directory of the app. Call it
# from the directory that declares the host as a project of its own. The app
# is then every other directory of the build (phosphor_link_firewall NO_APP).
#
# - LIBRARY_DIRS: the source directories of the phosphor-libs trees that the
#   build adds. Each target that they and their subdirectories define is
#   allowed.
# - LIBRARY_PACKAGES: the CMake packages of an installed phosphor-libs. Each
#   imported <package>::<name> target is allowed. Only the packages named are
#   allowed, so a host that links a library of phosphor-libs that the list
#   does not name passes with LIBRARY_DIRS and fails with LIBRARY_PACKAGES.
#   Add the package to the list (PLASMAZONES_PHOSPHOR_PACKAGES) first.
#
# Qt's imported targets are allowed, and so is everything that they and the
# allowed libraries link (Qt's wrappers of system libraries, the third-party
# libraries of phosphor-libs). The configure fails when a target of the
# closure is none of these, when it is a target of the app, or when an include
# directory lies in the app. The error names the link or the include
# directory, and for a link the chain of links.
#
# Needs phosphor_link_firewall (PhosphorLinkFirewall.cmake of phosphor-libs).
# The allowed closure names each link item as that module does
# (_phosphor_link_firewall_item), so both walks agree.

function(plasmazones_settings_host_firewall)
    cmake_parse_arguments(arg "" "" "TARGETS;LIBRARY_DIRS;LIBRARY_PACKAGES" ${ARGN})
    if(arg_UNPARSED_ARGUMENTS OR NOT arg_TARGETS OR NOT (arg_LIBRARY_DIRS OR arg_LIBRARY_PACKAGES))
        message(FATAL_ERROR "plasmazones_settings_host_firewall: TARGETS <target>... and LIBRARY_DIRS <dir>... "
                            "or LIBRARY_PACKAGES <package>..., got: ${ARGN}")
    endif()
    if(NOT COMMAND phosphor_link_firewall OR NOT COMMAND _phosphor_link_firewall_item)
        message(FATAL_ERROR "plasmazones_settings_host_firewall needs phosphor_link_firewall: include "
                            "PhosphorLinkFirewall.cmake of phosphor-libs first")
    endif()

    # The seeds: every imported Qt target of the build, and the targets of
    # each library tree or package. Each seed is allowed, and so is every
    # item of its interface link closure. The closures of imported targets
    # and of the library trees are complete here, because their directories
    # are done.
    set(_seeds)
    set(_dirs "${CMAKE_SOURCE_DIR}")
    while(_dirs)
        list(POP_FRONT _dirs _dir)
        get_property(_imported DIRECTORY "${_dir}" PROPERTY IMPORTED_TARGETS)
        foreach(_target IN LISTS _imported)
            if(_target MATCHES "^Qt6?::")
                list(APPEND _seeds "${_target}")
            endif()
            foreach(_package IN LISTS arg_LIBRARY_PACKAGES)
                if(_target MATCHES "^${_package}::")
                    list(APPEND _seeds "${_target}")
                endif()
            endforeach()
        endforeach()
        get_property(_subdirs DIRECTORY "${_dir}" PROPERTY SUBDIRECTORIES)
        list(APPEND _dirs ${_subdirs})
    endwhile()
    foreach(_root IN LISTS arg_LIBRARY_DIRS)
        set(_dirs "${_root}")
        while(_dirs)
            list(POP_FRONT _dirs _dir)
            get_property(_targets DIRECTORY "${_dir}" PROPERTY BUILDSYSTEM_TARGETS)
            list(APPEND _seeds ${_targets})
            get_property(_subdirs DIRECTORY "${_dir}" PROPERTY SUBDIRECTORIES)
            list(APPEND _dirs ${_subdirs})
        endwhile()
    endforeach()

    set(_allowed_items)
    set(_queue ${_seeds})
    while(_queue)
        list(POP_FRONT _queue _item)
        _phosphor_link_firewall_item("${_item}" _item)
        if(_item STREQUAL "" OR _item IN_LIST _allowed_items)
            continue()
        endif()
        list(APPEND _allowed_items "${_item}")
        if(TARGET "${_item}")
            get_target_property(_links "${_item}" INTERFACE_LINK_LIBRARIES)
            if(_links)
                list(APPEND _queue ${_links})
            endif()
        endif()
    endwhile()

    set(_allow "^Qt6?::")
    foreach(_item IN LISTS _allowed_items)
        string(REGEX REPLACE "([][+.*()^$?|\\\\])" "\\\\\\1" _escaped "${_item}")
        list(APPEND _allow "^${_escaped}$")
    endforeach()

    phosphor_link_firewall(settings-host
        TARGETS ${arg_TARGETS}
        NO_APP
        ALLOW ${_allow}
        REASON "The settings host builds on phosphor-libs and Qt only, so that the \
modules it loads find nothing of an app in it (settings/host/cmake/SettingsHostFirewall.cmake). An app gives \
the host what is its own at run time."
    )
endfunction()
