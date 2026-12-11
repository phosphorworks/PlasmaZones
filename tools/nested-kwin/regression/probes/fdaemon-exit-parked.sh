#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fdaemon-exit-parked: when the daemon exits, a parked strip column comes back on the output at its
# free frame, and no column is left at the park or at the bottom edge of the output.
# Runner: 1 output, S (1600x900).
# Staging: Virtual-0 scrolls. q1 opens at 300,100 and q2..q5 open after it, 900 px wide, so
#   several columns are parked. The strip applies them in Cascade, the default sequence
#   mode. The daemon gets SIGTERM (dkill).
# Asserts: after the exit, every window lies wholly inside the output. q1 had a free frame before
#   the strip took it, and it is back at that frame. After a restart of the daemon, the strip parks
#   again as many columns as it parked before the exit.
# A FAIL means: the effect kept the parked columns at the park after the daemon left. KWin then
#   moves such a window up to the bottom edge of the output, where it sits half hidden. Or: the
#   bring-up announce of the new daemon voided the batch that parks the columns again, and nothing
#   asked for that batch again.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
H=$(scr Virtual-0 | awk '{ print $2 + $4 }')
W=$(scr Virtual-0 | awk '{ print $1 + $3 }')
open q1 900 500
sleep 1
moveto q1 300 100
sleep 1
F1=$(rect "$(geo q1)")
echo "q1 free frame $F1"
assign Virtual-0 "scrolling:"
sleep 2
for c in q2 q3 q4 q5; do
    open "$c" 900 500
    sleep 0.8
done
sleep 3
ids
[ -n "$(uuid q5)" ] || stage_fail "q5 never mapped"
echo "strip $(striporder Virtual-0)"
PARKED=""
for c in q1 q2 q3 q4 q5; do
    g=$(geo "$c")
    echo "  $c $g"
    [ "$(rect "$g" | awk '{ print $2 }')" -ge "$H" ] && PARKED="$PARKED $c"
done
echo "parked:${PARKED:- none}"
[ -n "$PARKED" ] || stage_fail "no column is parked"
case " $PARKED " in *" q1 "*) ;; *)
    # Park q1: focus the last column, so the strip scrolls q1 out of view.
    activate q5 2
    g=$(geo q1)
    [ "$(rect "$g" | awk '{ print $2 }')" -ge "$H" ] || stage_fail "q1 is not parked ($g)"
    PARKED=""
    for c in q1 q2 q3 q4 q5; do
        [ "$(rect "$(geo "$c")" | awk '{ print $2 }')" -ge "$H" ] && PARKED="$PARKED $c"
    done
    echo "parked after the focus move:$PARKED"
    ;;
esac
echo "== daemon exits"
dkill
sleep 3
ONOUT=""
for c in q1 q2 q3 q4 q5; do
    g=$(geo "$c")
    [ -n "$g" ] || stage_fail "$c is gone after the daemon exit"
    r=$(rect "$g")
    echo "  $c $g"
    inside=$(echo "$r" | awk -v w="$W" -v h="$H" '{ print ($1 >= 0 && $2 >= 0 && $1 + $3 <= w && $2 + $4 <= h) ? "yes" : "no" }')
    [ "$inside" = yes ] && ONOUT="$ONOUT $c"
    check "$c lies wholly inside the output" "$inside" = yes
done
check "q1 is back at its free frame" "$(rect "$(geo q1)")" = "$F1"
echo "== daemon starts again"
MON="$NEST/fdaemon-monitor.log"
mon_start "$MON" "type='signal',interface='org.phosphor_works.Placement.Tiling',member='windowsTileRequested'"
drestart
sleep 4
echo "strip $(striporder Virtual-0)"
# Count only the columns that the exit put on the output, so that a pass means that they came
# back and then parked again.
P2=0
for c in $ONOUT; do
    g=$(geo "$c")
    echo "  $c $g"
    [ "$(rect "$g" | awk '{ print $2 }')" -ge "$H" ] && P2=$((P2 + 1))
done
note "batches after the restart: $(grep -c windowsTileRequested "$MON")"
check "the strip parks again every column that it parked before the exit" "$P2" = "$(echo $PARKED | wc -w)"
finish
