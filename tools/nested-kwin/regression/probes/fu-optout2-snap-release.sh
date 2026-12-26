#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fu-optout2-snap-release: a snapping desktop switched to tile with no algorithm (autotile:none)
# announces its snapped windows unsnapped in place, and switching back resnaps them.
# Runner: 1 output, no flags.
# Staging: two desktops, Snap Assist off, Virtual-0 COLS3 on both. On desktop 2, w3 is snapped into
#   zone 1. On desktop 1, w1 and w2 are snapped into zones 1 and 2 and their frames noted. Desktop 1
#   is assigned autotile:none; w1 is minimized and unminimized; desktop 1 goes back to COLS3. Then,
#   with desktop 1 in view, desktop 2 is assigned autotile:none and shown.
# Asserts: the switch logs one "releaseOptOutZones: 2 window(s) released in place on the tiling
#   opt-out Virtual-0" line and sends the effect "unsnapped" notices for w1 and w2; their frames do
#   not move; w1's minimize skips floating in the effect ("minimized unmanaged window, skipping
#   float") and sends the daemon no setWindowFloatingForScreen line, because the effect no longer
#   marks it snapped. Back on COLS3, w1 is in zone 1 and w2 in zone 2. Desktop 2's switch releases
#   w3 by the time desktop 2 is shown, and w3's minimize likewise skips floating in the effect.
# On main (8ca183308): the switch announces nothing (no releaseOptOutZones line, no "unsnapped"
#   bridge notice), so the effect keeps w1 and w2 marked snapped: w1's minimize sends a minimize
#   float ("setWindowFloatingForScreen: windowId= <w1> floating= true"). The frames and the resnap
#   back read the same on both builds.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
setting snapAssistEnabled false
newdesk 1 D2
assign Virtual-0 "$COLS3"
sleep 1.5
Z1=$(zoneid "$COLS3" 1)
Z2=$(zoneid "$COLS3" 2)
[ -n "$Z1" ] && [ -n "$Z2" ] || stage_fail "could not read COLS3's zone ids"
desk 2
open w3
desk 1
open w1
open w2
ids
declare -A ID
for c in w1 w2 w3; do
    u=$(uuid "$c")
    [ -n "$u" ] || stage_fail "$c never mapped"
    ID[$c]="org.pz.plain|$u"
done
W1U=${ID[w1]##*|}
W2U=${ID[w2]##*|}
W3U=${ID[w3]##*|}
pzctl placement moveToZone "${ID[w1]}" 1 Virtual-0 >/dev/null
sleep 1.5
pzctl placement moveToZone "${ID[w2]}" 2 Virtual-0 >/dev/null
sleep 1.5
desk 2
pzctl placement moveToZone "${ID[w3]}" 1 Virtual-0 >/dev/null
sleep 1.5
[ "$(zoneof "${ID[w3]}")" = "$Z1" ] || stage_fail "w3 did not snap into zone 1 on desktop 2"
desk 1
[ "$(zoneof "${ID[w1]}")" = "$Z1" ] && [ "$(zoneof "${ID[w2]}")" = "$Z2" ] \
    || stage_fail "w1 and w2 are not in zones 1 and 2"
G1=$(rect "$(geo w1)")
G2=$(rect "$(geo w2)")
echo "staged: w1 $G1 | w2 $G2"
echo "== desktop 1 (in view) assigned autotile:none"
dmark
assignd Virtual-0 1 "autotile:none"
sleep 2
dlog "releaseOptOutZones: .*" | sed 's/^/    /'
check "releaseOptOutZones lines for 2 windows on Virtual-0" \
    "$(dlog "releaseOptOutZones: 2 window\(s\) released in place on the tiling opt-out \"?Virtual-0\"?" | wc -l)" -eq 1
check "w1's frame after the switch (released in place)" "$(rect "$(geo w1)")" = "$G1"
check "w2's frame after the switch (released in place)" "$(rect "$(geo w2)")" = "$G2"
check "B's mode for desktop 1 (the opt-out still reads as tiling)" "$(modeof Virtual-0 1)" = 1
echo "== w1 minimized and unminimized on the opt-out"
emark
dmark
on w1 'w[i].minimized = true;'
sleep 3
on w1 'w[i].minimized = false;'
sleep 2
elog "minimized unmanaged window, skipping float: .*$W1U" | sed 's/^/    /'
dlog "setWindowFloatingForScreen: .*$W1U.*" | sed 's/^/    /'
check "effect treats minimized w1 as unmanaged (snapped mark cleared)" \
    "$(elog "Snap: minimized unmanaged window, skipping float: [^ ]*$W1U" | wc -l)" -ge 1
check "setWindowFloatingForScreen lines naming w1 (no minimize float sent)" \
    "$(dlog "setWindowFloatingForScreen: .*$W1U" | wc -l)" -eq 0
check "isWindowFloating w1 after the unminimize" "$(floating "${ID[w1]}")" = false
echo "== desktop 1 back to COLS3"
assignd Virtual-0 1 "$COLS3"
sleep 2.5
echo "  w1 $(wstat w1 "${ID[w1]}") | w2 $(wstat w2 "${ID[w2]}")"
check "w1 back in zone 1" "$(zoneof "${ID[w1]}")" = "$Z1"
check "w2 back in zone 2" "$(zoneof "${ID[w2]}")" = "$Z2"
echo "== desktop 2 (hidden) assigned autotile:none, then shown"
dmark
assignd Virtual-0 2 "autotile:none"
sleep 2
note "releaseOptOutZones lines while desktop 2 is hidden: $(dlog "releaseOptOutZones: .*Virtual-0" | wc -l)"
desk 2
sleep 1.5
dlog "releaseOptOutZones: .*" | sed 's/^/    /'
check "releaseOptOutZones line for w3 by desktop 2's first showing" \
    "$(dlog "releaseOptOutZones: 1 window\(s\) released in place on the tiling opt-out \"?Virtual-0\"?" | wc -l)" -eq 1
emark
dmark
on w3 'w[i].minimized = true;'
sleep 3
on w3 'w[i].minimized = false;'
sleep 2
check "effect treats minimized w3 as unmanaged (snapped mark cleared)" \
    "$(elog "Snap: minimized unmanaged window, skipping float: [^ ]*$W3U" | wc -l)" -ge 1
check "setWindowFloatingForScreen lines naming w3 (no minimize float sent)" \
    "$(dlog "setWindowFloatingForScreen: .*$W3U" | wc -l)" -eq 0
finish
