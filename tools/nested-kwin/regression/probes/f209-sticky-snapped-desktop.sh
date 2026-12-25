#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f209-sticky-snapped-desktop: a window on all desktops leaves its tile on a desktop that snaps,
# and has it again on the desktop that tiles. Runner: 1 output, no flags.
# Staging: desktop 1 tiles (PZ_F209_MODE=scroll: scrolls), and desktop 2 snaps (COLS3). s1 is on
#   all desktops and the only window, so the engine keeps the screen on desktop 1. With
#   PZ_F209_MORE=1 desktop 1 also has t1, and the engine does not do that.
# Asserts, two times: s1 has its free size on desktop 2, and its tile on desktop 1.
# A FAIL means: the engine kept its screen on desktop 1 although desktop 2 has another mode. With
#   PZ_F209_MORE=1 it means that the switch itself does not release or place s1.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
gsetting_ok snapAssistEnabled '<false>'
gsetting_ok autotileEnabled '<true>'
gsetting_ok scrollingEnabled '<true>'
newdesk 1 D2
case "${PZ_F209_MODE:-tile}" in
tile) assignd Virtual-0 1 "autotile:bsp" ;;
scroll) assignd Virtual-0 1 "scrolling:" ;;
*) stage_fail "unknown PZ_F209_MODE $PZ_F209_MODE" ;;
esac
assignd Virtual-0 2 "$COLS3"
sleep 1.5
desk 2
open s1 420 320
FREE=$(size "$(geo s1)")
on s1 'w[i].onAllDesktops = true;'
sleep 1
[ "$(wprop s1 'w.onAllDesktops')" = true ] || stage_fail "s1 is not on all desktops"
desk 1
[ "${PZ_F209_MORE:-0}" = 0 ] || open t1 420 320
sleep 1.5
TILE=$(rect "$(geo s1)")
[ "$(size "$(geo s1)")" != "$FREE" ] || stage_fail "desktop 1 does not place s1 ($TILE)"
for run in 1 2; do
    desk 2
    sleep 1.5
    check "s1 has its free size on desktop 2, run $run" "$(size "$(geo s1)")" = "$FREE"
    desk 1
    sleep 1.5
    check "s1 has its place on desktop 1, run $run" "$(rect "$(geo s1)")" = "$TILE"
done
finish
