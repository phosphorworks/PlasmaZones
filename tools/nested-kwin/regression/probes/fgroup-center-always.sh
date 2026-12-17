#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fgroup-center-always: linking two columns under Always centering centers the combined group
# span on the output and reports matching positive link ids in stripModelJson.
# Runner: 1 output, flags S.
# Staging: Virtual-0 scrolling, scrollingCenterFocusedColumn 1 (Always), column width 0.30.
#   Three windows c1, c2, c3 open in separate columns. c1 is focused and linked with its next
#   neighbor c2 via org.phosphor_works.Placement.Scrolling.linkColumn.
# Asserts: stripModelJson reports the same positive link id for c1 and c2, and 0 for c3. The
#   combined bounding box of c1 and c2 is centered on Virtual-0.
# A FAIL means: the linked group did not center as one unit or stripModelJson dropped the link id.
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
open c3 400 300
sleep 1.5
ids
U1=$(uuid c1)
U2=$(uuid c2)
U3=$(uuid c3)
[ -n "$U1" ] && [ -n "$U2" ] && [ -n "$U3" ] || stage_fail "not all clients mapped ($U1 / $U2 / $U3)"

activate c1
sleep 1
LINKED=$(PZ org.phosphor_works.Placement.Scrolling.linkColumn "org.pz.plain|$U1" 1)
echo "linkColumn returned: $LINKED"
sleep 1.5

MODEL=$(PZ org.phosphor_works.Placement.Scrolling.stripModelJson "Virtual-0")
echo "stripModelJson: $MODEL"
read -r L1 L2 L3 <<< "$(python3 - "$MODEL" "$U1" "$U2" "$U3" <<'PY'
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
)"
echo "links: c1=$L1 c2=$L2 c3=$L3"
check "c1 has a positive link id ($L1)" "$L1" -gt 0
check "c2 shares c1's link id ($L2 vs $L1)" "$L2" = "$L1"
check "c3 remains standalone (link 0, got $L3)" "$L3" = 0

read -r X1 _ W1 _ <<< "$(rect "$(geo c1)")"
read -r X2 _ W2 _ <<< "$(rect "$(geo c2)")"
echo "frames: c1=$(geo c1) | c2=$(geo c2) | output $OX,$OY ${OW}x$OH"
LEFT=$((X1 < X2 ? X1 : X2))
RIGHT=$((X1 + W1 > X2 + W2 ? X1 + W1 : X2 + W2))
GROUP_MID=$(((LEFT + RIGHT) / 2))
CENTRE=$((OX + OW / 2))
check "linked pair bounding box centered on output ($GROUP_MID vs $CENTRE)" "$(within "$GROUP_MID" "$CENTRE" 4)" = yes
finish
