#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fown-maximize: a window the user maximizes gets a workspace of its own directly after the one it
# was on, stays maximized there, and goes back to its place when it is restored (#1201).
# Runner: 1 output, no flags. PZ_FOWN_MODE picks the placement mode of Virtual-0: snap (COLS3, the
#   default), tile (autotile:master-stack) or scroll (scrolling). scroll-desktop makes only the
#   desktop of a, b and c scroll (assignLayoutToScreenDesktop), as a rule scoped to one desktop does,
#   so the own workspace does not tile (PlasmaZones#137). As in the reporter's setup,
#   scroll-desktop turns snapping and tiling off and keeps the default layout off new desktops
#   (SuppressDefaultLayoutAssignment). tile-desktop does the same with autotile:master-stack, but
#   turns tiling on. snap-desktop does the same with COLS3, but turns snapping on. As a click on the
#   maximize button does, the -desktop modes activate b before the maximize. In the snap modes, b is
#   snapped to zone 2 of COLS3, which is not the entry zone of a crossing, before KWin maximizes it.
#   PZ_FOWN_DEST picks what the own workspace of a -desktop mode runs. none (the default) keeps
#   snapping and the default layout off, and tiling too in scroll-desktop. snap turns snapping on
#   and gives new desktops the default layout. layout gives new desktops the default layout and
#   keeps snapping off. In both, the own workspace snaps (PlasmaZones#143). tile (scroll-desktop or
#   snap-desktop) turns tiling on and gives Virtual-0 autotile:master-stack for every other desktop,
#   so the own workspace autotiles. scroll (tile-desktop or snap-desktop) gives every other desktop
#   scrolling, so the own workspace scrolls (PlasmaZones#145). snap-desktop takes only tile and
#   scroll, because PZ_FOWN_MODE=snap covers a snapping own workspace.
#   PZ_FOWN_BACKGROUND=1 activates c, not b, before the maximize of b, as a maximize from a script
#   does. The strip keeps its view on c, so b's maximized frame starts off the output
#   (PlasmaZones#144).
#   PZ_FOWN_SLOW_DAEMON=1 freezes the daemon (SIGSTOP) for 1.5 s from the moment its log says it
#   opens b's own workspace. The move and the desktop switch are sent by then, and the destination
#   strip's batch is not. So b's client answers whatever the move asked of KWin before the
#   destination maximizes b again, every run (PlasmaZones#105).
#   PZ_FOWN_CENTER (0, 1 or 2) sets Scrolling.CenterFocusedColumn in the scroll modes, and makes b
#   active before the maximize. 1 is always.
#   PZ_FOWN_TABS (scroll modes only) gives a, b and c one app id and turns on
#   Scrolling.Behavior.GroupSameAppAsTabs, so they make one tabbed column. With 1, b is the active
#   tab at the maximize. With 2, c is, and b is a hidden tab that maximizes itself, as an app can.
#   Only b may get an own workspace. A maximize of a hidden tab opened one for every tab of the
#   column (PlasmaZones#139), so only 2 reproduces that bug. The maximize takes b out of the tab
#   column, so b returns as a column of its own beside a and c.
#   PZ_FOWN_FLOAT=1 (scroll or tile only) floats b and moves it to a free spot of its own before
#   the maximize. KWin, not the engine, maximizes a floating window. The move to the own workspace
#   releases b from the origin, and its arrival there takes b's floating record. That record moved
#   b to its free spot, so b stayed maximized for KWin but did not cover the output any more.
#   After the restore, KWin's own restore geometry is the same free spot, so the check that b
#   floats again is the one that reads the daemon.
#   Two optional knobs rebuild a reporter's scene. PZ_FOWN_SCALE (default 1) is the output scale.
#   PZ_FOWN_CONFIG names a JSON file whose groups are merged into the config before the
#   own-workspace option is set.
# Staging: KWin's per-output virtual desktops on, dynamic workspaces and the
#   Workspaces.Behavior MaximizedOwnWorkspace option on (config file and reloadSettings), three
#   windows a, b and c on desktop D0, b in the middle of the order, so a return to the end would
#   show (without PZ_FOWN_TABS). Staging gate: a and c are on b's desktop D0, Virtual-0 shows D0, b
#   is in the strip in the scroll modes, and the daemon runs dynamic workspaces. With
#   PZ_FOWN_CENTER=1, the strip centers b. With PZ_FOWN_TABS, a, b and c make one column, and the
#   active window is b (1) or c (2). With 2, b is a hidden tab, parked below the output. With
#   PZ_FOWN_DEST tile or scroll, the desktop after D0 reads that mode. With snap or layout, the
#   settings that make it snap are set. With PZ_FOWN_BACKGROUND=1, c is active, and b's maximized
#   frame starts off the output at least once. In the snap modes, b is in zone 2 on D0. With
#   PZ_FOWN_FLOAT=1, b floats at its free spot and is out of the strip or the tiles.
# Asserts: b's maximize moves b to a new desktop that Virtual-0 then shows, b stays maximized there
#   and covers the output, and a and c stay on D0. The restore moves b back to D0 at the frame it
#   had before, shows D0, and the emptied desktop goes. With PZ_FOWN_CENTER=1, the strip centers b
#   again. KWin reports no un-maximize of b between its maximize and its restore. With PZ_FOWN_TABS,
#   only b opens an own workspace, and b returns as a column of its own after the column of a and c.
#   With PZ_FOWN_DEST snap or layout, the own workspace has a layout and b has no zone there. With
#   tile or scroll, the own workspace runs that mode and b is in its tiles or its strip. In the snap
#   modes, b has no zone on its own workspace, stays maximized there through a resnap, and is back in
#   its zone 2 after the restore. b is not maximized after the restore, and the return opens no own
#   workspace. With PZ_FOWN_FLOAT=1, b returns floating at its free spot.
# A FAIL means: the maximize edge did not open an own workspace, the move dropped the maximize, b's
#   frame does not cover the output on its own workspace, or the restore did not bring b back to its
#   place. With PZ_FOWN_TABS, it can also mean that a tab other than b opened an own workspace.
#   With scroll-desktop, it can also mean that the effect moved b to its free rect on the own
#   workspace, which does not tile. That move un-maximized b, and the daemon moved b back at once.
#   With PZ_FOWN_DEST snap or layout, it can mean that the daemon snapped b into a zone there. With
#   tile or scroll, that the daemon read b as not maximized there and moved it back. With
#   tile-desktop, that b came back still maximized and went to a new own workspace again. In the
#   snap modes, the state of a snapping own workspace kept b's zone, or a resnap there
#   un-maximized b or moved its frame. Or the return put b into another zone than the one it left.
#   With PZ_FOWN_BACKGROUND=1, that nothing moved b's frame onto the output there.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
cur() { jsread CUR 'workspace.currentDesktopForScreen(workspace.screens[0]).x11DesktopNumber'; }
count() { jsread CNT 'workspace.desktops.length'; }
per_output_desktops
MODE="${PZ_FOWN_MODE:-snap}"
case "$MODE" in
    snap | snap-desktop) LAYOUT="$COLS3" ;;
    tile | tile-desktop) LAYOUT="autotile:master-stack" ;;
    scroll | scroll-desktop) LAYOUT="scrolling:" ;;
    *) stage_fail "unknown PZ_FOWN_MODE $MODE" ;;
esac
CFG="$XDG_CONFIG_HOME/phosphor-works/plasmazones/config.json"
CENTER="${PZ_FOWN_CENTER:-}"
DEST="${PZ_FOWN_DEST:-none}"
case "$DEST" in none | snap | layout | tile | scroll) ;; *) stage_fail "PZ_FOWN_DEST must be none, snap, layout, tile or scroll" ;; esac
case "$MODE" in *-desktop) ;; *) [ "$DEST" = none ] || stage_fail "PZ_FOWN_DEST needs a -desktop mode" ;; esac
[ "$MODE-$DEST" != scroll-desktop-scroll ] || stage_fail "PZ_FOWN_DEST=scroll needs PZ_FOWN_MODE=tile-desktop or snap-desktop"
[ "$MODE-$DEST" != tile-desktop-tile ] || stage_fail "PZ_FOWN_DEST=tile needs PZ_FOWN_MODE=scroll-desktop or snap-desktop"
case "$MODE-$DEST" in snap-desktop-none | snap-desktop-snap | snap-desktop-layout) stage_fail "PZ_FOWN_MODE=snap-desktop needs PZ_FOWN_DEST tile or scroll" ;; esac
BACKGROUND="${PZ_FOWN_BACKGROUND:-0}"
case "$BACKGROUND" in 0 | 1) ;; *) stage_fail "PZ_FOWN_BACKGROUND must be 0 or 1" ;; esac
[ "$BACKGROUND" = 0 ] || [ "${MODE#scroll}" != "$MODE" ] || stage_fail "PZ_FOWN_BACKGROUND needs a scroll mode"
[ "$BACKGROUND" = 0 ] || [ -z "$CENTER" ] || stage_fail "PZ_FOWN_BACKGROUND and PZ_FOWN_CENTER do not go together"
case "$CENTER" in "" | 0 | 1 | 2) ;; *) stage_fail "PZ_FOWN_CENTER must be 0, 1 or 2" ;; esac
[ -z "$CENTER" ] || [ "${MODE#scroll}" != "$MODE" ] || stage_fail "PZ_FOWN_CENTER needs a scroll mode"
TABS="${PZ_FOWN_TABS:-0}"
case "$TABS" in 0 | 1 | 2) ;; *) stage_fail "PZ_FOWN_TABS must be 0, 1 or 2" ;; esac
[ "$TABS" = 0 ] || [ "${MODE#scroll}" != "$MODE" ] || stage_fail "PZ_FOWN_TABS needs a scroll mode"
[ "$TABS" = 0 ] || [ "$BACKGROUND" = 0 ] || stage_fail "PZ_FOWN_TABS and PZ_FOWN_BACKGROUND do not go together"
[ "$TABS" = 0 ] || [ "$DEST" = none ] || stage_fail "PZ_FOWN_TABS and PZ_FOWN_DEST do not go together"
FLOAT="${PZ_FOWN_FLOAT:-0}"
case "$FLOAT" in 0 | 1) ;; *) stage_fail "PZ_FOWN_FLOAT must be 0 or 1" ;; esac
case "$FLOAT-$MODE" in 0-* | 1-scroll | 1-tile) ;; *) stage_fail "PZ_FOWN_FLOAT needs PZ_FOWN_MODE scroll or tile" ;; esac
[ "$FLOAT" = 0 ] || { [ "$TABS" = 0 ] && [ "$BACKGROUND" = 0 ] && [ -z "$CENTER" ]; } \
    || stage_fail "PZ_FOWN_FLOAT does not go with PZ_FOWN_TABS, PZ_FOWN_BACKGROUND or PZ_FOWN_CENTER"
python3 -I - "$CFG" "${PZ_FOWN_CONFIG:-}" "$MODE" "$CENTER" "$TABS" "$DEST" <<'PYEOF' || stage_fail "could not write the config"
import json, os, sys
path, extra, mode, center, tabs, dest = sys.argv[1:7]
data = json.load(open(path)) if os.path.exists(path) else {}
if mode.endswith("-desktop"):
    data.setdefault("Snapping", {})["Enabled"] = dest == "snap" or mode == "snap-desktop"
    data.setdefault("Tiling", {})["Enabled"] = dest == "tile" or mode == "tile-desktop"
    handling = data["Snapping"].setdefault("Behavior", {}).setdefault("WindowHandling", {})
    handling["SuppressDefaultLayoutAssignment"] = dest not in ("snap", "layout")
def merge(into, add):
    for key, value in add.items():
        if isinstance(value, dict) and isinstance(into.get(key), dict):
            merge(into[key], value)
        else:
            into[key] = value
if extra:
    merge(data, json.load(open(extra)))
if center:
    data.setdefault("Scrolling", {})["CenterFocusedColumn"] = int(center)
if tabs != "0":
    data.setdefault("Scrolling", {}).setdefault("Behavior", {})["GroupSameAppAsTabs"] = True
behavior = data.setdefault("Workspaces", {}).setdefault("Behavior", {})
behavior["Enabled"] = True
behavior["MaximizedOwnWorkspace"] = True
os.makedirs(os.path.dirname(path), exist_ok=True)
json.dump(data, open(path, "w"), indent=4)
PYEOF
SCALE="${PZ_FOWN_SCALE:-1}"
if [ "$SCALE" != 1 ]; then
    on_exit 'ksd output.Virtual-0.scale.1 >/dev/null'
    read -r _ _ OW _ <<< "$(scr Virtual-0)"
    WANTW=$(awk -v w="$OW" -v s="$SCALE" 'BEGIN { printf "%d", w / s + 0.5 }')
    ksd "output.Virtual-0.scale.$SCALE"
    for _ in $(seq 10); do
        sleep 1
        SCR=$(screens)
        read -r _ _ OW _ <<< "$(scr Virtual-0)"
        [ "$OW" = "$WANTW" ] && break
    done
    [ "$OW" = "$WANTW" ] || stage_fail "Virtual-0 is not $WANTW logical px wide at scale $SCALE (${OW})"
    echo "Virtual-0 is ${OW} logical px wide at scale $SCALE"
fi
dmark
PZ org.phosphor_works.Placement.Settings.reloadSettings >/dev/null
sleep 3
dlog "dynamic workspaces active" | grep -q . || stage_fail "the daemon did not start dynamic workspaces"
setting snapAssistEnabled false
if [ "${MODE%-desktop}" != "$MODE" ]; then
    # With PZ_FOWN_DEST tile or scroll, every other desktop of Virtual-0, the own workspace too,
    # autotiles or scrolls.
    [ "$DEST" != tile ] || assign Virtual-0 "autotile:master-stack"
    [ "$DEST" != scroll ] || assign Virtual-0 "scrolling:"
    assignd Virtual-0 "$(cur)" "$LAYOUT"
else
    assign Virtual-0 "$LAYOUT"
fi
sleep 1.5
# Each window has its own app id, so GroupSameAppAsTabs in a reporter's config makes no tab
# group. With PZ_FOWN_TABS, they share one app id, so they make one.
if [ "$TABS" != 0 ]; then
    openapp a org.pzr.fown.tabs
    openapp b org.pzr.fown.tabs
    openapp c org.pzr.fown.tabs
else
    openapp a org.pzr.fown.a
    openapp b org.pzr.fown.b
    openapp c org.pzr.fown.c
fi
sleep 2
D0=$(deskof "$(geo b)")
B0=$(geo b)
C0=$(geo c)
# A strip's frames move with its view, so on scrolling the place is the column order.
place0() { if [ "${MODE#scroll}" != "$MODE" ]; then striporder Virtual-0; else echo "$(rect "$B0") | $(rect "$C0")"; fi; }
placenow() { if [ "${MODE#scroll}" != "$MODE" ]; then striporder Virtual-0; else echo "$(rect "$(geo b)") | $(rect "$(geo c)")"; fi; }
ids
# A snapping origin: b sits in zone 2 of COLS3, a zone that is not the entry zone of a crossing.
if [ "${MODE#snap}" != "$MODE" ]; then
    PZ org.phosphor_works.Placement.Control.snapWindowToZone "org.pzr.fown.b|$(uuid b)" 2 Virtual-0 >/dev/null
    sleep 1.5
    B0=$(geo b)
fi
P0=$(place0)
# The places that the restore must give: the places before, except with PZ_FOWN_TABS (see below).
PWANT=$P0
echo "places before: $P0"
echo "mode $MODE | a $(geo a) | b $B0 | Virtual-0 shows $(cur) | desktops $(count)"
[ "$(deskof "$(geo a)")" = "$D0" ] && [ "$(deskof "$(geo c)")" = "$D0" ] || stage_fail "a, b and c are not on one desktop"
[ "$(cur)" = "$D0" ] || stage_fail "Virtual-0 does not show the desktop of a and b"
N0=$(count)
[ "${MODE#scroll}" = "$MODE" ] || [ "$(instrip b)" = yes ] || stage_fail "b is not in the strip of Virtual-0 on D0"
[ -n "$(uuid b)" ] || stage_fail "the log names no id for b"
BID="org.pzr.fown.b|$(uuid b)"
# A snapping origin: b is in a zone, which the return must give back.
Z0=""
if [ "${MODE#snap}" != "$MODE" ]; then
    Z0=$(zoneof "$BID")
    [ "$Z0" = "$(zoneid "$COLS3" 2)" ] || stage_fail "b is not in zone 2 on D0: '$Z0'"
    echo "b is in zone $Z0"
fi
# The daemon must run what PZ_FOWN_DEST asks of the own workspace. A tiling own workspace is the
# desktop directly after D0, which must already read its mode (1 autotile, 2 scrolling). A
# snapping one shows only in the settings that make it snap.
dsetting() { PZ org.phosphor_works.Placement.Settings.getSetting "$1"; }
case "$DEST" in
    tile | scroll)
        WANTMODE=1
        [ "$DEST" = tile ] || WANTMODE=2
        NEXTMODE=$(modeof Virtual-0 $((D0 + 1)))
        [ "$NEXTMODE" = "$WANTMODE" ] || stage_fail "desktop $((D0 + 1)) reads mode $NEXTMODE, not $WANTMODE"
        ;;
    snap) [ "$(dsetting snappingEnabled)" = true ] || stage_fail "snapping is not on" ;;
    layout)
        [ "$(dsetting suppressDefaultLayoutAssignment)" = false ] \
            || stage_fail "new desktops get no default layout"
        ;;
esac
if [ "$FLOAT" = 1 ]; then
    # A free spot that no tile of a and c has, so a move back to it shows.
    floatkey b
    [ "$(floating "$BID")" = true ] || stage_fail "b does not float"
    place b 40 60
    B0=$(geo b)
    C0=$(geo c)
    P0=$(place0)
    PWANT=$P0
    echo "b floats at $B0, places before: $P0"
    [ "$(rect "$B0" | cut -d' ' -f1-2)" = "40 60" ] || stage_fail "b did not move to its free spot: $B0"
    if [ "$MODE" = scroll ]; then
        [ "$(instrip b)" = no ] || stage_fail "the floating b is still in the strip"
    else
        tileorder Virtual-0 | tr ' ' '\n' | grep -qx b && stage_fail "the floating b is still in the tiles"
    fi
fi

# Every maximize change of b, so a drop during the move shows even when the end state is right.
HOOK="$NEST/fown-hook.js"
on_exit 'qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript "$HOOK" >/dev/null 2>&1; rm -f "$HOOK"'
printf '%s\n' 'const ws = workspace.windowList(); for (var i = 0; i < ws.length; i++) { if (ws[i].caption === "b") { const w = ws[i]; w.maximizedChanged.connect(function () { print("FOWNMAX " + w.maximizeMode); }); w.frameGeometryChanged.connect(function () { print("FOWNGEO " + w.maximizeMode + " " + w.frameGeometry.x); }); } }' > "$HOOK"
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript "$HOOK" >/dev/null
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.start >/dev/null 2>&1
sleep 0.7

if [ "$BACKGROUND" = 1 ]; then
    activate c 1.5
    echo "  c is active, b $(geo b)"
    [ "$(activecap)" = c ] || stage_fail "c is not the active window, so b is not maximized in the background"
elif [ "${MODE%-desktop}" != "$MODE" ] || [ -n "$CENTER" ] || [ "$TABS" = 1 ]; then
    activate b 1.5
fi
if [ "$TABS" = 2 ]; then
    activate c 1.5
fi
if [ "$TABS" != 0 ]; then
    # One column: striporder joins the tiles of a column with + and the columns with |.
    COL0=$(striporder Virtual-0)
    [ "$(echo "$COL0" | tr '+' '\n' | sort | tr '\n' ' ')" = "a b c " ] \
        || stage_fail "a, b and c do not make one tabbed column: $COL0"
    echo "tab column before: $COL0"
    if [ "$TABS" = 1 ]; then WANT=b; else WANT=c; fi
    [ "$(activecap)" = "$WANT" ] || stage_fail "the active tab is $(activecap), not $WANT"
    if [ "$TABS" = 2 ]; then
        # The strip parks a tab that its column does not show below the output.
        SCR=$(screens)
        BY=$(rect "$(geo b)" | cut -d' ' -f2)
        OB=$(scr Virtual-0 | awk '{ print $2 + $4 }')
        [ -n "$BY" ] && [ -n "$OB" ] && [ "$BY" -ge "$OB" ] \
            || stage_fail "b is not a hidden tab: its frame starts at y $BY, above the output bottom $OB"
    fi
    # The maximize takes b out of its tab column, as it does with no own workspace, so b comes back
    # as a column of its own after the column of the other tabs.
    PWANT="$(echo "$COL0" | tr '+' '\n' | grep -vx b | paste -sd+) | b"
    echo "places after the restore: $PWANT"
fi
if [ "$CENTER" = 1 ]; then
    [ "$(centered "$(geo b)" Virtual-0)" = yes ] || stage_fail "the strip does not center the active b"
fi
echo "== user maximize of b"
emark
dmark
if [ "${PZ_FOWN_SLOW_DAEMON:-0}" = 1 ]; then
    SLOWPID=$(dpid) || stage_fail "no gated nested daemon pid to slow down"
    on_exit "kill -CONT $SLOWPID 2>/dev/null"
    # tail -F wakes on the write itself (inotify), well inside the daemon's round trip to the effect.
    SLOWFIFO="$NEST/fown-slow.fifo"
    rm -f "$SLOWFIFO"
    mkfifo "$SLOWFIFO"
    tail -n0 -F "$NEST/daemon.log" > "$SLOWFIFO" 2>/dev/null &
    SLOWTAIL=$!
    on_exit "kill $SLOWTAIL 2>/dev/null; rm -f $SLOWFIFO"
    (
        while IFS= read -r line; do
            case "$line" in
                *"opening own workspace"*)
                    kill -STOP "$SLOWPID"
                    sleep 1.5
                    kill -CONT "$SLOWPID"
                    echo "  the daemon was frozen for 1.5 s after it opened the own workspace" >&2
                    break
                    ;;
            esac
        done < "$SLOWFIFO"
    ) &
    SLOWWATCH=$!
    on_exit "kill $SLOWWATCH 2>/dev/null"
fi
on b 'w[i].setMaximize(true, true);'
sleep 4
M=$(geo b)
dlog "opening own workspace.*|closing own workspace.*" | sed 's/^/    /'
echo "  b $M | a $(geo a) | Virtual-0 shows $(cur) | desktops $(count)"
check "own workspace opened" "$(dlog 'opening own workspace' | wc -l)" -ge 1
if [ "$TABS" != 0 ]; then
    check "only b opened an own workspace" "$(dlog 'opening own workspace' | wc -l)" -eq 1
fi
check "b on another desktop" "$(deskof "$M")" != "$D0"
check "Virtual-0 shows b's desktop" "$(cur)" = "$(deskof "$M")"
check "b still maximized there" "$(maxof "$M")" = 3
SCR=$(screens)
check "b covers the output" "$(echo "$(rect "$M") $(scr Virtual-0)" | awk '{ d = 0; for (i = 1; i <= 4; i++) { x = $i - $(i + 4); if (x < -2 || x > 2) d = 1 } print d ? "no" : "yes" }')" = yes
if [ "$BACKGROUND" = 1 ]; then
    # The scene of PlasmaZones#144: b's maximized frame started off the output (x < 0).
    elog 'FOWNGEO 3 -[0-9]+' | grep -q . || stage_fail "b's maximized frame never started off the output"
fi
if [ "$MODE" = scroll-desktop ] && [ "$DEST" != tile ]; then
    check "the own workspace has no strip" "$(striporder Virtual-0)" = "(empty)"
fi
case "$DEST" in
    snap | layout)
        LAYOUTM=$(layoutof Virtual-0 "$(deskof "$M")")
        case "$LAYOUTM" in "{"*"}") ;; *) stage_fail "the own workspace has no layout: $LAYOUTM" ;; esac
        check "b has no zone there" "$(zoneof "$BID")" = ""
        ;;
    tile | scroll)
        check "the own workspace runs the mode of PZ_FOWN_DEST" "$(modeof Virtual-0 "$(deskof "$M")")" = "$WANTMODE"
        if [ "$DEST" = scroll ]; then
            check "b is in the strip there" "$(instrip b)" = yes
        else
            check "b is in the tiles there" "$(tileorder Virtual-0)" = b
        fi
        ;;
esac
if [ -n "$Z0" ]; then
    # The zone that b left waits for its return. On a snapping own workspace, the state there must
    # not keep it (PlasmaZones#143).
    check "b has no zone on its own workspace" "$(zoneof "$BID")" = ""
    # A resnap (a layout edit or a gap change asks for one) must leave the maximized b alone.
    PZ org.phosphor_works.Placement.Snap.resnapCurrentAssignments "" >/dev/null
    sleep 2
    check "b still maximized after a resnap" "$(maxof "$(geo b)")" = 3
    check "b still covers the output after a resnap" "$(rect "$(geo b)")" = "$(rect "$M")"
fi
check "a stays on D0" "$(deskof "$(geo a)")" = "$D0"
check "c stays on D0" "$(deskof "$(geo c)")" = "$D0"

echo "  maximize changes of b: $(elog 'FOWNMAX [0-9]+' | tr '\n' ' ')"
check "b never unmaximized during the move" "$(elog 'FOWNMAX 0' | wc -l)" -eq 0

echo "== user restore of b"
dmark
emark
on b 'w[i].setMaximize(false, false);'
sleep 4
R=$(geo b)
dlog "closing own workspace.*" | sed 's/^/    /'
echo "  b $R | Virtual-0 shows $(cur) | desktops $(count)"
check "own workspace closed" "$(dlog 'closing own workspace' | wc -l)" -ge 1
check "b back on D0" "$(deskof "$R")" = "$D0"
check "Virtual-0 shows D0 again" "$(cur)" = "$D0"
check "b and c at their expected places" "$(placenow)" = "$PWANT"
[ -z "$Z0" ] || check "b back in its zone" "$(zoneof "$BID")" = "$Z0"
if [ "$CENTER" = 1 ]; then
    check "the strip centers b again" "$(centered "$R" Virtual-0)" = yes
fi
check "the emptied desktop is gone" "$(count)" -eq "$N0"
check "b not maximized after the restore" "$(maxof "$R")" = 0
if [ "$FLOAT" = 1 ]; then
    check "b floats again after the restore" "$(floating "$BID")" = true
    check "b back at its free spot" "$(rect "$R")" = "$(rect "$B0")"
fi
check "no own workspace opened on the return" "$(dlog 'opening own workspace' | wc -l)" -eq 0
# The return activates b, and the daemon names it by its full id: the effect finds no window by a
# bare instance id.
check "the effect found the window the return activates" \
    "$(elog 'slotActivateWindowRequested: window not found' | wc -l)" -eq 0
finish
