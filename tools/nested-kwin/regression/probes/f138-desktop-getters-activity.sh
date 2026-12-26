#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f138-desktop-getters-activity: the per-desktop D-Bus getters (getModeForScreenDesktop,
# getLayoutForScreenDesktop) see a change that the mode toggle writes on the current activity,
# saved or for the session only. The number is workspace#138. Runner: 1 output, no flags.
# Staging: Virtual-0 assigned COLS3 directly. The nested session runs in an activity, so the mode
#   toggle writes the tuple (screen, desktop 1, activity).
# Asserts: after toggle_autotile in Remember mode, getModeForScreenDesktop Virtual-0 1 is 1
#   (autotile) and getLayoutForScreenDesktop Virtual-0 1 is the autotile id that getLayoutForScreen
#   reports. The same holds after a second toggle back and a third one with "This session only".
# A FAIL means: the getters read the empty activity and report the mode of the saved base
#   assignment (0, snapping) instead.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
layout_of() { layoutof Virtual-0 | tr -d ' \n'; }
assign Virtual-0 "$COLS3"
sleep 1.5
[ "$(layout_of)" = "$COLS3" ] || stage_fail "Virtual-0 is not on COLS3 ($(layout_of))"
echo "current activity: '$(pzctl desktops activities --field current 2>/dev/null | tr -d ' \n')'"

echo "== Remember"
shortcut toggle_autotile
sleep 2
L1=$(layout_of)
echo "  getLayoutForScreen: $L1"
case "$L1" in autotile:*) ;; *) stage_fail "toggle_autotile did not put Virtual-0 on autotile ($L1)" ;; esac
check "getModeForScreenDesktop after the saved toggle" "$(modeof Virtual-0 1)" = 1
check "getLayoutForScreenDesktop after the saved toggle" "$(layoutof Virtual-0 1 | tr -d ' \n')" = "$L1"

echo "== This session only"
# Back to snapping with a saved toggle (scrolling may sit between the two in the cycle).
for _ in 1 2; do
    [ "$(layout_of)" = "$COLS3" ] && break
    shortcut toggle_autotile
    sleep 2
done
[ "$(layout_of)" = "$COLS3" ] || stage_fail "Virtual-0 did not come back to COLS3 ($(layout_of))"
setting sessionOnlyLayoutSwitches true
sleep 1
shortcut toggle_autotile
sleep 2
S1=$(layout_of)
echo "  getLayoutForScreen: $S1"
case "$S1" in autotile:*) ;; *) stage_fail "toggle_autotile did not put Virtual-0 on autotile ($S1)" ;; esac
check "getModeForScreenDesktop after the session toggle" "$(modeof Virtual-0 1)" = 1
check "getLayoutForScreenDesktop after the session toggle" "$(layoutof Virtual-0 1 | tr -d ' \n')" = "$S1"
finish
