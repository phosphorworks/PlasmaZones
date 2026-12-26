#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f138-session-mode-toggle: with "Layout switches: This session only", the mode toggle
# (toggle_autotile, Meta+Shift+T) applies but is not saved, and a daemon restart brings the saved
# mode back. In Remember mode the same toggle is saved. The number is workspace#138.
# Runner: 1 output, no flags.
# Staging: Virtual-0 assigned COLS3 directly (a saved snapping assignment). Session mode on
#   through Settings.setSetting sessionOnlyLayoutSwitches.
# Asserts: toggle_autotile moves Virtual-0 off COLS3 (to its autotile id); after drestart it is on
#   COLS3 again. Then, with the setting off, the toggle stays after drestart.
# A FAIL means: the session toggle was saved as an assignment (or the Remember toggle was not).
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
# getLayoutForScreen resolves under the current desktop and activity, which the toggle writes. The
# desktop-only mode getter reads the empty activity and so does not see the toggle.
layout_of() { layoutof Virtual-0 | tr -d ' \n'; }
assign Virtual-0 "$COLS3"
sleep 1.5
[ "$(layout_of)" = "$COLS3" ] || stage_fail "Virtual-0 is not on COLS3 ($(layout_of))"

echo "== This session only"
setting sessionOnlyLayoutSwitches true
sleep 1
shortcut toggle_autotile
sleep 2
S1=$(layout_of)
echo "  after the toggle: $S1"
[ -n "$S1" ] && [ "$S1" != "$COLS3" ] || stage_fail "toggle_autotile did not change Virtual-0 ($S1)"
drestart
sleep 2
echo "  after restart: $(layout_of)"
check "session toggle is not saved" "$(layout_of)" = "$COLS3"

echo "== Remember"
setting sessionOnlyLayoutSwitches false
sleep 1
shortcut toggle_autotile
sleep 2
R1=$(layout_of)
echo "  after the toggle: $R1"
[ -n "$R1" ] && [ "$R1" != "$COLS3" ] || stage_fail "toggle_autotile did not change Virtual-0 ($R1)"
drestart
sleep 2
echo "  after restart: $(layout_of)"
check "remembered toggle is saved" "$(layout_of)" = "$R1"
finish
