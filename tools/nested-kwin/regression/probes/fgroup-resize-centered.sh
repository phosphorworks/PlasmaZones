#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fgroup-resize-centered: interactively resizing one member of a centered linked column group
# keeps the linked group centered on the output and keeps its linked neighbor adjacent.
# Runner: 1 output, flags FS.
# Staging: Virtual-0 scrolling, scrollingCenterFocusedColumn 1 (Always), column width 0.30.
#   Two windows c1 and c2 open and are linked. Focus stays on c1. KWin's Meta+right resize drags
#   c1's left edge 80 px outward.
# Asserts: c1 grows after release, c1 and c2 still share the same positive link id in
#   stripModelJson, the combined {c1, c2} bounding box stays centered on Virtual-0, and c2 sits
#   flush beside c1 without overlap.
# A FAIL means: resizing a member of a centered linked group shifted the group off center or
#   broke group coherence.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
read -r OX OY OW OH <<< "$(scr Virtual-0)"
assign Virtual-0 "scrolling:"
gsetting_ok scrollingCenterFocusedColumn "<1>"
gsetting_ok scrollingDefaultColumnWidthKind "<0>"
gsetting_ok scrollingDefaultColumnWidthValue "<0.30>"
sleep 2

open c1 400 300
sleep 1.5
open c2 400 300
sleep 1.5
ids
U1=$(uuid c1)
U2=$(uuid c2)
[ -n "$U1" ] && [ -n "$U2" ] || stage_fail "clients did not map ($U1 / $U2)"

activate c1
sleep 1
PZ org.phosphor_works.Placement.Scrolling.linkColumn "org.pz.plain|$U1" 1 >/dev/null
sleep 1.5

CENTRE=$((OX + OW / 2))
read -r X1 Y1 W1 H1 <<< "$(rect "$(geo c1)")"
read -r X2 Y2 W2 H2 <<< "$(rect "$(geo c2)")"
echo "before resize: c1=${X1},${Y1} ${W1}x${H1} | c2=${X2},${Y2} ${W2}x${H2} | centre=$CENTRE"
GAP0=$((X2 - (X1 + W1)))
MID0=$(((X1 + X2 + W2) / 2))
[ "$(within "$MID0" "$CENTRE" 4)" = yes ] || stage_fail "group not centered before resize ($MID0 vs $CENTRE)"

# Drag c1's left edge 80 px outward.
metaresize $((X1 + W1 / 6)) $((Y1 + H1 / 2)) -80 0

read -r NX1 NY1 NW1 NH1 <<< "$(rect "$(geo c1)")"
read -r NX2 NY2 NW2 NH2 <<< "$(rect "$(geo c2)")"
echo "after resize:  c1=${NX1},${NY1} ${NW1}x${NH1} | c2=${NX2},${NY2} ${NW2}x${NH2}"

MODEL=$(PZ org.phosphor_works.Placement.Scrolling.stripModelJson "Virtual-0")
read -r L1 L2 <<< "$(python3 - "$MODEL" "$U1" "$U2" <<'PY'
import json, sys
m = json.loads(sys.argv[1])
links = {}
for col in m.get("columns", []):
    for tile in col.get("tiles", []):
        wid = tile.get("windowId", "")
        for u in sys.argv[2:]:
            if u in wid:
                links[u] = col.get("link", -1)
print(links.get(sys.argv[2], -1), links.get(sys.argv[3], -1))
PY
)"
MID1=$(((NX1 + NX2 + NW2) / 2))
GAP1=$((NX2 - (NX1 + NW1)))

check "c1 grew after interactive resize ($NW1 > $W1)" "$NW1" -gt "$W1"
check "c1 and c2 remain linked ($L1 == $L2 > 0)" "$( [ "$L1" -gt 0 ] && [ "$L1" = "$L2" ] && echo yes || echo no )" = yes
check "linked group remains centered after resize ($MID1 vs $CENTRE)" "$(within "$MID1" "$CENTRE" 4)" = yes
check "c2 follows beside c1 with the same gap ($GAP1 vs $GAP0)" "$(within "$GAP1" "$GAP0" 2)" = yes
finish
