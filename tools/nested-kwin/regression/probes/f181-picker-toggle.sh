#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f181-picker-toggle: the layout picker shortcut toggles the picker (workspace#181). Runner: 1
# output, no flags.
# Staging: Virtual-0 COLS3 and one window. The probe presses the shortcuts with invokeShortcut on
#   the kglobalaccel component of the daemon (the lib's shortcut helper): layout_picker for the
#   picker, and cancel_overlay_during_drag for Escape, which the picker binds while it is open.
#   The daemon gets the same globalShortcutPressed signal as from a key press. Typed keys cannot
#   do it here: run-nested.sh starts KWin with --no-global-shortcuts.
# Asserts: a burst of 10 presses, 100 ms apart, gives 5 opens and 5 closes in strict alternation,
#   starting with an open. Then, one press at a time: a press opens, Escape closes, a press opens
#   again, and a press closes. The daemon is still alive at the end.
# A FAIL means: a second press left the picker open (no "hideLayoutPicker" line), or a press after
#   Escape did not open it again.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
assign Virtual-0 "$COLS3"
sleep 2
open p1
press() { shortcut layout_picker; sleep "${1:-0.6}"; }
escape() { shortcut cancel_overlay_during_drag; sleep 0.6; }
# events: the picker's show and hide lines since dmark, as one letter each (S or H)
events() { dlog "(show|hide)LayoutPicker: screen=" | cut -c1 | tr -d '\n' | tr 'sh' 'SH'; }

dmark
press
[ "$(events)" = S ] || stage_fail "the first press did not open the picker ($(events))"
press
check "first open, then a second press" "$(events)" = SH

echo "== a burst of 10 presses"
dmark
for _ in 1 2 3 4 5 6 7 8 9 10; do
    press 0.1
done
sleep 1.5
check "picker events of the burst" "$(events)" = SHSHSHSHSH

echo "== press, Escape, press, press"
dmark
press
check "after a press" "$(events)" = S
escape
check "after Escape" "$(events)" = SH
press
check "a press after Escape" "$(events)" = SHS
press
check "the next press" "$(events)" = SHSH
finish
