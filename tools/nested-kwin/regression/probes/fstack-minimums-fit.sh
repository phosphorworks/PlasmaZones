#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fstack-minimums-fit: a window dropped on the middle of a scrolling column whose stack cannot hold
# the minimum heights of both windows opens a column of its own and stays on the screen.
# Runner: 1 output, flags FS.
# Staging: Virtual-0 scrolling. m1 and m2 are Qt windows (minsize_qt.py) with a minimum height of
#   520, so each fits the 900 px output alone and the two cannot fit one column together. They open
#   as two columns. m2 is Meta-dragged with Alt (the scrolling insert trigger) to the middle of m1
#   along the strip, three quarters down m1, which is the slot under m1, and dropped there.
# Asserts: m1 and m2 are not in one column after the drop, and m2's frame is inside the output.
# A FAIL means: the drop stacked m2 under m1, the relayout laid m2 out below the work area and the
#   engine parked it off the screen, the M/S report where a split column lost one of its windows.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
assign Virtual-0 "scrolling:"
sleep 2
qtclient minsize_qt.py m1 600 560 300 520
qtclient minsize_qt.py m2 600 560 300 520
sleep 2
ids
M2=$(uuid m2)
[ -n "$(uuid m1)" ] && [ -n "$M2" ] || stage_fail "m1 or m2 never mapped"
ORDER0=$(striporder Virtual-0)
echo "before the drag: $ORDER0 | m1 $(geo m1) | m2 $(geo m2)"
[ "$(instrip m1)" = yes ] && [ "$(instrip m2)" = yes ] || stage_fail "m1 and m2 are not both in the strip ($ORDER0)"
echo "$ORDER0" | grep -qE 'm1\+m2|m2\+m1' && stage_fail "m1 and m2 already share a column ($ORDER0)"
G1=$(geo m1)
read -r X Y W H _ <<< "$G1"
[ -n "$X" ] || stage_fail "no frame for m1"
DX=$((${X%.*} + ${W%.*} / 2))
DY=$((${Y%.*} + ${H%.*} * 3 / 4))
dmark
altdrag m2 "$DX" "$DY"
sleep 1
ORDER1=$(striporder Virtual-0)
G2=$(geo m2)
echo "after the drop: $ORDER1 | m1 $(geo m1) | m2 $G2"
dlog "beginDrag: [^ ]*$M2.*|endDrag: [^ ]*$M2.*" | sed 's/^/    /'
read -r OX OY OW OH <<< "$(scr Virtual-0)"
read -r _ Y2 _ H2 _ <<< "$G2"
# The fixed result looks like the staged start (m2 in a column of its own),
# so the drag itself is checked: a drag that never ran would pass the rest.
END=$(dlog "endDrag: [^ ]*$M2.*cancelled=.*" | tail -1)
check "the daemon ended a drag of m2" "$END" '~' 'cancelled= false'
check "the insert trigger was held during the drag" \
    "$(dlog "drag-insert tick: [^ ]*$M2.*" | grep -c 'effectiveHeld= true')" -ge 1
check "m2 is in the strip after the drop" "$(instrip m2)" = yes
check "m1 and m2 do not share a column" "$(yesno "! echo '$ORDER1' | grep -qE 'm1\+m2|m2\+m1'")" = yes
check "m2 starts on the output" "$(yesno "[ ${Y2%.*} -ge $OY ]")" = yes
check "m2 ends on the output" "$(yesno "[ $((${Y2%.*} + ${H2%.*})) -le $((OY + OH)) ]")" = yes
finish
