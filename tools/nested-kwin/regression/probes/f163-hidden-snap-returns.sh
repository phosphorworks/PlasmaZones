#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f163-hidden-snap-returns: a window snapped on a desktop that is not in view comes back snapped
# when its monitor returns: in its zone, with its title bar still hidden (PlasmaZones#163). A
# sleeping monitor that drops its connection takes the windows away. The effect gives them their
# title bars back while they float elsewhere, and the daemon re-seats them when the monitor
# returns.
# Runner: 2 outputs, no flags. KWin does not let a configuration change disable its last output,
#   so the probe drops the windows' output beside a second one, as #1301's probe does.
# Staging: two desktops, Snap Assist off, "Hide title bars" on, "Re-snap on resolution change"
#   off (the reporter's settings), Virtual-0 at scale 1.5 (smaller, as KWin's placeholder output
#   is smaller than a real monitor), Virtual-0 and Virtual-1 COLS3. s1 snapped into zone 1 of
#   Virtual-1 on desktop 1. s2 snapped into zone 3 of Virtual-1 on desktop 2 while desktop 2 is
#   shown, then desktop 1 is shown. Virtual-1 is disabled (KWin moves both windows to Virtual-0),
#   enabled again (KWin returns them untouched, verdict 1), and desktop 2 is shown.
# Asserts: s1 and s2 keep their zones and have no title bar, and s2 is at its zone's position.
# A FAIL means: the window on the desktop out of view came back with its title bar and out of its
#   zone while the daemon still counts it snapped, which the user sees as a lost snap.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
need_outputs 2
on_exit 'ksd output.Virtual-1.enable >/dev/null'
setting snapAssistEnabled false
setting hideWindowTitleBars true
setting keepWindowsInZonesOnResolutionChange false
newdesk 1 D2
ksd output.Virtual-0.scale.1.5
sleep 2
assign Virtual-0 "$COLS3"
assign Virtual-1 "$COLS3"
sleep 2
# zonerect ZONE: the zone's rect on Virtual-1 now, as "x y w h", or nothing when the daemon
# gives none
zonerect() {
    local out
    out=$(qdbus6 --literal org.phosphor_works.Placement /org/phosphor_works/Placement \
        org.phosphor_works.Placement.WindowTracking.getZoneGeometryForScreen "$1" Virtual-1 2>&1)
    case "$out" in *"(iiii)"*) ;; *) return ;; esac
    out=$(printf '%s' "$out" | sed 's/.*(iiii)//' | grep -o '[0-9-]\+' | head -4 | tr '\n' ' ' | sed 's/ $//')
    [ "$out" = "0 0 0 0" ] || printf '%s' "$out"
}
# zonepos ZONE: the top-left corner of the zone's rect, as "x y". The test client can stop a few
# pixels short of the zone's size, so the probe compares positions.
zonepos() { zonerect "$1" | cut -d' ' -f1-2; }
# pos GEO: the top-left corner of a window, as "x y"
pos() { rect "$1" | cut -d' ' -f1-2; }
# snapped CAPTION ZONE: open CAPTION, send it to Virtual-1 and snap it into ZONE there
snapped() {
    open "$1"
    sendto "$1" Virtual-1 || stage_fail "$1 not on Virtual-1 ($(geo "$1"))"
    ids
    [ -n "$(uuid "$1")" ] || stage_fail "$1 never mapped"
    PZ org.phosphor_works.Placement.Control.snapWindowToZone "org.pz.plain|$(uuid "$1")" "$2" Virtual-1 >/dev/null
    sleep 2
}
snapped s1 1
S1="org.pz.plain|$(uuid s1)"
desk 2
snapped s2 3
S2="org.pz.plain|$(uuid s2)"
[ -n "$(zonerect "$(zoneof "$S2")")" ] || stage_fail "the daemon gives no rect for s2's zone"
[ "$(pos "$(geo s2)")" = "$(zonepos "$(zoneof "$S2")")" ] || stage_fail "s2 is not at its zone before the monitor goes ($(geo s2))"
desk 1
sleep 1
Z1=$(zoneof "$S1")
Z2=$(zoneof "$S2")
echo "staged: desk $(curdesk) | s1 $(geo s1) zone=$Z1 | s2 $(geo s2) zone=$Z2"
case "$Z1$Z2" in "{"*"}{"*"}") ;; *) stage_fail "s1 or s2 did not snap ($Z1 $Z2)" ;; esac
[ "$(deskof "$(geo s2)")" = 2 ] || stage_fail "s2 is not on desktop 2"
[ "$(nbof "$(geo s1)")$(nbof "$(geo s2)")" = truetrue ] || stage_fail "a snapped window kept its title bar"

echo "== Virtual-1 disabled"
dmark
ksd output.Virtual-1.disable
sleep 4
echo "  away: s1 $(geo s1) | s2 $(geo s2)"
[ -n "$(dlog "SnapEngine::parkOutput: .*")" ] || stage_fail "the snap engine parked nothing for Virtual-1"

echo "== Virtual-1 enabled again"
dmark
ksd output.Virtual-1.enable
sleep 6
dlog "reportOutputSettle: .*|readoptEvacuee: .*|SnapEngine::readoptParked: .*" | sed 's/org.pz.plain|//g; s/^/    /'
[ "$(verdictof "${S2##*|}")" = 1 ] || stage_fail "s2 was not re-seated (verdict $(verdictof "${S2##*|}"))"
echo "  returned: s1 $(geo s1) zone=$(zoneof "$S1") | s2 $(geo s2) zone=$(zoneof "$S2")"
desk 2
sleep 3
echo "  desktop 2 shown: s2 $(geo s2) zone=$(zoneof "$S2"), zone rect $(zonerect "$Z2")"
check "s1's zone after the return" "$(zoneof "$S1")" = "$Z1"
check "s2's zone after the return" "$(zoneof "$S2")" = "$Z2"
check "s1 without a title bar after the return" "$(nbof "$(geo s1)")" = true
check "s2 without a title bar once its desktop is shown" "$(nbof "$(geo s2)")" = true
check "s2 at its zone once its desktop is shown" "$(pos "$(geo s2)")" = "$(zonepos "$Z2")"
finish
