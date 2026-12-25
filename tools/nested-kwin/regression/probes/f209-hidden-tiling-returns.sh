#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f209-hidden-tiling-returns: tiling or scrolling that is turned off and on while its desktop is out
# of view takes the windows of that desktop again. Runner: 1 output or 2, no flags.
# PZ_F209_HIDDEN picks the mode of desktop 2 of Virtual-0: tile (the default) or scroll. The other
# mode is in view: on desktop 1 of the same output, or with 2 outputs on Virtual-1, while desktop 1
# of Virtual-0 snaps. With PZ_F209_SHOWN=snap the desktop in view snaps, so no desktop tiles while
# the setting is off. With PZ_F209_BY=assign the setting stays on, and desktop 2 gets COLS3 and then
# its mode again.
# Staging: Snap Assist off. Desktop 2 of Virtual-0 is COLS3 with t1 in zone 3 and t2 free, and then
#   gets its mode. That mode goes off and on in view, which gives the places of t1
#   and t2 while it is off. Desktop 1 is shown, and the mode in view has a and b.
#   Run 1: the hidden mode goes off and on, then desktop 2 is shown.
#   Run 2: desktop 1, the mode goes off, desktop 2 is shown, the mode goes on.
# Asserts: after run 1, and at the end of run 2, the engine has both windows at their tile rects.
#   While the mode is off, both are at the places that they get in view. a and b stay where they
#   were.
# A FAIL means: the effect kept the windows as announced after the engine released them, so no
#   engine got them again, or the desktop switch moved them away from the place the daemon gave them.
#   A window in its tile with another size kept the column that an earlier strip offered.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
case "${PZ_F209_HIDDEN:-tile}" in
tile) HIDDEN="autotile:bsp" SHOWN="scrolling:" KEY=autotileEnabled ;;
scroll) HIDDEN="scrolling:" SHOWN="autotile:bsp" KEY=scrollingEnabled ;;
*) stage_fail "unknown PZ_F209_HIDDEN $PZ_F209_HIDDEN" ;;
esac
# A snapping desktop holds a and b as free windows, so only their rects tell a change.
[ "${PZ_F209_SHOWN:-}" != snap ] || SHOWN="$COLS3"
BY="${PZ_F209_BY:-setting}"
# mode off|on: end or start the mode of desktop 2
mode() {
    case "$BY $1" in
    "setting off") gsetting_ok $KEY '<false>' ;;
    "setting on") gsetting_ok $KEY '<true>' ;;
    "assign off") assignd Virtual-0 2 "$COLS3" ;;
    "assign on") assignd Virtual-0 2 "$HIDDEN" ;;
    *) stage_fail "unknown PZ_F209_BY $BY" ;;
    esac
}
members() { if [ "$1" = "$COLS3" ]; then echo "a b"; elif [ "$1" = "scrolling:" ]; then striporder "$2"; else tileorder "$2"; fi; }
VIEW=Virtual-0
[ "$(echo "$SCR" | wc -w)" -ge 2 ] && VIEW=Virtual-1
on_exit 'setting $KEY true'
gsetting_ok snapAssistEnabled '<false>'
gsetting_ok autotileEnabled '<true>'
gsetting_ok scrollingEnabled '<true>'
newdesk 1 D2
if [ "$VIEW" = Virtual-1 ]; then
    assign Virtual-1 "$SHOWN"
    assignd Virtual-0 1 "$COLS3"
else
    assignd Virtual-0 1 "$SHOWN"
fi
assignd Virtual-0 2 "$COLS3"
sleep 1.5
desk 2
for c in t1 t2; do
    open "$c" 420 320
    [ "$(outof "$(geo $c)")" = Virtual-0 ] || sendto $c Virtual-0 || stage_fail "$c is not on Virtual-0"
done
ids
T1="org.pz.plain|$(uuid t1)"
[ -n "$(uuid t1)" ] && [ -n "$(uuid t2)" ] || stage_fail "t1 or t2 never mapped"
PZ org.phosphor_works.Placement.Control.snapWindowToZone "$T1" 3 Virtual-0 >/dev/null
sleep 2
rects() { echo "$(rect "$(geo "$1")"), $(rect "$(geo "$2")")"; }
FREE2=$(rect "$(geo t2)")
case "$(zoneof "$T1")" in "{"*) ;; *) stage_fail "t1 did not snap" ;; esac
assignd Virtual-0 2 "$HIDDEN"
sleep 2
TILED=$(rects t1 t2)
MEMBERS=$(members "$HIDDEN" Virtual-0)
echo "t2 free $FREE2, both tiled $TILED, members $MEMBERS"
for c in t1 t2; do
    echo "$MEMBERS" | grep -qw "$c" || stage_fail "the engine does not hold $c ($MEMBERS)"
done
mode off
sleep 2
OFF=$(rects t1 t2)
echo "places while the mode is off: $OFF"
case "$OFF" in *"0 0 0 0"*) stage_fail "a window could not be read ($OFF)" ;; esac
case "$(zoneof "$T1")" in "{"*) ;; *) stage_fail "t1 is in no zone while the mode is off" ;; esac
[ "${OFF#*, }" = "$FREE2" ] || stage_fail "t2 did not go back to its free position in view"
[ "${OFF%, *}" != "${TILED%, *}" ] && [ "$FREE2" != "${TILED#*, }" ] || stage_fail "tiling moved too little"
mode on
sleep 2
[ "$(members "$HIDDEN" Virtual-0), $(rects t1 t2)" = "$MEMBERS, $TILED" ] \
    || stage_fail "the mode off and on in view did not tile the same way"
desk 1
for c in a b; do
    open "$c"
    [ "$(outof "$(geo $c)")" = "$VIEW" ] || sendto "$c" "$VIEW" || stage_fail "$c is not on $VIEW"
done
sleep 1
ids
INVIEW="$(members "$SHOWN" "$VIEW"): $(rects a b)"
case "$INVIEW" in *"0 0 0 0"*) stage_fail "a window could not be read ($INVIEW)" ;; esac
for c in a b; do
    echo "${INVIEW%%:*}" | grep -qw "$c" || stage_fail "$c is not in the layout in view ($INVIEW)"
done

echo "== run 1: the mode off and on, desktop 1 in view"
mode off
sleep 2
mode on
sleep 2
desk 2
sleep 1.5
check "the engine has both windows, in their order" "$(members "$HIDDEN" Virtual-0)" = "$MEMBERS"
check "both windows are at their tiles" "$(rects t1 t2)" = "$TILED"

echo "== run 2: the mode off with desktop 1 in view, on with desktop 2 in view"
desk 1
check "the layout in view after run 1" "$(members "$SHOWN" "$VIEW"): $(rects a b)" = "$INVIEW"
mode off
sleep 2
desk 2
sleep 1.5
check "t1 is in a zone while the mode is off" "$(zoneof "$T1")" '~' '^\{'
check "both windows are at their places without tiling" "$(rects t1 t2)" = "$OFF"
mode on
sleep 2
check "the engine has both windows again" "$(members "$HIDDEN" Virtual-0)" = "$MEMBERS"
check "both windows are at their tiles again" "$(rects t1 t2)" = "$TILED"
desk 1
check "the layout in view after run 2" "$(members "$SHOWN" "$VIEW"): $(rects a b)" = "$INVIEW"
finish
