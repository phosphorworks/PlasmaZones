#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# foverflow-move-autotile: autotile overflow move options (nextScreen, nextDesktop,
# nextScreenThenDesktop) and overflow follow-window behavior (phosphorworks/workspace#133).
# Runner: 2 outputs, flag S.
# Staging: two outputs (OUT0, OUT1) and two desktops, both outputs assigned autotile:bsp with
#   autotileMaxWindows = 2.
# Asserts: nextScreen moves a 3rd window to OUT1 without altering OUT0 tiles under both End and
#   AsMaster insert positions. When both outputs are full, a 5th window floats on OUT0 without
#   bouncing. Closing a window on OUT0 does not pull windows back from OUT1. Lowering
#   autotileMaxWindows from 3 to 2 floats the excess window in place rather than moving it.
#   nextDesktop with overflowFollowWindow false moves to desktop 2 while keeping the view on
#   desktop 1. nextDesktop with overflowFollowWindow true switches to desktop 2 and focuses the
#   moved window. nextScreenThenDesktop falls through to desktop 2 when all outputs on desktop 1
#   are full.
# A FAIL means: an overflow move did not reach the target surface, disturbed source tiles,
#   pulled a moved window back, moved on maxWindows decrease, or failed desktop follow behavior.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
need_outputs 2

gsetting_ok snapAssistEnabled "<false>"
newdesk 1 D2
assign "$OUT0" "autotile:bsp"
assign "$OUT1" "autotile:bsp"
gsetting_ok autotileMaxWindows "<2>"
gsetting_ok autotileOverflowBehavior "<2>"
gsetting_ok autotileOverflowFollowWindow "<false>"
gsetting_ok autotileInsertPosition "<0>"
sleep 2

case "$(curdesk)" in "1 of 2") ;; *) stage_fail "not on desktop 1 of 2 ($(curdesk))" ;; esac

echo "== Probe 1: NextScreen moves 3rd window to $OUT1, leaves $OUT0 untouched"
open w1 300 300
sendto w1 "$OUT0" || stage_fail "w1 not on $OUT0"
open w2 300 300
sendto w2 "$OUT0" || stage_fail "w2 not on $OUT0"
sleep 2
ids
W1=$(uuid w1)
W2=$(uuid w2)
[ -n "$W1" ] && [ -n "$W2" ] || stage_fail "w1 or w2 never mapped"
PAIR0=$(frames w1 w2)
TL0=$(tiles "$OUT0")
echo "  staged $OUT0: $PAIR0 | tiles $TL0"
[[ "$TL0" =~ ^2\  ]] || stage_fail "$OUT0 does not have 2 tiles ($TL0)"

activate w1
sleep 0.5
open w3 300 300
sleep 2.5
ids
W3=$(uuid w3)
[ -n "$W3" ] || stage_fail "w3 never mapped"
ID_W3="org.pz.plain|$W3"
echo "  after w3: w3 $(geo w3) floating=$(floating "$ID_W3") | $OUT0 $(frames w1 w2) | $OUT1 tiles $(tiles "$OUT1")"
check "w3 moved to $OUT1" "$(outof "$(geo w3)")" = "$OUT1"
check "w3 is not floating on $OUT1" "$(floating "$ID_W3")" = false
check "$OUT1 has 1 tile (w3)" "$(tiles "$OUT1")" '~' "^1 .*'${W3: -8}'"
check "$OUT0 w1/w2 frames unchanged" "$(frames w1 w2)" = "$PAIR0"

echo "== Probe 2: NextScreen with InsertPosition=AsMaster leaves $OUT0 untouched"
gsetting_ok autotileInsertPosition "<2>"
activate w1
sleep 0.5
open w4 300 300
sleep 2.5
ids
W4=$(uuid w4)
[ -n "$W4" ] || stage_fail "w4 never mapped"
ID_W4="org.pz.plain|$W4"
echo "  after w4: w4 $(geo w4) floating=$(floating "$ID_W4") | $OUT0 $(frames w1 w2) | $OUT1 tiles $(tiles "$OUT1")"
check "w4 moved to $OUT1 under AsMaster" "$(outof "$(geo w4)")" = "$OUT1"
check "w4 is not floating on $OUT1" "$(floating "$ID_W4")" = false
check "$OUT1 has 2 tiles" "$(tiles "$OUT1")" '~' "^2 "
check "$OUT0 w1/w2 frames unchanged under AsMaster" "$(frames w1 w2)" = "$PAIR0"

echo "== Probe 3: Both outputs full -> 5th window floats on $OUT0 without bouncing"
gsetting_ok autotileInsertPosition "<0>"
activate w1
sleep 0.5
open w5 300 300
sleep 2.5
ids
W5=$(uuid w5)
[ -n "$W5" ] || stage_fail "w5 never mapped"
ID_W5="org.pz.plain|$W5"
echo "  after w5: w5 $(geo w5) floating=$(floating "$ID_W5") | $OUT0 tiles $(tiles "$OUT0") | $OUT1 tiles $(tiles "$OUT1")"
check "w5 stays on $OUT0 when all outputs full" "$(outof "$(geo w5)")" = "$OUT0"
check "w5 floats when all outputs full" "$(floating "$ID_W5")" = true
check "$OUT0 w1/w2 frames unchanged when full" "$(frames w1 w2)" = "$PAIR0"
check "$OUT1 still has 2 tiles" "$(tiles "$OUT1")" '~' "^2 "
ckill w5
sleep 1.5

echo "== Probe 4: Closing w2 on $OUT0 does not pull w3 or w4 back from $OUT1"
ckill w2
sleep 2
echo "  after closing w2: $OUT0 tiles $(tiles "$OUT0") | $OUT1 tiles $(tiles "$OUT1")"
check "$OUT0 has 1 tile after w2 closed" "$(tiles "$OUT0")" '~' "^1 "
check "w3 remains on $OUT1" "$(outof "$(geo w3)")" = "$OUT1"
check "w4 remains on $OUT1" "$(outof "$(geo w4)")" = "$OUT1"
check "$OUT1 still has 2 tiles" "$(tiles "$OUT1")" '~' "^2 "

echo "== Probe 5: Lowering maxWindows floats in place, does not overflow-move"
ckill w4
sleep 1.5
gsetting_ok autotileInsertPosition "<0>"
gsetting_ok autotileMaxWindows "<3>"
sleep 1
activate w1
sleep 0.5
open w6 300 300
sleep 1.5
activate w1
sleep 0.5
open w7 300 300
sleep 2
ids
W7=$(uuid w7)
[ -n "$W7" ] || stage_fail "w7 never mapped"
ID_W7="org.pz.plain|$W7"
TL_THREE=$(tiles "$OUT0")
echo "  before lowering maxWindows: $OUT0 tiles $TL_THREE | $OUT1 tiles $(tiles "$OUT1")"
[[ "$TL_THREE" =~ ^3\  ]] || stage_fail "$OUT0 does not have 3 tiles ($TL_THREE)"

gsetting_ok autotileMaxWindows "<2>"
sleep 2
echo "  after lowering maxWindows=2: w7 $(geo w7) floating=$(floating "$ID_W7") | $OUT0 tiles $(tiles "$OUT0") | $OUT1 tiles $(tiles "$OUT1")"
check "w7 stays on $OUT0 after maxWindows decrease" "$(outof "$(geo w7)")" = "$OUT0"
check "w7 floats in place after maxWindows decrease" "$(floating "$ID_W7")" = true
check "$OUT0 has 2 tiles after maxWindows decrease" "$(tiles "$OUT0")" '~' "^2 "
check "$OUT1 still has 1 tile (no move on cap drop)" "$(tiles "$OUT1")" '~' "^1 "

for c in w1 w3 w6 w7; do
    ckill "$c" || true
done
sleep 2

echo "== Probe 6: NextDesktop with follow=false moves d3 to desktop 2, stays on desktop 1"
gsetting_ok autotileMaxWindows "<2>"
gsetting_ok autotileOverflowBehavior "<3>"
gsetting_ok autotileOverflowFollowWindow "<false>"
sleep 1
open d1 300 300
sendto d1 "$OUT0" || stage_fail "d1 not on $OUT0"
open d2 300 300
sendto d2 "$OUT0" || stage_fail "d2 not on $OUT0"
sleep 2
TL_D12=$(tiles "$OUT0")
[[ "$TL_D12" =~ ^2\  ]] || stage_fail "$OUT0 does not have 2 tiles before d3 ($TL_D12)"
activate d1
sleep 0.5
open d3 300 300
sleep 2.5
ids
D3=$(uuid d3)
[ -n "$D3" ] || stage_fail "d3 never mapped"
ID_D3="org.pz.plain|$D3"
GD3=$(geo d3)
echo "  after d3: d3 $GD3 | curdesk=$(curdesk) | floating=$(floating "$ID_D3")"
check "d3 moved to desktop 2" "$(deskof "$GD3")" = 2
check "d3 stays on $OUT0" "$(outof "$GD3")" = "$OUT0"
check "view stays on desktop 1 when follow=false" "$(curdesk)" = "1 of 2"
check "d3 is not floating" "$(floating "$ID_D3")" = false

echo "== Probe 7: NextDesktop with follow=true switches to desktop 2 and focuses d4"
gsetting_ok autotileOverflowFollowWindow "<true>"
activate d1
sleep 0.5
open d4 300 300
sleep 2.5
ids
D4=$(uuid d4)
[ -n "$D4" ] || stage_fail "d4 never mapped"
ID_D4="org.pz.plain|$D4"
GD4=$(geo d4)
echo "  after d4: d4 $GD4 | curdesk=$(curdesk) | active=$(activecap) | $OUT0 d2 tiles $(tiles "$OUT0")"
check "d4 moved to desktop 2" "$(deskof "$GD4")" = 2
check "view switched to desktop 2 when follow=true" "$(curdesk)" = "2 of 2"
check "d4 is active window when follow=true" "$(activecap)" = d4
check "$OUT0 desktop 2 has 2 tiles (d3 and d4)" "$(tiles "$OUT0")" '~' "^2 "

echo "== Probe 8: NextScreenThenDesktop falls through to desktop 2 when both outputs full on desktop 1"
ckill d4
sleep 1.5
desk 1
sleep 1.5
gsetting_ok autotileOverflowBehavior "<4>"
gsetting_ok autotileOverflowFollowWindow "<false>"
open s1 300 300
sendto s1 "$OUT1" || stage_fail "s1 not on $OUT1"
open s2 300 300
sendto s2 "$OUT1" || stage_fail "s2 not on $OUT1"
sleep 2
TL_S12=$(tiles "$OUT1")
[[ "$TL_S12" =~ ^2\  ]] || stage_fail "$OUT1 does not have 2 tiles before d5 ($TL_S12)"
activate d1
sleep 0.5
open d5 300 300
sleep 2.5
ids
D5=$(uuid d5)
[ -n "$D5" ] || stage_fail "d5 never mapped"
GD5=$(geo d5)
echo "  after d5: d5 $GD5 | curdesk=$(curdesk)"
check "d5 fell through to desktop 2" "$(deskof "$GD5")" = 2
check "d5 stays on $OUT0" "$(outof "$GD5")" = "$OUT0"
check "view stays on desktop 1" "$(curdesk)" = "1 of 2"
desk 2
sleep 1.5
check "$OUT0 desktop 2 has 2 tiles (d3 and d5)" "$(tiles "$OUT0")" '~' "^2 "
finish
