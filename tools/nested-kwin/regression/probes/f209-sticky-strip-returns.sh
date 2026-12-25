#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f209-sticky-strip-returns: scrolling that goes off and on while another desktop is in view takes a
# window on all desktops again. Runner: 1 output or 2, no flags.
# Staging: desktop 1 snaps (COLS3), or tiles with PZ_F209_SHOWN=tile. Desktop 2 scrolls and has t1
#   and s1. s1 is on all desktops. Desktop 1 is shown, scrolling goes off, s1 gets a smaller size,
#   scrolling goes on, and desktop 2 is shown.
#   PZ_F209_OTHER_SWITCH=1 (2 outputs, desktops per output) first shows desktop 2 on Virtual-1 only.
# Asserts: the strip of desktop 2 has t1 and s1, and s1 has the size that it had there. The
#   switch on Virtual-1 moves neither t2, which tiles on desktop 1, nor s1.
# A FAIL means: s1 is in view on desktop 1, so the effect did not take the release for it, and it
#   counts as announced while no engine holds it. A wrong size means that the effect kept the column
#   that the earlier strip offered.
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
OTHER="${PZ_F209_OTHER_SWITCH:-0}"
if [ "$OTHER" = 1 ]; then
    need_outputs 2
    per_output_desktops
fi
# show OUTPUT N: show desktop N on OUTPUT (without desktops per output, on every output)
show() {
    if [ "$OTHER" = 1 ]; then
        js "var o = null; for (var i = 0; i < workspace.screens.length; i++) { if (workspace.screens[i].name === \"$1\") { o = workspace.screens[i]; } } workspace.setCurrentDesktopForScreen(workspace.desktops[$(($2 - 1))], o);"
        sleep 2
    else
        desk "$2"
    fi
}
case "${PZ_F209_SHOWN:-snap}" in
snap) assignd Virtual-0 1 "$COLS3" ;;
tile) assignd Virtual-0 1 "autotile:bsp" ;;
*) stage_fail "unknown PZ_F209_SHOWN $PZ_F209_SHOWN" ;;
esac
assignd Virtual-0 2 "scrolling:"
sleep 1.5
show Virtual-0 2
for c in t1 s1; do
    open $c 420 320
    [ "$(outof "$(geo $c)")" = Virtual-0 ] || sendto $c Virtual-0 || stage_fail "$c is not on Virtual-0"
done
on s1 'w[i].onAllDesktops = true;'
sleep 1.5
ids
[ "$(wprop s1 'w.onAllDesktops')" = true ] || stage_fail "s1 is not on all desktops"
has() { if echo "$(striporder Virtual-0)" | grep -qw "$1"; then echo yes; else echo no; fi; }
for c in t1 s1; do
    [ "$(has $c)" = yes ] || stage_fail "the strip does not hold $c ($(striporder Virtual-0))"
done
SIZE=$(size "$(geo s1)")
show Virtual-0 1
if [ "$OTHER" = 1 ]; then
    open t2 420 320
    [ "$(outof "$(geo t2)")" = Virtual-0 ] || sendto t2 Virtual-0 || stage_fail "t2 is not on Virtual-0"
fi
gsetting_ok scrollingEnabled '<false>'
sleep 2
on s1 "w[i].frameGeometry = {x: 100, y: 100, width: 300, height: 260};"
sleep 1
[ "$(size "$(geo s1)")" != "$SIZE" ] || stage_fail "s1 kept its size $SIZE"
gsetting_ok scrollingEnabled '<true>'
sleep 2
if [ "$OTHER" = 1 ]; then
    BEFORE="$(rect "$(geo t2)"), $(rect "$(geo s1)")"
    show Virtual-1 2
    check "the switch on Virtual-1 moves no window" "$(rect "$(geo t2)"), $(rect "$(geo s1)")" = "$BEFORE"
fi
show Virtual-0 2
sleep 1.5
check "the strip has t1 again" "$(has t1)" = yes
check "the strip has s1 again" "$(has s1)" = yes
check "s1 has the size of its column" "$(size "$(geo s1)")" = "$SIZE"
finish
