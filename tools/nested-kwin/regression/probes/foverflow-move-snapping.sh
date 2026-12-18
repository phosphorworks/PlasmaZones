#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# foverflow-move-snapping: snapping (zones) mode overflow move options (nextScreen, nextDesktop)
# gated on autoAssignAllLayouts, plus overflow follow-window behavior (phosphorworks/workspace#133).
# Runner: 2 outputs, flag S.
# Staging: two outputs (OUT0, OUT1) and two desktops, both outputs assigned COLS2 (2 zones).
# Asserts: with autoAssignAllLayouts false, a 3rd window stays on OUT0 even when
#   snappingOverflowBehavior is nextScreen. With autoAssignAllLayouts true and nextScreen, a 3rd
#   window moves to OUT1 and snaps into a zone. With nextDesktop and snappingOverflowFollowWindow
#   false, an overflowing window moves to desktop 2 while the view stays on desktop 1. With
#   snappingOverflowFollowWindow true, the view switches to desktop 2 and focuses the moved
#   window snapped in a zone.
# A FAIL means: snapping overflow ran with auto-assign off, did not relocate/snap onto the target
#   surface, or failed desktop follow behavior.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
need_outputs 2

ZONE1=$(zoneid "$COLS2" 1)
ZONE2=$(zoneid "$COLS2" 2)
[ -n "$ZONE1" ] && [ -n "$ZONE2" ] || stage_fail "COLS2 does not expose 2 zones"

gsetting_ok snapAssistEnabled "<false>"
newdesk 1 D2
assign "$OUT0" "$COLS2"
assign "$OUT1" "$COLS2"
gsetting_ok autoAssignAllLayouts "<false>"
gsetting_ok snappingOverflowBehavior "<2>"
gsetting_ok snappingOverflowFollowWindow "<false>"
sleep 2

case "$(curdesk)" in "1 of 2") ;; *) stage_fail "not on desktop 1 of 2 ($(curdesk))" ;; esac

echo "== autoAssignAllLayouts=false: 3rd window stays on $OUT0"
openapp z1 org.pz.noauto 300 300
sendto z1 "$OUT0" || stage_fail "z1 not on $OUT0"
openapp z2 org.pz.noauto 300 300
sendto z2 "$OUT0" || stage_fail "z2 not on $OUT0"
sleep 1.5
ids
Z1=$(uuid z1)
Z2=$(uuid z2)
[ -n "$Z1" ] && [ -n "$Z2" ] || stage_fail "z1 or z2 never mapped"
PZ org.phosphor_works.Placement.Snap.moveWindowToZone "org.pz.noauto|$Z1" "$ZONE1" >/dev/null
PZ org.phosphor_works.Placement.Snap.moveWindowToZone "org.pz.noauto|$Z2" "$ZONE2" >/dev/null
sleep 2
[ "$(zoneof "org.pz.noauto|$Z1")" = "$ZONE1" ] && [ "$(zoneof "org.pz.noauto|$Z2")" = "$ZONE2" ] \
    || stage_fail "z1 and z2 did not snap into $OUT0 zones"

activate z1
sleep 0.5
openapp z0 org.pz.noauto 300 300
sleep 2
ids
echo "  with autoAssign off: z0 $(geo z0)"
check "z0 stays on $OUT0 when autoAssign is off" "$(outof "$(geo z0)")" = "$OUT0"
ckill z0
ckill z1
ckill z2
sleep 2

echo "== autoAssignAllLayouts=true + NextScreen: 3rd window moves to $OUT1 and snaps"
gsetting_ok autoAssignAllLayouts "<true>"
sleep 1
open s1 300 300
sendto s1 "$OUT0" || stage_fail "s1 not on $OUT0"
open s2 300 300
sendto s2 "$OUT0" || stage_fail "s2 not on $OUT0"
sleep 2
ids
S1=$(uuid s1)
S2=$(uuid s2)
[ -n "$S1" ] && [ -n "$S2" ] || stage_fail "s1 or s2 never mapped"
SZ1=$(zoneof "org.pz.plain|$S1")
SZ2=$(zoneof "org.pz.plain|$S2")
echo "  staged $OUT0: s1 zone=$SZ1 | s2 zone=$SZ2"
[ -n "$SZ1" ] && [ -n "$SZ2" ] && [ "$SZ1" != "$SZ2" ] \
    || stage_fail "s1 and s2 did not auto-assign into distinct zones on $OUT0"

activate s1
sleep 0.5
open s3 300 300
sleep 2.5
ids
S3=$(uuid s3)
[ -n "$S3" ] || stage_fail "s3 never mapped"
ID_S3="org.pz.plain|$S3"
echo "  after s3: s3 $(geo s3) zone=$(zoneof "$ID_S3")"
check "s3 moved to $OUT1" "$(outof "$(geo s3)")" = "$OUT1"
check "s3 snapped into a zone on $OUT1" "$(zoneof "$ID_S3")" != ""

echo "== NextDesktop with follow=false: moves s4 to desktop 2, view stays on desktop 1"
gsetting_ok snappingOverflowBehavior "<3>"
gsetting_ok snappingOverflowFollowWindow "<false>"
activate s1
sleep 0.5
open s4 300 300
sleep 2.5
ids
S4=$(uuid s4)
[ -n "$S4" ] || stage_fail "s4 never mapped"
ID_S4="org.pz.plain|$S4"
GS4=$(geo s4)
echo "  after s4: s4 $GS4 | curdesk=$(curdesk) | zone=$(zoneof "$ID_S4")"
check "s4 moved to desktop 2" "$(deskof "$GS4")" = 2
check "s4 stays on $OUT0" "$(outof "$GS4")" = "$OUT0"
check "view stays on desktop 1 when follow=false" "$(curdesk)" = "1 of 2"

echo "== NextDesktop with follow=true: switches to desktop 2 and focuses s5 snapped"
gsetting_ok snappingOverflowFollowWindow "<true>"
activate s1
sleep 0.5
open s5 300 300
sleep 2.5
ids
S5=$(uuid s5)
[ -n "$S5" ] || stage_fail "s5 never mapped"
ID_S5="org.pz.plain|$S5"
GS5=$(geo s5)
echo "  after s5: s5 $GS5 | curdesk=$(curdesk) | active=$(activecap) | zone=$(zoneof "$ID_S5")"
check "s5 moved to desktop 2" "$(deskof "$GS5")" = 2
check "view switched to desktop 2 when follow=true" "$(curdesk)" = "2 of 2"
check "s5 is active window when follow=true" "$(activecap)" = s5
check "s5 snapped into a zone on desktop 2" "$(zoneof "$ID_S5")" != ""
finish
