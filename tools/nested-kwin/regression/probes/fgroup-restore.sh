#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fgroup-restore: linked column groups survive a daemon restart and re-adoption.
# Runner: 1 output, flags S.
# Staging: Virtual-0 scrolling, column width 0.30. Three windows c1, c2, c3 open; c1 and c2 are
#   linked while c3 stays standalone. The probe verifies their link ids via stripModelJson, kills
#   and restarts the nested daemon, waits for re-adoption, and reads stripModelJson again.
# Asserts: after daemon restart, c1 and c2 still report the same positive link id and c3 still
#   reports 0.
# A FAIL means: linked column membership was not persisted or not restored across daemon restart.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
assign Virtual-0 "scrolling:"
gsetting_ok scrollingDefaultColumnWidthKind "<0>"
gsetting_ok scrollingDefaultColumnWidthValue "<0.30>"
sleep 2

open c1 400 300
sleep 1.5
open c2 400 300
sleep 1.5
open c3 400 300
sleep 1.5
ids
U1=$(uuid c1)
U2=$(uuid c2)
U3=$(uuid c3)
[ -n "$U1" ] && [ -n "$U2" ] && [ -n "$U3" ] || stage_fail "not all clients mapped ($U1 / $U2 / $U3)"

activate c1
sleep 1
PZ org.phosphor_works.Placement.Scrolling.linkColumn "org.pz.plain|$U1" 1 >/dev/null
sleep 1.5

read_links() {
    local model
    model=$(PZ org.phosphor_works.Placement.Scrolling.stripModelJson "Virtual-0")
    python3 - "$model" "$U1" "$U2" "$U3" <<'PY'
import json, sys
m = json.loads(sys.argv[1])
links = {}
for col in m.get("columns", []):
    for tile in col.get("tiles", []):
        wid = tile.get("windowId", "")
        for u in sys.argv[2:]:
            if u in wid:
                links[u] = col.get("link", -1)
print(links.get(sys.argv[2], -1), links.get(sys.argv[3], -1), links.get(sys.argv[4], -1))
PY
}

read -r B1 B2 B3 <<< "$(read_links)"
echo "before restart: c1=$B1 c2=$B2 c3=$B3"
[ "$B1" -gt 0 ] && [ "$B1" = "$B2" ] && [ "$B3" = 0 ] || stage_fail "initial link state wrong ($B1 $B2 $B3)"

dkill
drestart
sleep 3

read -r A1 A2 A3 <<< "$(read_links)"
echo "after restart:  c1=$A1 c2=$A2 c3=$A3"
check "c1 keeps positive link id after restart ($A1)" "$A1" -gt 0
check "c2 keeps matching link id after restart ($A2 vs $A1)" "$A2" = "$A1"
check "c3 stays standalone after restart ($A3)" "$A3" = 0
finish
