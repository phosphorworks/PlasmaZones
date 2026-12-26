# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The tests of plasmazones_core.

include(${PLASMAZONES_TEST_SUPPORT_DIR}/cmake/PlasmaZonesTestSupport.cmake)
plasmazones_test_directory()

# kwinrc reader and writer for KWin's PerOutputVirtualDesktops flag
# (common/kwinperoutputdesktops.cpp, in plasmazones_core). The KConfig link is
# plasmazones_core's own; the test writes kwinrc as plain text.
p_add_test(test_kwin_per_output_desktops test_kwin_per_output_desktops.cpp)

# ═══════════════════════════════════════════════════════════════════════════════
# core/ - Support Report Tests (redaction, generation)
# ═══════════════════════════════════════════════════════════════════════════════
p_add_test(test_support_report test_support_report.cpp)

#   test_modifier_utils: the DragModifier <-> Qt bitmask bridge, which the
#   trigger editor round-trips every captured chord through.
add_executable(test_modifier_utils test_modifier_utils.cpp)
target_link_libraries(test_modifier_utils PRIVATE Qt6::Test plasmazones_core)
add_test(NAME test_modifier_utils COMMAND test_modifier_utils)

# ─── ABOVE THIS LINE: ADD NEW TESTS ───
# The isolation reads the TESTS of this folder, so a test registered below it
# runs on the user's session bus and in the user's XDG folders. The root
# CMakeLists.txt stops the configure when that happens.
phosphor_apply_directory_test_isolation()
plasmazones_finish_test_directory()
