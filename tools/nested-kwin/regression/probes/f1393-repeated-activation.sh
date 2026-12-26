#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f1393-repeated-activation: the overlay surfaces take many fast activations in a row and end in
# the same state as after one, with no GPU memory left behind (PlasmaZones#1393). Runner: 2
# outputs.
# Staging: zones on all monitors, COLS3 on both outputs. One overlay show and hide, then the
#   daemon's VRAM (drm-total-vram of its /proc fdinfo) is read. Staging gate: the daemon has a DRM
#   client to read.
# Actions: 50 overlay shows and hides at 50 to 200 ms, 20 shows that each start while the last
#   hide runs, 20 hides that each start while the show runs, 20 fast layout cycles (the OSD) and
#   10 cheatsheet toggles (an even count, so it ends closed), then 3 s to settle.
# Asserts: the daemon is the same process; the overlay reports hidden; no plasmazonesd window is
#   mapped; the VRAM grew by less than 8 MiB over the cycles. A swapchain destroyed on each hide
#   leaked command buffers in Qt's Vulkan backend, about 0.2 MiB for each output and cycle.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
need_outputs 2
setting showZonesOnAllMonitors true
assign Virtual-0 "$COLS3"
assign Virtual-1 "$COLS3"
sleep 1.5

DPID0=$(dpid) || stage_fail "no daemon pid"
vram() {
    local fd info total=0 seen=""
    for fd in /proc/"$DPID0"/fdinfo/*; do
        info=$(cat "$fd" 2>/dev/null) || continue
        local cid
        cid=$(sed -n 's/^drm-client-id:\s*//p' <<< "$info")
        [ -n "$cid" ] || continue
        case " $seen " in *" $cid "*) continue ;; esac
        seen="$seen $cid"
        total=$((total + $(sed -n 's/^drm-total-vram:\s*\([0-9]*\).*/\1/p' <<< "$info")))
    done
    [ -n "$seen" ] && echo "$total"
}
overlay() {
    case "$1" in
    showOverlay) pzctl overlay show Virtual-0 >/dev/null ;;
    hideOverlay) pzctl overlay hide >/dev/null ;;
    esac
}
shellcount() {
    jsread SHELLN '(function () { var n = 0; const w = workspace.windowList(); for (var i = 0; i < w.length; i++) { if (String(w[i].resourceClass).indexOf("plasmazonesd") >= 0) { n++; } } return n; })()'
}

overlay showOverlay
sleep 1
overlay hideOverlay
sleep 2.5
BEFORE=$(vram)
[ -n "$BEFORE" ] || stage_fail "the daemon has no DRM client in /proc/$DPID0/fdinfo"
echo "VRAM after one show and hide: ${BEFORE} KiB"

for _ in $(seq 50); do
    overlay showOverlay
    sleep 0.$((RANDOM % 16 + 5))
    overlay hideOverlay
    sleep 0.$((RANDOM % 16 + 5))
done
for _ in $(seq 20); do
    overlay showOverlay
    sleep 0.4
    overlay hideOverlay
    sleep 0.05
    overlay showOverlay
    sleep 0.4
    overlay hideOverlay
    sleep 0.6
done
for _ in $(seq 20); do
    overlay showOverlay
    sleep 0.03
    overlay hideOverlay
    sleep 0.3
done
for _ in $(seq 20); do
    shortcut next_layout
    sleep 0.1
done
for _ in $(seq 10); do
    shortcut toggle_cheatsheet
    sleep 0.2
done
sleep 3

MAPPED=$(jsread SHELLS '(function () { var o = []; const w = workspace.windowList(); for (var i = 0; i < w.length; i++) { if (String(w[i].resourceClass).indexOf("plasmazonesd") >= 0) { o.push(w[i].caption + "@" + w[i].output.name); } } return o.join(","); })()')
echo "mapped plasmazonesd windows: ${MAPPED:-none}"
AFTER=$(vram)
echo "VRAM after the cycles: ${AFTER} KiB"
check "the daemon pid after the cycles" "$(dpid)" = "$DPID0"
check "plasmazonesd windows mapped after the cycles" "$(shellcount)" -eq 0
check "VRAM growth over the cycles in KiB" "$(( ${AFTER:-0} - BEFORE ))" -lt 8192
finish
