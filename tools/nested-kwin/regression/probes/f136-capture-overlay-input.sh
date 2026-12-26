#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f136-capture-overlay-input: a Spectacle region recording neither moves the screen to a workspace
# of its own nor leaves the desktop or the tab pills unable to take a click (PlasmaZones#136).
# Spectacle's region selector is a frameless fullscreen window with the tag "region-editor". Once
# the region is chosen, the recording keeps an input-transparent frame over every desktop.
# Runner: 1 output, flag F. PZ_F136_MODE picks the placement mode of Virtual-0: scroll (the
# default) or snap. Needs spectacle on PATH. Spectacle runs with HOME and TMPDIR in the nested
# session, so its recording stays there.
# Staging: KWin's per-output virtual desktops on, dynamic workspaces with the fullscreen, maximized
#   and borderless own-workspace options on, same-app windows grouped as tabs, the buttonlog
#   window w, the window c and two windows of one app (a and b) on D0. Staging gates: a control
#   click reaches w, in scroll mode a click on each tab pill activates a and b, the selector
#   opens, and the recording starts (the selector hides and the frame shows on every desktop).
# Asserts: the premade rule refuses the selector an own workspace, and no own workspace opens.
#   While the selector is up and after it hides, Virtual-0 shows D0, and a click on w reaches w.
#   In scroll mode, a click on a tab pill activates its tab while the recording runs.
# A FAIL means: the selector took a workspace of its own, or left the desktop or the tab pills
#   unable to take input.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
command -v spectacle >/dev/null || stage_fail "spectacle is not installed"
cur() { jsread CUR 'workspace.currentDesktopForScreen(workspace.screens[0]).x11DesktopNumber'; }
gcur() { jsread GCUR 'workspace.currentDesktop.x11DesktopNumber'; }
count() { jsread CNT 'workspace.desktops.length'; }
per_output_desktops
MODE="${PZ_F136_MODE:-scroll}"
case "$MODE" in
    snap) LAYOUT="$COLS3" ;;
    scroll) LAYOUT="scrolling:" ;;
    *) stage_fail "unknown PZ_F136_MODE $MODE" ;;
esac
CFG="$XDG_CONFIG_HOME/phosphor-works/plasmazones/config.json"
CFG_REV=$(config_rev)
python3 -I - "$CFG" <<'EOF'
import json, os, sys
path = sys.argv[1]
data = json.load(open(path)) if os.path.exists(path) else {}
behavior = data.setdefault("Workspaces", {}).setdefault("Behavior", {})
behavior["Enabled"] = True
behavior["FullscreenOwnWorkspace"] = True
behavior["MaximizedOwnWorkspace"] = True
behavior["BorderlessOwnWorkspace"] = True
data.setdefault("Scrolling", {}).setdefault("Behavior", {})["GroupSameAppAsTabs"] = True
os.makedirs(os.path.dirname(path), exist_ok=True)
tmp = path + ".tmp"; json.dump(data, open(tmp, "w"), indent=4); os.replace(tmp, path)
EOF
dmark
wait_config_reload "$CFG_REV" || stage_fail "daemon did not reload config.json"
sleep 3
dlog "dynamic workspaces active" | grep -q . || stage_fail "the daemon did not start dynamic workspaces"
setting snapAssistEnabled false
assign Virtual-0 "$LAYOUT"
sleep 1.5
BLOG="$NEST/f136-buttonlog.txt"
rm -f "$BLOG"
on_exit 'rm -f "$BLOG"'
openapp c org.pz.other 700 600
openapp a org.pz.dup 700 600
openapp b org.pz.dup 700 600
qtclient buttonlog_qt.py w "$BLOG"
sleep 2
ids
activate w
sleep 1
D0=$(deskof "$(geo w)")
N0=$(count)
dumpwins() { js 'const w = workspace.windowList(); for (var i = 0; i < w.length; i++) { const g = w[i].frameGeometry; print("PZWIN '"$1"' " + w[i].resourceClass + " tag=" + w[i].tag + " st=" + w[i].skipTaskbar + " ss=" + w[i].skipSwitcher + " ka=" + w[i].keepAbove + " normal=" + w[i].normalWindow + " alpha=" + w[i].hasAlpha + " cap=" + w[i].caption + " " + g.x + "," + g.y + " " + g.width + "x" + g.height + " d=" + w[i].desktops.length + " layer=" + w[i].layer); }'; }
click_w() {
    local g x y wd h
    g=$(geo w)
    read -r x y wd h _ <<< "$g"
    fake abs $((${x%.*} + ${wd%.*} / 2)) $((${y%.*} + ${h%.*} / 2)) wait 300 down left wait 60 up left wait 400
}
click_w
[ "$(grep -c '^press 1$' "$BLOG" 2>/dev/null)" -ge 1 ] || stage_fail "w logged no control click"
: > "$BLOG"
dumpwins before
echo "w $(geo w) | Virtual-0 shows $(cur) | global $(gcur) | desktops $N0"
# pill N: the center of the Nth of the two pills in the last tab band the effect logged
pill() {
    local b x y w h
    b=$(grep -a 'tab band "Virtual-0" bounds' "$LOG" | tail -1 | sed 's/.*QRect(\([-0-9]*\),\([-0-9]*\) \([0-9]*\)x\([0-9]*\)).*/\1 \2 \3 \4/')
    read -r x y w h <<< "$b"
    [ -n "$h" ] || return 1
    # The pills split the band along its long side: a row above or below the column, or a
    # column beside it.
    if [ "$w" -ge "$h" ]; then
        echo "$((x + w * (2 * $1 - 1) / 4)) $((y + h / 2))"
    else
        echo "$((x + w / 2)) $((y + h * (2 * $1 - 1) / 4))"
    fi
}
click_pill() {
    local p
    p=$(pill "$1") || return 1
    fake abs $p wait 300 down left wait 60 up left wait 600
}
TABS=no
if [ "$MODE" = scroll ]; then
    click_pill 1 || stage_fail "the effect logged no tab band for a and b"
    A1=$(activecap)
    click_pill 2
    A2=$(activecap)
    echo "tab pills: $(pill 1) activates $A1, $(pill 2) activates $A2"
    case "$A1/$A2" in
        a/b | b/a) ;;
        *) stage_fail "a control click on the tab pills did not activate a and b" ;;
    esac
    TABS=yes
fi

echo "== a Spectacle region recording"
dmark
SHOME="$NEST/f136-home"
mkdir -p "$SHOME/tmp"
setsid env -u QT_PLUGIN_PATH HOME="$SHOME" TMPDIR="$SHOME/tmp" WAYLAND_DISPLAY="$WAYLAND_DISPLAY" \
    QT_QPA_PLATFORM=wayland spectacle --record region > "$NEST/f136-spectacle.log" 2>&1 < /dev/null &
SPID=$!
on_exit "kill $SPID 2>/dev/null"
# After the kill: the cleanup runs in this order, and a running Spectacle can still write here.
on_exit 'rm -rf "$SHOME"'
sleep 4
# tagged N: how many windows have the tag region-editor; sticky: how many Spectacle windows are on
# every desktop
tagged() { jsread TAG 'workspace.windowList().filter(function (w) { return w.tag === "region-editor"; }).length'; }
sticky() { jsread STK 'workspace.windowList().filter(function (w) { return w.resourceClass.indexOf("spectacle") >= 0 && w.onAllDesktops; }).length'; }
[ "$(tagged)" -ge 1 ] || stage_fail "the Spectacle region selector did not open"
UP=$(cur)
echo "  while up: Virtual-0 shows $UP | global $(gcur) | desktops $(count)"
dumpwins during
# Choose a region and start the recording (Enter).
fake abs 200 200 wait 200 down left wait 100 path 200 200 600 500 10 30 wait 200 up left wait 500 keydown 28 wait 60 keyup 28 wait 300
sleep 3
kill -0 "$SPID" 2>/dev/null || stage_fail "spectacle exited before the recording started"
[ "$(tagged)" -eq 0 ] && [ "$(sticky)" -ge 1 ] || stage_fail "the region recording did not start"
if [ "$TABS" = yes ]; then
    dumpwins recording
    click_pill 1
    check "a click on a tab pill activates its tab while the recording runs" "$(activecap)" = "$A1"
fi
sleep 3
check "Virtual-0 shows D0 while the selector is up" "$UP" = "$D0"
check "the premade rule refuses the selector an own workspace" "$(dlog 'not opened: accessory false excluded by rule true' | wc -l)" -ge 1
check "no own workspace opens" "$(dlog 'opening own workspace' | wc -l)" -eq 0
dumpwins after
dlog "own workspace.*" | sed 's/^/    /'
echo "  after: w $(geo w) | Virtual-0 shows $(cur) | global $(gcur) | desktops $(count) | active $(activecap)"
check "Virtual-0 shows D0" "$(cur)" = "$D0"
click_w
echo "  log: $(tr '\n' ' ' < "$BLOG")"
check "a click on w reaches w" "$(grep -c '^press 1$' "$BLOG")" -ge 1
finish
