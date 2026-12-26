#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f923-keep-above-frame: a free kept-above window keeps the daemon's frame current, so
# snap-then-float returns it where it was last moved, and its float resize records the new size
# (F923); an Exclude-matched window still reports nothing. Runner: 1 output, flags F S.
# Staging: snapping Virtual-0, Snap Assist off, an Exclude rule on app org.pz.e18excl. p1 =
#   plain_gtk.py e18p1, p2 = appid_gtk.py e18p2 org.pz.e18excl. The daemon log records
#   setFrameGeometry and storePreTileGeometry. p1 is put at 200,150 by script, kept above, then
#   moved by script to 900,300; it is snapped into zone 1 and floated (Snap.setWindowFloat). p2 is
#   moved by script to 700,450 and closed. Last a Meta+right drag resizes the floating p1.
# Asserts: one setFrameGeometry for p1 at 900 300 after the keep-above move; p1 floats back to
#   900,300; no setFrameGeometry for p2; one storePreTileGeometry for p1 after the resize, carrying
#   p1's new frame.
# A FAIL means: the kept-above window's moves never reached the daemon, so its float-back used a
#   stale frame.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
setting snapAssistEnabled false
RULE='{"actions":[{"params":{},"type":"exclude"}],"enabled":true,"match":{"all":[{"field":"appId","op":"equals","value":"org.pz.e18excl"}]},"name":"probe F923 exclude","priority":50}'
RID=$(rule_add "$RULE")
[ -n "$RID" ] || stage_fail "rules.save refused the exclude rule"
on_exit 'rule_remove "$RID" >/dev/null 2>&1 || true'
sleep 1.5
open e18p1 400 300
openapp e18p2 org.pz.e18excl 300 300
ids
P1U=$(uuid e18p1)
P2U=$(uuid e18p2)
[ -n "$P1U" ] && [ -n "$P2U" ] || stage_fail "p1 or p2 never mapped ($P1U / $P2U)"
P1="org.pz.plain|$P1U"
P2="org.pz.e18excl|$P2U"
# daemon_geo ID -> "x y w h" from placement.window's geometry shadow
daemon_geo() {
    pzctl placement window "$1" --field geometry 2>/dev/null | python3 -c '
import json, sys
try:
    g = json.load(sys.stdin)
except Exception:
    sys.exit()
print(g.get("x", ""), g.get("y", ""), g.get("width", ""), g.get("height", ""))'
}
moveto e18p1 200 150
sleep 1.5
echo "p1 at 200,150: $(geo e18p1)"
on e18p1 "w[i].keepAbove = true;"
sleep 1
[ "$(wprop e18p1 'w.keepAbove')" = true ] || stage_fail "p1 is not kept above"
moveto e18p1 900 300
sleep 1.5
echo "p1 kept above and moved to 900,300: $(geo e18p1) | daemon shadow: $(daemon_geo "$P1")"
[ "$(rect "$(geo e18p1)" | cut -d' ' -f1-2)" = "900 300" ] || stage_fail "the script move of p1 did not land ($(geo e18p1))"
check "p1's daemon frame shadow after the keep-above move" "$(daemon_geo "$P1" | cut -d' ' -f1-2)" = "900 300"
pzctl placement moveToZone "$P1" 1 Virtual-0 >/dev/null
sleep 2.5
Z=$(zoneof "$P1")
echo "p1 snapped into zone 1: $(geo e18p1) zone=$Z"
case "$Z" in "{"*) ;; *) stage_fail "the keep-above p1 was not snapped ($Z)" ;; esac
pzctl placement setFloating "$P1" true >/dev/null
sleep 2.5
G=$(geo e18p1)
echo "p1 floated: $G floating=$(floating "$P1")"
check "p1's float-back position" "$(rect "$G" | cut -d' ' -f1-2)" = "900 300"
echo "== Exclude control"
moveto e18p2 700 450
sleep 1.5
echo "p2 moved: $(geo e18p2) | daemon shadow: $(daemon_geo "$P2")"
check "excluded p2 has no daemon frame shadow at 700 450" "$(daemon_geo "$P2" | cut -d' ' -f1-2)" != "700 450"
on e18p2 "w[i].closeWindow();"
sleep 1.5
echo "== float resize of the kept-above p1"
read -r X Y W H <<< "$(rect "$G")"
CX=$((${X%.*} + ${W%.*} / 2))
CY=$((${Y%.*} + ${H%.*} / 2))
dmark
# KEY_LEFTMETA = 125: Meta+right drag from the center is KWin's modifier resize.
fake abs "$CX" "$CY" wait 100 keydown 125 wait 50 down right wait 100 \
    path "$CX" "$CY" $((CX + 120)) $((CY + 80)) 15 20 wait 150 up right wait 50 keyup 125
sleep 1.5
G2=$(geo e18p1)
echo "p1 after the resize: $G2"
[ "$(size "$G2")" != "$(size "$G")" ] || stage_fail "the modifier resize did not change p1's size ($G2)"
check "storePreTileGeometry logs for p1 after the resize" \
    "$(dlog "Stored pre-tile geometry to record for [^ ]*$P1U" | wc -l)" -eq 1
pzctl placement moveToZone "$P1" 1 Virtual-0 >/dev/null
sleep 2
pzctl placement setFloating "$P1" true >/dev/null
sleep 2
check "p1 floats back to the stored resized frame" "$(rect "$(geo e18p1)")" = "$(rect "$G2")"
finish
