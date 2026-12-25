#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f209-sticky-third-desktop: a window on all desktops has a place on each desktop that tiles or
# scrolls, also when another mode had it first. Runner: 1 output, no flags.
# Staging: desktops 1 and 3 tile, desktop 2 scrolls. Desktop 2 has t2, and desktop 1 has t1, t3 and t4.
#   Four tiles have half the height of a column, so s1 has another size in the strip.
#   Run 1: s1 opens on desktop 1 and goes to all desktops. Desktop 2 is shown.
#   Run 2: desktop 1 is shown, scrolling goes off and on, then desktop 3 and desktop 2 are shown.
# Asserts: after each run the strip has t2 and s1, and s1 is not at its tile position of desktop 1.
#   Desktop 1 still tiles t1, t3, t4 and s1, at the places that they had. Desktop 3 tiles s1.
# A FAIL means: the engine of the first desktop holds s1, and no announce comes for a second engine,
#   so s1 lies over the strip at its tile position.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
on_exit 'setting scrollingEnabled true'
gsetting_ok snapAssistEnabled '<false>'
gsetting_ok autotileEnabled '<true>'
gsetting_ok scrollingEnabled '<true>'
newdesk 1 D2
newdesk 2 D3
case "$(curdesk)" in *"of 3") ;; *) stage_fail "the session does not have three desktops" ;; esac
assignd Virtual-0 1 "autotile:bsp"
assignd Virtual-0 2 "scrolling:"
assignd Virtual-0 3 "autotile:bsp"
sleep 1.5
has() { if echo "$2" | tr ' |+' '\n\n\n' | grep -qxF "$1"; then echo yes; else echo no; fi; }
rects() { echo "$(rect "$(geo t1)"), $(rect "$(geo t3)"), $(rect "$(geo t4)"), $(rect "$(geo s1)")"; }
desk 2
open t2 420 320
desk 1
open t1 420 320
open t3 420 320
open t4 420 320
open s1 420 320
on s1 'w[i].onAllDesktops = true;'
sleep 1.5
ids
[ "$(wprop s1 'w.onAllDesktops')" = true ] || stage_fail "s1 is not on all desktops"
for c in t1 t3 t4 s1; do
    [ "$(has $c "$(tileorder Virtual-0)")" = yes ] || stage_fail "desktop 1 does not tile $c"
done
TILED=$(rects)
TILES=$(tileorder Virtual-0)
S1=$(rect "$(geo s1)")
case "$TILED" in *"0 0 0 0"*) stage_fail "a window could not be read" ;; esac
not_tile() {
    local r
    r=$(rect "$(geo s1)")
    case "$r" in "0 0 0 0") echo "not readable" ;; "$S1") echo "at $S1" ;; *) echo moved ;; esac
}

echo "== run 1: s1 comes from a tiling desktop"
desk 2
sleep 1.5
check "the strip has t2" "$(has t2 "$(striporder Virtual-0)")" = yes
check "the strip has s1" "$(has s1 "$(striporder Virtual-0)")" = yes
check "s1 is not at its tile position" "$(not_tile)" = moved
desk 1
sleep 1.5
check "desktop 1 has its tiles" "$(tileorder Virtual-0)" = "$TILES"
check "the tiles of desktop 1 stay" "$(rects)" = "$TILED"

echo "== run 2: scrolling goes off and on, and desktop 3 is shown before desktop 2"
gsetting_ok scrollingEnabled '<false>'
sleep 2
gsetting_ok scrollingEnabled '<true>'
sleep 2
desk 3
sleep 1.5
check "desktop 3 tiles s1" "$(tileorder Virtual-0)" = s1
desk 2
sleep 1.5
check "the strip has t2 again" "$(has t2 "$(striporder Virtual-0)")" = yes
check "the strip has s1 again" "$(has s1 "$(striporder Virtual-0)")" = yes
check "s1 is not at its tile position after run 2" "$(not_tile)" = moved
desk 1
sleep 1.5
check "desktop 1 has its tiles after run 2" "$(tileorder Virtual-0)" = "$TILES"
check "the tiles of desktop 1 stay after run 2" "$(rects)" = "$TILED"
finish
