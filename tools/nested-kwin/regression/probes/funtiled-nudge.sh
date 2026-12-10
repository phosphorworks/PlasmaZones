#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# funtiled-nudge: a Wayland client that ignores a configure without a tiled state (winewayland.drv)
# fills its zone, tile or column: the effect sends the size again with a temporary KWin tile state
# and takes the KWin tile off after it. Runner: 1 output, flags US. PZ_FNUDGE_MODE picks the scene.
# Staging: ig is an untiledclient in ignore mode at 640x480, ob one in obey mode. Snap Assist off.
#   snap       COLS3. ob snapped to zone 1 gives the zone rect, then ob goes to zone 2 and ig to zone 1.
#   supersede  COLS3. ig snapped to zone 2 and, 190 ms later, to zone 3, inside the nudge's 120 ms.
#   minimized  COLS3. ig minimized and snapped to zone 1, then shown again.
#   tile       autotile:master-stack, ob and ig tiled. The tile is 631x884 at 1600x900.
#   scroll     scrolling, ob and ig in columns.
#   fixed      autotile:master-stack, ob and fx, a fixed_gtk.py client at 500x400.
# Asserts:
#   snap, minimized  ig has the rect of zone 1. minimized: no nudge while ig was minimized.
#   supersede        ig has the rect of zone 3, and KWin holds no tile for ig.
#   tile             ig fills its 631x884 tile.
#   scroll           ig is as wide as ob's column.
#   fixed            fx keeps its fixed size, and the effect nudged nothing.
# A FAIL means: the nudge did not run in that mode (tile: the autotile centering pass had centered ig
#   first), it left the KWin tile in place after a newer command (supersede), or it ran for a client
#   that cannot take the size (fixed).
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
MODE="${PZ_FNUDGE_MODE:-snap}"
kwintile() {
    jsread KTILE 'workspace.windowList().filter(function (w) { return w.caption === "'"$1"'"; }).map(function (w) { return w.tile ? "tile" : "none"; }).join()'
}
snapto() { PZ org.phosphor_works.Placement.Control.snapWindowToZone "$1" "$2" Virtual-0 >/dev/null; }
case "$MODE" in
snap | supersede | minimized)
    setting snapAssistEnabled false
    assign Virtual-0 "$COLS3"
    sleep 2
    uclient ob obey
    uclient ig ignore
    ids
    OB="ob|$(uuid ob)"
    IG="ig|$(uuid ig)"
    [ "$OB" != "ob|" ] && [ "$IG" != "ig|" ] || stage_fail "ob or ig never mapped"
    snapto "$OB" 1
    sleep 2
    Z1=$(geo ob)
    snapto "$OB" 3
    sleep 2
    Z3=$(geo ob)
    snapto "$OB" 2
    sleep 2
    echo "zone 1 $Z1 | zone 3 $Z3 | ig $(geo ig)"
    [ "$(size "$(geo ig)")" = 640x480 ] || stage_fail "ig is not at its own 640x480 before the snap"
    emark
    case "$MODE" in
    snap)
        snapto "$IG" 1
        sleep 3
        A=$(geo ig)
        echo "ig after the snap to zone 1: $A"
        check "ig has the rect of zone 1" "$(rect "$A")" = "$(rect "$Z1")"
        ;;
    supersede)
        snapto "$IG" 2
        sleep 0.19
        snapto "$IG" 3
        sleep 3
        A=$(geo ig)
        echo "ig after zone 2 and then zone 3: $A"
        check "ig has the rect of zone 3" "$(rect "$A")" = "$(rect "$Z3")"
        check "KWin tile of ig" "$(kwintile ig)" = none
        ;;
    minimized)
        on ig "w[i].minimized = true;"
        sleep 1
        snapto "$IG" 1
        sleep 2
        check "nudges while ig is minimized" "$(elog "nudging" | grep -c "$(uuid ig)")" = 0
        on ig "w[i].minimized = false;"
        sleep 3
        A=$(geo ig)
        echo "ig after it shows: $A"
        check "ig has the rect of zone 1" "$(rect "$A")" = "$(rect "$Z1")"
        ;;
    esac
    ;;
tile)
    assign Virtual-0 "autotile:master-stack"
    sleep 2
    emark
    uclient ob obey
    uclient ig ignore
    sleep 2
    ids
    [ "$(tiles Virtual-0 | cut -d' ' -f1)" = 2 ] || stage_fail "ob and ig are not both tiled"
    A=$(geo ig)
    echo "ob $(geo ob) | ig $A"
    check "ig fills its tile" "$(size "$A")" = 631x884
    ;;
scroll)
    assign Virtual-0 "scrolling:"
    sleep 2
    emark
    uclient ob obey
    uclient ig ignore
    sleep 2
    ids
    O=$(geo ob)
    A=$(geo ig)
    echo "ob $O | ig $A"
    check "ig is as wide as ob's column" "$(rect "$A" | awk '{ print $3 }')" = "$(rect "$O" | awk '{ print $3 }')"
    ;;
fixed)
    assign Virtual-0 "autotile:master-stack"
    sleep 2
    emark
    uclient ob obey
    client fixed_gtk.py fx 500 400
    sleep 3
    ids
    A=$(geo fx)
    echo "fx $A"
    check "fx keeps its fixed width" "$(rect "$A" | awk '{ print $3 }')" = 500
    check "nudges" "$(elog "nudging" | wc -l)" = 0
    ;;
*) stage_fail "unknown PZ_FNUDGE_MODE $MODE" ;;
esac
echo "== effect log"
elog "Wayland client|nudging|Centering autotile|Autotile centering|re-asserted|Canceling KWin" | sed 's/^/    /' | head -20
finish
