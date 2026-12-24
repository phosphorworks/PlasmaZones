# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Unit and subprocess tests for plasmazonesctl.

include(${PLASMAZONES_TEST_SUPPORT_DIR}/cmake/PlasmaZonesTestSupport.cmake)
plasmazones_test_directory()

add_executable(test_plasmazonesctl
    test_plasmazonesctl.cpp
    ${PROJECT_SOURCE_DIR}/ctl/src/socketdiscovery.cpp
)
target_include_directories(test_plasmazonesctl PRIVATE ${PROJECT_SOURCE_DIR}/ctl/src)
target_compile_definitions(test_plasmazonesctl
    PRIVATE
        PLASMAZONESCTL_EXECUTABLE="$<TARGET_FILE:plasmazonesctl>"
        PLASMAZONES_VERSION="${PROJECT_VERSION}"
)
target_link_libraries(test_plasmazonesctl
    PRIVATE
        Qt6::Test
        Qt6::Core
        PhosphorIpc::PhosphorIpcCore
)
add_dependencies(test_plasmazonesctl plasmazonesctl)
add_test(NAME test_plasmazonesctl COMMAND test_plasmazonesctl)

# ─── ABOVE THIS LINE: ADD NEW TESTS ───
# The isolation reads the TESTS of this folder, so a test registered below it
# runs on the user's session bus and in the user's XDG folders. The root
# CMakeLists.txt stops the configure when that happens.
phosphor_apply_directory_test_isolation()
plasmazones_finish_test_directory()
