#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fown-tab-join: a window of the same app as a maximized scrolling column opens in a column of its
# own, not as a tab of that column, and gets no own workspace. As a tab, it shares the maximize of
# the column, which a trip to an own workspace does not carry. A FAIL reproduces the loop in which
# the tab goes to a new workspace, arrives there not maximized and comes back at once into the
# maximized column. The loop adds a desktop on each pass until KWin's desktop limit, and the OSD
# shows "Workspace limit reached".
# Runner: 1 output, no flags.
# Staging: KWin's per-output virtual desktops on, dynamic workspaces, the Workspaces.Behavior
#   MaximizedOwnWorkspace option and Scrolling.Behavior.GroupSameAppAsTabs on, Virtual-0
#   scrolling. One window a alone on desktop D0, maximized by the user. Alone on its desktop, it
#   already has a workspace of its own, so it gets no own workspace. Staging gate: a is maximized
#   on D0, and no own workspace opened.
#   Then a window b of the same app opens, smaller than a, as a browser opens a one-tab window
#   for a link that another app hands it. It is a toplevel of its own: a window that is transient
#   for a is a dialog and never takes an own workspace.
# Asserts: b opens in a column of its own, and a stays maximized. No own
#   workspace opens or closes, a and b stay on D0, Virtual-0 shows D0, and the desktop count does
#   not change.
# A FAIL means: b joined the maximized column as a tab, or b took an own workspace.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
cur() { jsread CUR 'workspace.currentDesktopForScreen(workspace.screens[0]).x11DesktopNumber'; }
count() { jsread CNT 'workspace.desktops.length'; }
per_output_desktops
CFG="$XDG_CONFIG_HOME/phosphor-works/plasmazones/config.json"
CFG_REV=$(config_rev)
python3 -I - "$CFG" <<'PYEOF' || stage_fail "could not write the config"
import json, os, sys
path = sys.argv[1]
data = json.load(open(path)) if os.path.exists(path) else {}
data.setdefault("Scrolling", {}).setdefault("Behavior", {})["GroupSameAppAsTabs"] = True
behavior = data.setdefault("Workspaces", {}).setdefault("Behavior", {})
behavior["Enabled"] = True
behavior["MaximizedOwnWorkspace"] = True
os.makedirs(os.path.dirname(path), exist_ok=True)
tmp = path + ".tmp"; json.dump(data, open(tmp, "w"), indent=4); os.replace(tmp, path)
PYEOF
dmark
wait_config_reload "$CFG_REV" || stage_fail "daemon did not reload config.json"
sleep 3
dlog "dynamic workspaces active" | grep -q . || stage_fail "the daemon did not start dynamic workspaces"
setting snapAssistEnabled false
assign Virtual-0 "scrolling:"
sleep 1.5
openapp a org.pzr.fown.tabs
sleep 2
ids
D0=$(deskof "$(geo a)")
[ "$(cur)" = "$D0" ] || stage_fail "Virtual-0 does not show the desktop of a"
[ "$(instrip a)" = yes ] || stage_fail "a is not in the strip of Virtual-0"
activate a 1.5
dmark
on a 'w[i].setMaximize(true, true);'
sleep 3
[ "$(maxof "$(geo a)")" = 3 ] || stage_fail "a is not maximized: $(geo a)"
[ "$(deskof "$(geo a)")" = "$D0" ] || stage_fail "a left D0 on its maximize"
[ "$(dlog 'opening own workspace' | wc -l)" -eq 0 ] || stage_fail "a, alone on D0, opened an own workspace"
N0=$(count)
echo "a $(geo a) | Virtual-0 shows $(cur) | desktops $N0"

echo "== b, a smaller window of the same app, opens"
dmark
openapp b org.pzr.fown.tabs 360 240
sleep 5
ids
dlog "opening own workspace.*|closing own workspace.*" | head -6 | sed 's/^/    /'
echo "  strip: $(striporder Virtual-0) | b $(geo b) | Virtual-0 shows $(cur) | desktops $(count)"
check "b has a column of its own" "$(striporder Virtual-0 | tr -d ' ' | tr '|' '\n' | sort | paste -sd'|')" = "a|b"
check "a stays maximized" "$(maxof "$(geo a)")" = 3
check "no own workspace opened" "$(dlog 'opening own workspace' | wc -l)" -eq 0
check "no own workspace closed" "$(dlog 'closing own workspace' | wc -l)" -eq 0
check "a stays on D0" "$(deskof "$(geo a)")" = "$D0"
check "b stays on D0" "$(deskof "$(geo b)")" = "$D0"
check "Virtual-0 shows D0" "$(cur)" = "$D0"
check "the desktop count did not change" "$(count)" -eq "$N0"
finish
