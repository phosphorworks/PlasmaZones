#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fgroup-drop-side: drag-dropping a window into a column's inner side band links the two columns
# on both horizontal and vertical strips, while dropping into the outer edge band creates a
# standalone column.
# Runner: 1 output, flags FS.
# Staging: Virtual-0 scrolling, scrollingDropSideLinks true, column width 0.35. Two windows c1
#   and c2 open. Phase 1 (horizontal): altdrag c2 into c1's trailing inner side band (55 px inside
#   c1's right edge) to link, then altdrag c2 into c1's trailing outer edge band (8 px inside c1's
#   right edge) to leave standalone. Phase 2 (vertical): switch scrollingStripAxis to 2 (Vertical),
#   altdrag c2 into c1's trailing inner side band along Y (45 px above c1's bottom edge) to link.
# Asserts: inner side-band drop yields matching positive link ids for c1 and c2 in both horizontal
#   and vertical orientations; outer edge-band drop leaves both standalone (link 0) in separate columns.
# A FAIL means: side-band drag-insert did not classify inner vs outer bands or lost link on commit.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
assign Virtual-0 "scrolling:"
gsetting_ok scrollingDropSideLinks "<true>"
gsetting_ok scrollingStripAxis "<1>"
gsetting_ok scrollingDefaultColumnWidthKind "<0>"
gsetting_ok scrollingDefaultColumnWidthValue "<0.35>"
sleep 2

open c1 400 300
sleep 1.5
open c2 400 300
sleep 1.5
ids
U1=$(uuid c1)
U2=$(uuid c2)
[ -n "$U1" ] && [ -n "$U2" ] || stage_fail "clients did not map ($U1 / $U2)"

read_links() {
    local model
    model=$(PZ org.phosphor_works.Placement.Scrolling.stripModelJson "Virtual-0")
    python3 - "$model" "$U1" "$U2" <<'PY'
import json, sys
m = json.loads(sys.argv[1])
links = {}
cols = {}
for idx, col in enumerate(m.get("columns", [])):
    for tile in col.get("tiles", []):
        wid = tile.get("windowId", "")
        for u in sys.argv[2:]:
            if u in wid:
                links[u] = col.get("link", -1)
                cols[u] = idx
print(links.get(sys.argv[2], -1), links.get(sys.argv[3], -1), cols.get(sys.argv[2], -1), cols.get(sys.argv[3], -1))
PY
}

# Phase 1a: horizontal inner side band -> links c1 and c2.
G1=$(geo c1)
[ -n "$G1" ] || stage_fail "no frame for c1 in Phase 1a"
read -r X1 Y1 W1 H1 <<< "$(rect "$G1")"
[ "${W1:-0}" -gt 0 ] && [ "${H1:-0}" -gt 0 ] || stage_fail "empty frame for c1 in Phase 1a ($G1)"
INNER_X=$((X1 + W1 - 55))
MID_Y=$((Y1 + H1 / 2))
echo "Phase 1a (horiz inner): c1=${X1},${Y1} ${W1}x${H1}, dropping c2 at ${INNER_X},${MID_Y}"
altdrag c2 "$INNER_X" "$MID_Y"
read -r L1 L2 C1 C2 <<< "$(read_links)"
echo "after horiz inner drop: L1=$L1 L2=$L2 cols=$C1,$C2"
check "horizontal inner side drop links c1 ($L1 > 0)" "$L1" -gt 0
check "horizontal inner side drop links c2 with c1 ($L2 vs $L1)" "$L2" = "$L1"

# Phase 1b: horizontal outer edge band -> standalone column (trailing outer
# edge keeps c1 at index 0 so c1 does not shift when c2 detaches in Phase 2).
G1=$(geo c1)
[ -n "$G1" ] || stage_fail "no frame for c1 in Phase 1b"
read -r X1 Y1 W1 H1 <<< "$(rect "$G1")"
[ "${W1:-0}" -gt 0 ] && [ "${H1:-0}" -gt 0 ] || stage_fail "empty frame for c1 in Phase 1b ($G1)"
OUTER_X=$((X1 + W1 - 8))
MID_Y=$((Y1 + H1 / 2))
echo "Phase 1b (horiz outer): c1=${X1},${Y1} ${W1}x${H1}, dropping c2 at ${OUTER_X},${MID_Y}"
altdrag c2 "$OUTER_X" "$MID_Y"
read -r L1 L2 C1 C2 <<< "$(read_links)"
echo "after horiz outer drop: L1=$L1 L2=$L2 cols=$C1,$C2"
check "horizontal outer edge drop leaves c1 standalone ($L1)" "$L1" = 0
check "horizontal outer edge drop leaves c2 standalone ($L2)" "$L2" = 0
check "horizontal outer edge drop keeps c1 and c2 in distinct columns ($C1 vs $C2)" \
    "$( [ "$C1" -ge 0 ] && [ "$C2" -ge 0 ] && [ "$C1" != "$C2" ] && echo yes || echo no )" = yes

# Phase 2: vertical inner side band -> links c1 and c2 along Y.
gsetting_ok scrollingStripAxis "<2>"
sleep 2
AXIS=$(python3 -c 'import json,sys; print(json.loads(sys.argv[1]).get("axis", -1))' \
    "$(PZ org.phosphor_works.Placement.Scrolling.stripModelJson "Virtual-0")")
[ "$AXIS" = 1 ] || stage_fail "strip did not switch to vertical axis (got $AXIS)"
G1=$(geo c1)
[ -n "$G1" ] || stage_fail "no frame for c1 in Phase 2"
read -r X1 Y1 W1 H1 <<< "$(rect "$G1")"
[ "${W1:-0}" -gt 0 ] && [ "${H1:-0}" -gt 0 ] || stage_fail "empty frame for c1 in Phase 2 ($G1)"
MID_X=$((X1 + W1 / 2))
INNER_Y=$((Y1 + H1 - 45))
echo "Phase 2 (vert inner): c1=${X1},${Y1} ${W1}x${H1}, dropping c2 at ${MID_X},${INNER_Y}"
altdrag c2 "$MID_X" "$INNER_Y"
read -r L1 L2 C1 C2 <<< "$(read_links)"
echo "after vert inner drop: L1=$L1 L2=$L2 cols=$C1,$C2"
check "vertical inner side drop links c1 ($L1 > 0)" "$L1" -gt 0
check "vertical inner side drop links c2 with c1 ($L2 vs $L1)" "$L2" = "$L1"
finish
