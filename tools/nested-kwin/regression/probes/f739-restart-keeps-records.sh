#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f739-restart-keeps-records: a daemon restart keeps every live window's record, a kept-above one
# included (F739), and the bring-up reports each window's sticky state just ahead of its metadata
# (F610). Runner: 1 output, no flags.
# Staging: two desktops; Virtual-0 autotile:bsp with autotileStickyWindowHandling 2 (IgnoreAll).
#   Four windows: n1 (plain, tiled), k1 (keepAbove), f1 (fullScreen), s1 (onAllDesktops). The
#   daemon is restarted (dkill, then drestart).
# Asserts: s1 keeps its frame (not tiled, proving sticky state arrived before bring-up tiling);
#   switching Virtual-0 to snapping lets placement.window read WindowRegistry for all four, and all
#   four still report appId org.pz.plain and their caption (with desktop=0 for sticky s1).
# A FAIL means: the keep-above window was left off the alive list and pruned, or the bring-up tiled
#   the sticky window before learning its sticky state.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
md() {
    pzctl placement window "$1" 2>/dev/null | python3 -c '
import json, sys
try:
    d = json.load(sys.stdin)
except Exception:
    sys.exit()
print("%s|%s|%s" % (d.get("appId", ""), d.get("title", ""), d.get("desktop", -1)))'
}
newdesk 1 D2
assign Virtual-0 "autotile:bsp"
gsetting_ok autotileStickyWindowHandling 2
sleep 2
for c in n1 k1 f1 s1; do
    open "$c" 400 300
done
on k1 "w[i].keepAbove = true;"
on f1 "w[i].fullScreen = true;"
on s1 "w[i].onAllDesktops = true;"
sleep 2
ids
declare -A ID
for c in n1 k1 f1 s1; do
    u=$(uuid "$c")
    [ -n "$u" ] || stage_fail "$c never mapped"
    ID[$c]="org.pz.plain|$u"
    echo "before: $c $(geo "$c")"
done
[ "$(wprop k1 'w.keepAbove')" = true ] || stage_fail "k1 is not kept above"
[ "$(wprop f1 'w.fullScreen')" = true ] || stage_fail "f1 is not fullscreen"
[ "$(wprop s1 'w.onAllDesktops')" = true ] || stage_fail "s1 is not on all desktops"
S1BEFORE=$(rect "$(geo s1)")
dkill
echo "nested daemon stopped"
sleep 1
emark
drestart
for _ in $(seq 40); do
    elog "Bridge registered" | grep -q . && break
    sleep 0.5
done
elog "Bridge registered" | grep -q . || stage_fail "the effect never re-registered with the restarted daemon"
sleep 4
check "s1's frame after the restart (sticky ignored by autotile)" "$(rect "$(geo s1)")" = "$S1BEFORE"
check "n1's record after the restart" "$(md "${ID[n1]}")" '~' "^org[.]pz[.]plain[|]n1[|]"
# Switch to snapping so placement.window exposes the un-tiled windows from WindowRegistry.
assign Virtual-0 "$COLS3"
sleep 2
for c in n1 k1 f1 s1; do
    M=$(md "${ID[$c]}")
    echo "after (COLS3 read): $c -> $M"
    check "$c's record in WindowRegistry after the restart" "$M" '~' "^org[.]pz[.]plain[|]$c[|]"
done
check "s1 reads sticky (desktop 0) after the restart" "$(md "${ID[s1]}")" = "org.pz.plain|s1|0"
finish
