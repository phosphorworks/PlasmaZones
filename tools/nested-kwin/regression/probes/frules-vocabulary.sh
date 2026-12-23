#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# frules-vocabulary: the daemon and the effect have the rule vocabulary, which each process
# registers at its start (the actions moved out of the rule library). Regression row: it guards
# the registration, and passes on a build where the rule library still held the actions.
# Runner: 1 output, no flags.
# Staging: snapping Virtual-0 on COLS3, Snap Assist off. Rules added through Rules.addRule:
#   a snapToZone rule (zone 2) for org.pz.rvsnap; an exclude rule (priority 60) and a snapToZone
#   rule (zone 2, priority 50) for org.pz.rvexcl; then, one at a time, a setOsdEnabled false rule
#   and a lockContext rule on the screen of Virtual-0.
# Asserts: every rule is accepted and read back by type; the rvsnap window opens in zone 2; the
#   rvexcl window opens in no zone; the next_layout shortcut changes the layout and shows an OSD
#   with no rule, changes the layout and shows no OSD with the OSD rule, and leaves the layout as
#   it is with the lock rule.
# A FAIL means: a process does not know an action type, so the action does nothing.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
setting snapAssistEnabled false
assign Virtual-0 "$COLS3"
sleep 2

SID=$(screenid Virtual-0)
[ -n "$SID" ] || stage_fail "no screen id for Virtual-0"
echo "screen id: $SID"
Z2=$(zoneid "$COLS3" 2)
[ -n "$Z2" ] || stage_fail "COLS3's zone 2 did not resolve"

RSNAP="{5e0b1a2c-0000-4000-8000-0000000000a1}"
REXCL="{5e0b1a2c-0000-4000-8000-0000000000a2}"
REXSNAP="{5e0b1a2c-0000-4000-8000-0000000000a3}"
ROSD="{5e0b1a2c-0000-4000-8000-0000000000a4}"
RLOCK="{5e0b1a2c-0000-4000-8000-0000000000a5}"
on_exit 'for r in "$RSNAP" "$REXCL" "$REXSNAP" "$ROSD" "$RLOCK"; do PZ org.phosphor_works.Placement.Rules.removeRule "$r" >/dev/null; done'

app() { echo '{"field":"appId","op":"equals","value":"'"$1"'"}'; }
screen() { echo '{"field":"screenId","op":"equals","value":"'"$SID"'"}'; }
rule() { echo '{"actions":['"$4"'],"enabled":true,"id":"'"$1"'","match":{"all":['"$3"']},"name":"probe rules vocabulary '"$2"'","priority":'"$5"'}'; }
add() {
    local r
    r=$(PZ org.phosphor_works.Placement.Rules.addRule "$1")
    [ "$r" = true ] || stage_fail "Rules.addRule refused: $1 ($r)"
}
# types RULE-ID -> the action types the daemon's store holds for the rule
types() {
    PZ org.phosphor_works.Placement.Rules.getAllRules | python3 -c '
import json, sys
for r in json.load(sys.stdin).get("rules", []):
    if r.get("id") == sys.argv[1]:
        print(" ".join(a.get("type", "") for a in r.get("actions", [])))' "$1"
}
layout() { PZ org.phosphor_works.Placement.LayoutRegistry.getLayoutForScreen Virtual-0; }
osdlines() { dlog "Preview OSD: layout=" | wc -l; }

echo "== window rules"
add "$(rule "$RSNAP" snap "$(app org.pz.rvsnap)" '{"type":"snapToZone","zones":[2]}' 50)"
add "$(rule "$REXCL" exclude "$(app org.pz.rvexcl)" '{"type":"exclude"}' 60)"
add "$(rule "$REXSNAP" "exclude snap" "$(app org.pz.rvexcl)" '{"type":"snapToZone","zones":[2]}' 50)"
sleep 1
check "the store keeps the snapToZone action" "$(types "$RSNAP")" = snapToZone
check "the store keeps the exclude action" "$(types "$REXCL")" = exclude
openapp rvsnap org.pz.rvsnap 400 300
openapp rvexcl org.pz.rvexcl 400 300
sleep 2
ids
SU=$(uuid rvsnap)
EU=$(uuid rvexcl)
[ -n "$SU" ] && [ -n "$EU" ] || stage_fail "rvsnap or rvexcl never mapped"
check "the snapToZone rule puts rvsnap in zone 2" "$(zoneof "org.pz.rvsnap|$SU")" = "$Z2"
check "the exclude rule keeps rvexcl out of every zone" "$(zoneof "org.pz.rvexcl|$EU")" = ""

echo "== context rules"
L0=$(layout)
dmark
shortcut next_layout
sleep 2
L1=$(layout)
echo "  no rule: $L0 -> $L1, OSD lines $(osdlines)"
[ "$L1" != "$L0" ] || stage_fail "next_layout did not change the layout with no rule"
check "next_layout with no rule shows an OSD" "$(osdlines)" -ge 1

add "$(rule "$ROSD" osd "$(screen)" '{"type":"setOsdEnabled","value":false}' 300)"
sleep 1
check "the store keeps the setOsdEnabled action" "$(types "$ROSD")" = setOsdEnabled
dmark
shortcut next_layout
sleep 2
L2=$(layout)
echo "  OSD rule: $L1 -> $L2, OSD lines $(osdlines)"
check "next_layout with the OSD rule changes the layout" "$L2" != "$L1"
check "next_layout with the OSD rule shows no OSD" "$(osdlines)" -eq 0
PZ org.phosphor_works.Placement.Rules.removeRule "$ROSD" >/dev/null

add "$(rule "$RLOCK" lock "$(screen)" '{"type":"lockContext","value":true}' 300)"
sleep 1
check "the store keeps the lockContext action" "$(types "$RLOCK")" = lockContext
shortcut next_layout
sleep 2
L3=$(layout)
echo "  lock rule: $L2 -> $L3"
check "next_layout with the lock rule leaves the layout" "$L3" = "$L2"
finish
