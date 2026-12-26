#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f138-session-layout-switch: with "Layout switches: This session only", a layout switch from a
# shortcut applies but is not saved, and a daemon restart brings the saved layout back. In
# Remember mode the same switch is saved. The number is workspace#138. Runner: 1 output, no flags.
# Staging: Virtual-0 assigned COLS3 directly (a saved assignment). Session mode on through
#   Settings.setSetting sessionOnlyLayoutSwitches.
# Asserts: next_layout moves Virtual-0 off COLS3; after drestart Virtual-0 is on COLS3 again.
#   Then, with the setting off, next_layout moves Virtual-0 to a layout that stays after drestart.
# A FAIL means: the session switch was saved as an assignment (or the Remember switch was not).
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
layout_of() { layoutof Virtual-0 | tr -d ' \n'; }
assign Virtual-0 "$COLS3"
sleep 1.5
[ "$(layout_of)" = "$COLS3" ] || stage_fail "Virtual-0 is not on COLS3 ($(layout_of))"

echo "== This session only"
setting sessionOnlyLayoutSwitches true
sleep 1
shortcut next_layout
sleep 2
S1=$(layout_of)
echo "  after next_layout: $S1"
[ -n "$S1" ] && [ "$S1" != "$COLS3" ] || stage_fail "next_layout did not switch Virtual-0 ($S1)"
drestart
sleep 2
echo "  after restart: $(layout_of)"
check "session switch is not saved" "$(layout_of)" = "$COLS3"

echo "== Remember"
setting sessionOnlyLayoutSwitches false
sleep 1
shortcut next_layout
sleep 2
R1=$(layout_of)
echo "  after next_layout: $R1"
[ -n "$R1" ] && [ "$R1" != "$COLS3" ] || stage_fail "next_layout did not switch Virtual-0 ($R1)"
drestart
sleep 2
echo "  after restart: $(layout_of)"
check "remembered switch is saved" "$(layout_of)" = "$R1"
finish
