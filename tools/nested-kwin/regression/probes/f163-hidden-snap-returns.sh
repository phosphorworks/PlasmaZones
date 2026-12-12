#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f163-hidden-snap-returns: a window snapped on a desktop that is not in view comes back snapped
# when its monitor returns: in its zone, with its title bar still hidden (PlasmaZones#163). A
# sleeping monitor that drops its connection takes the windows away. The effect gives them their
# title bars back while they float elsewhere, and the daemon re-seats them when the monitor
# returns. The effect treats a zone apply to a window out of view as a snapping apply, whatever
# mode the desktop in view runs, so the window keeps its snapped mark.
# Runner: 2 outputs, no flags. KWin does not let a configuration change disable its last output,
#   so the probe drops the windows' output beside a second one, as #1301's probe does.
#   PZ_F163_VIEW is the mode of desktop 1 of Virtual-1, the desktop in view: snap (the default,
#   row f163-hidden-snap-returns), tile (autotile:bsp, row f163-hidden-snap-tiled-view) or
#   scroll (scrolling:, row f163-hidden-snap-scrolled-view). PZ_F163_PER_OUTPUT=1 turns on KWin's
#   per-output desktops and shows desktop 2 on Virtual-0 (row f163-hidden-snap-per-output): the
#   windows that KWin moves there are in view on Virtual-0 while desktop 2 is hidden on Virtual-1,
#   the output their zones belong to.
# Staging: two desktops, Snap Assist off, "Hide title bars" on, "Re-snap on resolution change"
#   off (the reporter's settings), Virtual-0 at scale 1.5 (smaller, as KWin's placeholder output
#   is smaller than a real monitor) and COLS3. Desktop 2 of Virtual-1 snaps (COLS3). With snap,
#   desktop 1 of Virtual-1 snaps too and s1 is snapped into its zone 1. With tile or scroll, that
#   desktop runs the mode and holds t1. s2 is snapped into zone 3 of Virtual-1 on desktop 2 while
#   desktop 2 is shown, then desktop 1 is shown. Virtual-1 is disabled (KWin moves the windows to
#   Virtual-0), enabled again (s2 is re-seated, verdict 1), and desktop 2 is shown.
# Asserts: s2 keeps its zone, has no title bar, and is at its zone's position. With snap, s1 also
#   keeps its zone and has no title bar.
# A FAIL means: the window on the desktop out of view came back with its title bar, or out of its
#   zone, while the daemon still counts it snapped, which the user sees as a lost snap.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
VIEW="${PZ_F163_VIEW:-snap}"
case "$VIEW" in
snap) VIEWMODE="$COLS3" VIEWNUM=0 ;;
tile) VIEWMODE="autotile:bsp" VIEWNUM=1 ;;
scroll) VIEWMODE="scrolling:" VIEWNUM=2 ;;
*) stage_fail "unknown PZ_F163_VIEW '$VIEW'" ;;
esac
kwjs_ok
need_outputs 2
PEROUT="${PZ_F163_PER_OUTPUT:-0}"
[ "$PEROUT" = 1 ] && per_output_desktops
# deskon OUTPUT: the desktop number OUTPUT shows
deskon() {
    jsread DON "(function () { for (var i = 0; i < workspace.screens.length; i++) { if (workspace.screens[i].name === \"$1\") { return workspace.currentDesktopForScreen(workspace.screens[i]).x11DesktopNumber; } } return 0; })()"
}
# show N: show desktop N on Virtual-1 (with per-output desktops, on that output only)
show() {
    if [ "$PEROUT" = 1 ]; then
        js "var o = null; for (var i = 0; i < workspace.screens.length; i++) { if (workspace.screens[i].name === \"Virtual-1\") { o = workspace.screens[i]; } } workspace.setCurrentDesktopForScreen(workspace.desktops[$(($1 - 1))], o);"
        sleep 2
    else
        desk "$1"
    fi
}
on_exit 'ksd output.Virtual-1.enable >/dev/null'
setting snapAssistEnabled false
setting hideWindowTitleBars true
setting keepWindowsInZonesOnResolutionChange false
newdesk 1 D2
ksd output.Virtual-0.scale.1.5
sleep 2
assign Virtual-0 "$COLS3"
assignd Virtual-1 1 "$VIEWMODE"
assignd Virtual-1 2 "$COLS3"
sleep 2
[ "$(modeof Virtual-1 1)" = "$VIEWNUM" ] || stage_fail "Virtual-1 desktop 1 does not read mode $VIEWNUM ($(modeof Virtual-1 1))"
[ "$(modeof Virtual-1 2)" = 0 ] || stage_fail "Virtual-1 desktop 2 does not read snapping ($(modeof Virtual-1 2))"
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
# placed CAPTION: open CAPTION and send it to Virtual-1
placed() {
    open "$1"
    sendto "$1" Virtual-1 || stage_fail "$1 not on Virtual-1 ($(geo "$1"))"
    ids
    [ -n "$(uuid "$1")" ] || stage_fail "$1 never mapped"
}
# snapped CAPTION ZONE: place CAPTION and snap it into ZONE of Virtual-1
snapped() {
    placed "$1"
    PZ org.phosphor_works.Placement.Control.snapWindowToZone "org.pz.plain|$(uuid "$1")" "$2" Virtual-1 >/dev/null
    sleep 2
}
FIRST=s1
if [ "$VIEW" = snap ]; then
    snapped s1 1
    S1="org.pz.plain|$(uuid s1)"
else
    FIRST=t1
    placed t1
    sleep 2
fi
show 2
snapped s2 3
S2="org.pz.plain|$(uuid s2)"
[ -n "$(zonerect "$(zoneof "$S2")")" ] || stage_fail "the daemon gives no rect for s2's zone"
[ "$(pos "$(geo s2)")" = "$(zonepos "$(zoneof "$S2")")" ] || stage_fail "s2 is not at its zone before the monitor goes ($(geo s2))"
show 1
sleep 1
if [ "$PEROUT" = 1 ]; then
    js 'var o = null; for (var i = 0; i < workspace.screens.length; i++) { if (workspace.screens[i].name === "Virtual-0") { o = workspace.screens[i]; } } workspace.setCurrentDesktopForScreen(workspace.desktops[1], o);'
    sleep 2
    [ "$(deskon Virtual-1)$(deskon Virtual-0)" = 12 ] || stage_fail "Virtual-1 and Virtual-0 do not show desktops 1 and 2 ($(deskon Virtual-1) $(deskon Virtual-0))"
fi
Z2=$(zoneof "$S2")
echo "staged: desk $(curdesk) view $VIEW | $FIRST $(geo $FIRST) | s2 $(geo s2) zone=$Z2"
case "$Z2" in "{"*"}") ;; *) stage_fail "s2 did not snap ($Z2)" ;; esac
[ "$(deskof "$(geo s2)")" = 2 ] || stage_fail "s2 is not on desktop 2"
[ "$(nbof "$(geo s2)")" = true ] || stage_fail "s2 kept its title bar while snapped"
if [ "$VIEW" = snap ]; then
    Z1=$(zoneof "$S1")
    case "$Z1" in "{"*"}") ;; *) stage_fail "s1 did not snap ($Z1)" ;; esac
    [ "$(nbof "$(geo s1)")" = true ] || stage_fail "s1 kept its title bar while snapped"
else
    if [ "$VIEW" = tile ]; then
        [ "$(tiles Virtual-1 | cut -d' ' -f1)" = 1 ] || stage_fail "Virtual-1 does not tile t1 ($(tiles Virtual-1))"
    else
        [ "$(instrip t1 Virtual-1)" = yes ] || stage_fail "t1 is not in the strip of Virtual-1"
    fi
fi

echo "== Virtual-1 disabled"
dmark
ksd output.Virtual-1.disable
sleep 4
echo "  away: $FIRST $(geo $FIRST) | s2 $(geo s2)"
[ -n "$(dlog "SnapEngine::parkOutput: .*")" ] || stage_fail "the snap engine parked nothing for Virtual-1"

echo "== Virtual-1 enabled again"
dmark
ksd output.Virtual-1.enable
sleep 6
dlog "reportOutputSettle: .*|readoptEvacuee: .*|SnapEngine::readoptParked: .*" | sed 's/org.pz.plain|//g; s/^/    /'
[ "$(verdictof "${S2##*|}")" = 1 ] || stage_fail "s2 was not re-seated (verdict $(verdictof "${S2##*|}"))"
echo "  returned: $FIRST $(geo $FIRST) | s2 $(geo s2) zone=$(zoneof "$S2")"
show 2
sleep 3
[ "$PEROUT" = 0 ] || [ "$(deskon Virtual-1)" = 2 ] || stage_fail "Virtual-1 does not show desktop 2 ($(deskon Virtual-1))"
echo "  desktop 2 shown: s2 $(geo s2) zone=$(zoneof "$S2"), zone rect $(zonerect "$Z2")"
if [ "$VIEW" = snap ]; then
    check "s1's zone after the return" "$(zoneof "$S1")" = "$Z1"
    check "s1 without a title bar after the return" "$(nbof "$(geo s1)")" = true
fi
check "s2's zone after the return" "$(zoneof "$S2")" = "$Z2"
check "s2 without a title bar once its desktop is shown" "$(nbof "$(geo s2)")" = true
check "s2 at its zone once its desktop is shown" "$(pos "$(geo s2)")" = "$(zonepos "$Z2")"
finish
