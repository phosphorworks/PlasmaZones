#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fown-maximize: a window the user maximizes gets a workspace of its own directly after the one it
# was on, stays maximized there, and goes back to its place when it is restored (#1201).
# Runner: 1 output, no flags. PZ_FOWN_MODE picks the placement mode of Virtual-0: snap (COLS3, the
#   default), tile (autotile:master-stack) or scroll (scrolling). scroll-desktop makes only the
#   desktop of a, b and c scroll (assignLayoutToScreenDesktop), as a rule scoped to one desktop does,
#   so the own workspace does not tile (PlasmaZones#137). As in the reporter's setup, it turns
#   snapping and tiling off and keeps the default layout off new desktops
#   (SuppressDefaultLayoutAssignment). As a click on the maximize button does, it activates b before
#   the maximize. With snapping on, the daemon snaps b into a zone on the own workspace
#   (PlasmaZones#143). With tiling on, the own workspace autotiles and the daemon reads b as not
#   maximized (PlasmaZones#145). So this mode keeps both off.
#   PZ_FOWN_SLOW_DAEMON=1 freezes the daemon (SIGSTOP) for 1.5 s from the moment its log says it
#   opens b's own workspace. The move and the desktop switch are sent by then, and the destination
#   strip's batch is not. So b's client answers whatever the move asked of KWin before the
#   destination maximizes b again, every run (PlasmaZones#105).
#   PZ_FOWN_CENTER (0, 1 or 2) sets Scrolling.CenterFocusedColumn in the scroll modes, and makes b
#   active before the maximize. 1 is always.
#   Two optional knobs rebuild a reporter's scene. PZ_FOWN_SCALE (default 1) is the output scale.
#   PZ_FOWN_CONFIG names a JSON file whose groups are merged into the config before the
#   own-workspace option is set.
# Staging: KWin's per-output virtual desktops on, dynamic workspaces and the
#   Workspaces.Behavior MaximizedOwnWorkspace option on (config file and reloadSettings), three
#   windows a, b and c on desktop D0, b in the middle of the order, so a return to the end would
#   show. Staging gate: a and c are on b's desktop D0, Virtual-0 shows D0, b is in the strip in the
#   scroll modes, and the daemon runs dynamic workspaces. With PZ_FOWN_CENTER=1, the strip centers b.
# Asserts: b's maximize moves b to a new desktop that Virtual-0 then shows, b stays maximized there
#   and covers the output, and a and c stay on D0. The restore moves b back to D0 at the frame it
#   had before, shows D0, and the emptied desktop goes. With PZ_FOWN_CENTER=1, the strip centers b
#   again. KWin reports no un-maximize of b between its maximize and its restore.
# A FAIL means: the maximize edge did not open an own workspace, the move dropped the maximize, b's
#   frame does not cover the output on its own workspace, or the restore did not bring b back to its
#   place. With scroll-desktop, it can also mean that the effect moved b to its free rect on the own
#   workspace, which does not tile. That move un-maximized b, and the daemon moved b back at once.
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
    snap) LAYOUT="$COLS3" ;;
    tile) LAYOUT="autotile:master-stack" ;;
    scroll | scroll-desktop) LAYOUT="scrolling:" ;;
    *) stage_fail "unknown PZ_FOWN_MODE $MODE" ;;
esac
CFG="$XDG_CONFIG_HOME/phosphor-works/plasmazones/config.json"
CENTER="${PZ_FOWN_CENTER:-}"
case "$CENTER" in "" | 0 | 1 | 2) ;; *) stage_fail "PZ_FOWN_CENTER must be 0, 1 or 2" ;; esac
[ -z "$CENTER" ] || [ "${MODE#scroll}" != "$MODE" ] || stage_fail "PZ_FOWN_CENTER needs a scroll mode"
python3 -I - "$CFG" "${PZ_FOWN_CONFIG:-}" "$MODE" "$CENTER" <<'PYEOF' || stage_fail "could not write the config"
import json, os, sys
path, extra, mode, center = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
data = json.load(open(path)) if os.path.exists(path) else {}
if mode == "scroll-desktop":
    data.setdefault("Snapping", {})["Enabled"] = False
    data.setdefault("Tiling", {})["Enabled"] = False
    data["Snapping"].setdefault("Behavior", {}).setdefault("WindowHandling", {})["SuppressDefaultLayoutAssignment"] = True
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
if [ "$MODE" = scroll-desktop ]; then
    assignd Virtual-0 "$(cur)" "$LAYOUT"
else
    assign Virtual-0 "$LAYOUT"
fi
sleep 1.5
# Each window has its own app id, so "Group same app as tabs" in a reporter's config makes no tab group.
openapp a org.pzr.fown.a
openapp b org.pzr.fown.b
openapp c org.pzr.fown.c
sleep 2
D0=$(deskof "$(geo b)")
B0=$(geo b)
C0=$(geo c)
# A strip's frames move with its view, so on scrolling the place is the column order.
place0() { if [ "${MODE#scroll}" != "$MODE" ]; then striporder Virtual-0; else echo "$(rect "$B0") | $(rect "$C0")"; fi; }
placenow() { if [ "${MODE#scroll}" != "$MODE" ]; then striporder Virtual-0; else echo "$(rect "$(geo b)") | $(rect "$(geo c)")"; fi; }
ids
P0=$(place0)
echo "places before: $P0"
echo "mode $MODE | a $(geo a) | b $B0 | Virtual-0 shows $(cur) | desktops $(count)"
[ "$(deskof "$(geo a)")" = "$D0" ] && [ "$(deskof "$(geo c)")" = "$D0" ] || stage_fail "a, b and c are not on one desktop"
[ "$(cur)" = "$D0" ] || stage_fail "Virtual-0 does not show the desktop of a and b"
N0=$(count)
[ "${MODE#scroll}" = "$MODE" ] || [ "$(instrip b)" = yes ] || stage_fail "b is not in the strip of Virtual-0 on D0"

# Every maximize change of b, so a drop during the move shows even when the end state is right.
HOOK="$NEST/fown-hook.js"
on_exit 'qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript "$HOOK" >/dev/null 2>&1; rm -f "$HOOK"'
printf '%s\n' 'const ws = workspace.windowList(); for (var i = 0; i < ws.length; i++) { if (ws[i].caption === "b") { const w = ws[i]; w.maximizedChanged.connect(function () { print("FOWNMAX " + w.maximizeMode); }); } }' > "$HOOK"
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript "$HOOK" >/dev/null
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.start >/dev/null 2>&1
sleep 0.7

if [ "$MODE" = scroll-desktop ] || [ -n "$CENTER" ]; then
    activate b 1.5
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
check "b on another desktop" "$(deskof "$M")" != "$D0"
check "Virtual-0 shows b's desktop" "$(cur)" = "$(deskof "$M")"
check "b still maximized there" "$(maxof "$M")" = 3
SCR=$(screens)
check "b covers the output" "$(echo "$(rect "$M") $(scr Virtual-0)" | awk '{ d = 0; for (i = 1; i <= 4; i++) { x = $i - $(i + 4); if (x < -2 || x > 2) d = 1 } print d ? "no" : "yes" }')" = yes
if [ "$MODE" = scroll-desktop ]; then
    check "the own workspace has no strip" "$(striporder Virtual-0)" = "(empty)"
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
check "b and c back at their places" "$(placenow)" = "$P0"
if [ "$CENTER" = 1 ]; then
    check "the strip centers b again" "$(centered "$R" Virtual-0)" = yes
fi
check "the emptied desktop is gone" "$(count)" -eq "$N0"
# The return activates b, and the daemon names it by its full id: the effect finds no window by a
# bare instance id.
check "the effect found the window the return activates" \
    "$(elog 'slotActivateWindowRequested: window not found' | wc -l)" -eq 0
finish
