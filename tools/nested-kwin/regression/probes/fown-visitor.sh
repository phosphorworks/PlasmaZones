#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fown-visitor: a window that opens while the monitor shows an own workspace goes to the workspace
# the owner came from, and its close brings the monitor back to the own workspace and the owner
# (#1201, kde-fullscreen-spaces#3). Runner: 1 output, no flags.
#   PZ_FOWN_STATE picks the state that gives b its own workspace: fullscreen (the default) or
#   maximize. PZ_FOWN_MODE picks the placement mode of Virtual-0: snap (COLS3, the default) or
#   scroll (scrolling).
# Staging: KWin's per-output virtual desktops on, dynamic workspaces and the Workspaces.Behavior
#   option of the state on, two windows a and b on desktop D0, and b fullscreen or maximized on its
#   own workspace T. Staging gate: Virtual-0 shows T.
# Asserts: a new window d opens on D0, not T, and Virtual-0 shows D0 with d active. Closing d shows T
#   again with b active, still in its state.
# A FAIL means: d stayed on the own workspace, or its close left the monitor on D0.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
STATE="${PZ_FOWN_STATE:-fullscreen}"
case "$STATE" in
    fullscreen) OPTION=FullscreenOwnWorkspace ENTER='w[i].fullScreen = true;' PROP='w.fullScreen' WANTP=true WORD=fullscreen ;;
    maximize) OPTION=MaximizedOwnWorkspace ENTER='w[i].setMaximize(true, true);' PROP='w.maximizeMode' WANTP=3 WORD=maximized ;;
    *) stage_fail "unknown PZ_FOWN_STATE $STATE" ;;
esac
MODE="${PZ_FOWN_MODE:-snap}"
case "$MODE" in
    snap) ;;
    scroll) ;;
    *) stage_fail "unknown PZ_FOWN_MODE $MODE" ;;
esac
kwjs_ok
cur() { jsread CUR 'workspace.currentDesktopForScreen(workspace.screens[0]).x11DesktopNumber'; }
count() { jsread CNT 'workspace.desktops.length'; }
per_output_desktops
CFG="$XDG_CONFIG_HOME/phosphor-works/plasmazones/config.json"
CFG_REV=$(config_rev)
python3 -I - "$CFG" "$OPTION" <<'PYEOF'
import json, os, sys
path, option = sys.argv[1], sys.argv[2]
data = json.load(open(path)) if os.path.exists(path) else {}
behavior = data.setdefault("Workspaces", {}).setdefault("Behavior", {})
behavior["Enabled"] = True
behavior[option] = True
os.makedirs(os.path.dirname(path), exist_ok=True)
tmp = path + ".tmp"; json.dump(data, open(tmp, "w"), indent=4); os.replace(tmp, path)
PYEOF
dmark
wait_config_reload "$CFG_REV" || stage_fail "daemon did not reload config.json"
sleep 3
dlog "dynamic workspaces active" | grep -q . || stage_fail "the daemon did not start dynamic workspaces"
setting snapAssistEnabled false
if [ "$MODE" = scroll ]; then assign Virtual-0 "scrolling:"; else assign Virtual-0 "$COLS3"; fi
sleep 1.5
open a
open b
sleep 2
ids
D0=$(deskof "$(geo b)")
B0=$(geo b)
echo "a $(geo a) | b $B0 | Virtual-0 shows $(cur) | desktops $(count)"
[ "$(deskof "$(geo a)")" = "$D0" ] || stage_fail "a and b are not on one desktop"
[ "$(cur)" = "$D0" ] || stage_fail "Virtual-0 does not show the desktop of a and b"
N0=$(count)

on b "$ENTER"
sleep 4
T=$(deskof "$(geo b)")
[ "$T" != "$D0" ] && [ "$(cur)" = "$T" ] || stage_fail "b did not get its own workspace ($(geo b), Virtual-0 shows $(cur))"

echo "== d opens while Virtual-0 shows b's own workspace"
dmark
open d
sleep 4
G=$(geo d)
dlog "opened on the own workspace.*" | sed 's/^/    /'
echo "  d $G | Virtual-0 shows $(cur) | active $(activecap)"
check "d on D0" "$(deskof "$G")" = "$D0"
check "Virtual-0 shows D0" "$(cur)" = "$D0"
check "d active" "$(activecap)" = d

echo "== d closes"
dmark
on d 'w[i].closeWindow();'
sleep 3
echo "  Virtual-0 shows $(cur) | active $(activecap) | b $(geo b)"
check "Virtual-0 shows T again" "$(cur)" = "$T"
check "b active again" "$(activecap)" = b
check "b still $WORD" "$(wprop b "$PROP")" = "$WANTP"
finish
