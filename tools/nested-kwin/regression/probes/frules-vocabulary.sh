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

RSNAP=""
REXCL=""
REXSNAP=""
ROSD=""
RLOCK=""
on_exit 'for r in "$RSNAP" "$REXCL" "$REXSNAP" "$ROSD" "$RLOCK"; do [ -n "$r" ] && rule_remove "$r" 2>/dev/null; done'

app() { echo '{"field":"appId","op":"equals","value":"'"$1"'"}'; }
screen() { echo '{"field":"screenId","op":"equals","value":"'"$SID"'"}'; }
rule() { echo '{"actions":['"$3"'],"enabled":true,"match":{"all":['"$2"']},"name":"probe rules vocabulary '"$1"'","priority":'"$4"'}'; }
add() {
    local var="$1" json="$2" r
    r=$(rule_add "$json") || stage_fail "rules.save refused: $json ($r)"
    [ -n "$r" ] || stage_fail "rules.save returned no id: $json"
    printf -v "$var" '%s' "$r"
}
# types RULE-ID -> the action types the daemon's store holds for the rule
types() {
    pzctl rules list 2>/dev/null | python3 -c '
import json, sys
data = json.load(sys.stdin)
rules = data.get("rules", []) if isinstance(data, dict) else data
for r in rules:
    if r.get("id") == sys.argv[1]:
        print(" ".join(a.get("type", "") for a in r.get("actions", [])))' "$1"
}
layout() { layoutof Virtual-0; }
osdlines() { dlog "Preview OSD: layout=" | wc -l; }

echo "== window rules"
add RSNAP "$(rule snap "$(app org.pz.rvsnap)" '{"type":"snapToZone","zones":[2]}' 50)"
add REXCL "$(rule exclude "$(app org.pz.rvexcl)" '{"type":"exclude"}' 60)"
add REXSNAP "$(rule "exclude snap" "$(app org.pz.rvexcl)" '{"type":"snapToZone","zones":[2]}' 50)"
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

add ROSD "$(rule osd "$(screen)" '{"type":"setOsdEnabled","value":false}' 300)"
sleep 1
check "the store keeps the setOsdEnabled action" "$(types "$ROSD")" = setOsdEnabled
dmark
shortcut next_layout
sleep 2
L2=$(layout)
echo "  OSD rule: $L1 -> $L2, OSD lines $(osdlines)"
check "next_layout with the OSD rule changes the layout" "$L2" != "$L1"
check "next_layout with the OSD rule shows no OSD" "$(osdlines)" -eq 0
rule_remove "$ROSD"
ROSD=""

add RLOCK "$(rule lock "$(screen)" '{"type":"lockContext","value":true}' 300)"
sleep 1
check "the store keeps the lockContext action" "$(types "$RLOCK")" = lockContext
shortcut next_layout
sleep 2
L3=$(layout)
echo "  lock rule: $L2 -> $L3"
check "next_layout with the lock rule leaves the layout" "$L3" = "$L2"
finish
