#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fgroup-focus-noscroll: switching focus between members of a linked column group does not scroll
# the strip under Always centering.
# Runner: 1 output, flags S.
# Staging: Virtual-0 scrolling, scrollingCenterFocusedColumn 1 (Always), column width 0.35.
#   Three windows c1, c2, c3 open; c1 and c2 are linked. Focus starts on c1, records viewOffsetPx
#   and the frames of c1 and c2, then activates c2 and reads them again.
# Asserts: viewOffsetPx is unchanged (0 px scroll) and both c1 and c2 remain at the same screen
#   coordinates when focus moves from c1 to c2.
# A FAIL means: focusing another member of the same linked group shifted the viewport.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
assign Virtual-0 "scrolling:"
gsetting_ok scrollingCenterFocusedColumn "<1>"
gsetting_ok scrollingDefaultColumnWidthKind "<0>"
gsetting_ok scrollingDefaultColumnWidthValue "<0.35>"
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
[ -n "$U1" ] && [ -n "$U2" ] || stage_fail "clients did not map ($U1 / $U2)"

activate c1
sleep 1
PZ org.phosphor_works.Placement.Scrolling.linkColumn "org.pz.plain|$U1" 1 >/dev/null
sleep 1.5

MODEL1=$(PZ org.phosphor_works.Placement.Scrolling.stripModelJson "Virtual-0")
read -r L1 L2 OFF1 <<< "$(python3 - "$MODEL1" "$U1" "$U2" <<'PY'
import json, sys
m = json.loads(sys.argv[1])
links = {}
for col in m.get("columns", []):
    for tile in col.get("tiles", []):
        wid = tile.get("windowId", "")
        for u in sys.argv[2:]:
            if u in wid:
                links[u] = col.get("link", -1)
print(links.get(sys.argv[2], -1), links.get(sys.argv[3], -1), m.get("viewOffsetPx", -99999))
PY
)"
[ "${L1:-0}" -gt 0 ] && [ "$L1" = "$L2" ] || stage_fail "c1 and c2 did not link before focus switch ($L1 / $L2)"
[ "$OFF1" != -99999 ] || stage_fail "invalid viewOffsetPx before focus switch ($OFF1)"
[ "$(activecap)" = "c1" ] || stage_fail "c1 is not active before focus switch ($(activecap))"

G1A=$(geo c1)
G2A=$(geo c2)
[ -n "$G1A" ] && [ -n "$G2A" ] || stage_fail "missing frame before focus switch ($G1A | $G2A)"
read -r X1A _ W1A _ <<< "$(rect "$G1A")"
read -r X2A _ W2A _ <<< "$(rect "$G2A")"
[ "${W1A:-0}" -gt 0 ] && [ "${W2A:-0}" -gt 0 ] || stage_fail "empty frame before focus switch ($G1A | $G2A)"
echo "with c1 focused: viewOffsetPx=$OFF1 c1=$X1A(${W1A}) c2=$X2A(${W2A})"

activate c2
sleep 1.5

[ "$(activecap)" = "c2" ] || stage_fail "focus did not move to c2 ($(activecap))"
OFF2=$(python3 -c 'import json,sys; print(json.loads(sys.argv[1]).get("viewOffsetPx", -99999))' \
    "$(PZ org.phosphor_works.Placement.Scrolling.stripModelJson "Virtual-0")")
[ "$OFF2" != -99999 ] || stage_fail "invalid viewOffsetPx after focus switch ($OFF2)"
G1B=$(geo c1)
G2B=$(geo c2)
[ -n "$G1B" ] && [ -n "$G2B" ] || stage_fail "missing frame after focus switch ($G1B | $G2B)"
read -r X1B _ W1B _ <<< "$(rect "$G1B")"
read -r X2B _ W2B _ <<< "$(rect "$G2B")"
[ "${W1B:-0}" -gt 0 ] && [ "${W2B:-0}" -gt 0 ] || stage_fail "empty frame after focus switch ($G1B | $G2B)"
echo "with c2 focused: viewOffsetPx=$OFF2 c1=$X1B(${W1B}) c2=$X2B(${W2B})"

check "viewOffsetPx unchanged when switching focus inside group ($OFF2 vs $OFF1)" "$OFF2" = "$OFF1"
check "c1 did not move ($X1B vs $X1A)" "$(within "$X1B" "$X1A" 1)" = yes
check "c2 did not move ($X2B vs $X2A)" "$(within "$X2B" "$X2A" 1)" = yes
finish
