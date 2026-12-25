#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f209-hidden-mode-change: a desktop out of view that goes from tiling to scrolling, or back, gives
# its windows to the new mode. Runner: 1 output, no flags.
# PZ_F209_HIDDEN picks the first mode of desktop 2: tile (the default) or scroll. The other one
# follows. PZ_F209_SHOWN picks the mode of desktop 1: snap (the default), tile or scroll.
# Staging: desktop 2 has t1, t2 and t3. Both modes run in view, which gives the places of the windows in
#   each one. Desktop 1 is shown, desktop 2 gets the other mode, and desktop 2 is shown. Then the
#   first mode comes back the same way.
# Asserts: each time, the engine of the new mode has the windows, at the places of that mode.
#   The places are the proof for tiling. The order of its tiles comes from the last batch of the
#   screen, which can be that of the strip.
# A FAIL means: the effect counts the windows as announced, because the engine of the old mode still
#   holds them, so the new one never gets them.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
mode_of() { case "$1" in tile) echo "autotile:bsp" ;; scroll) echo "scrolling:" ;; snap) echo "$COLS3" ;; *) stage_fail "unknown mode $1" ;; esac; }
FIRST="${PZ_F209_HIDDEN:-tile}"
case "$FIRST" in
tile) SECOND=scroll ;;
scroll) SECOND=tile ;;
*) stage_fail "unknown PZ_F209_HIDDEN $FIRST" ;;
esac
SHOWN="${PZ_F209_SHOWN:-snap}"
case "$SHOWN" in snap | tile | scroll) ;; *) stage_fail "unknown PZ_F209_SHOWN $SHOWN" ;; esac
members() { if [ "$1" = scroll ]; then striporder Virtual-0; else tileorder Virtual-0; fi; }
holds() { for c in t1 t2 t3; do members "$1" | tr ' |+' '\n\n\n' | grep -qxF "$c" || { echo no; return; }; done; echo yes; }
rects() { echo "$(rect "$(geo t1)"), $(rect "$(geo t2)"), $(rect "$(geo t3)")"; }
gsetting_ok snapAssistEnabled '<false>'
gsetting_ok autotileEnabled '<true>'
gsetting_ok scrollingEnabled '<true>'
newdesk 1 D2
assignd Virtual-0 1 "$(mode_of "$SHOWN")"
assignd Virtual-0 2 "$(mode_of "$FIRST")"
sleep 1.5
desk 2
open t1 420 320
open t2 420 320
open t3 420 320
sleep 1
ids
assignd Virtual-0 2 "$(mode_of "$SECOND")"
sleep 2
[ "$(holds "$SECOND")" = yes ] || stage_fail "$SECOND in view does not hold the windows ($(members "$SECOND"))"
AT_SECOND=$(rects)
assignd Virtual-0 2 "$(mode_of "$FIRST")"
sleep 2
[ "$(holds "$FIRST")" = yes ] || stage_fail "$FIRST in view does not hold the windows ($(members "$FIRST"))"
AT_FIRST=$(rects)
echo "$FIRST: $AT_FIRST; $SECOND: $AT_SECOND"
case "$AT_FIRST$AT_SECOND" in *"0 0 0 0"*) stage_fail "a window could not be read" ;; esac
# The windows open 420 wide, and no tile or column has that width.
if echo "$AT_FIRST, $AT_SECOND" | tr ',' '\n' | awk '$3 == 420 { f = 1 } END { exit !f }'; then
    stage_fail "a window is at its free position"
fi
[ "$AT_FIRST" != "$AT_SECOND" ] || stage_fail "both modes put the windows at the same places"

for m in "$SECOND" "$FIRST"; do
    echo "== desktop 2 gets $m out of view"
    desk 1
    assignd Virtual-0 2 "$(mode_of "$m")"
    sleep 2
    desk 2
    sleep 1.5
    check "$m has the windows" "$(holds "$m")" = yes
    if [ "$m" = "$FIRST" ]; then WANT=$AT_FIRST; else WANT=$AT_SECOND; fi
    check "the windows are at the places of $m" "$(rects)" = "$WANT"
done
finish
