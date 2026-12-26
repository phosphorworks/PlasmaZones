#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fown-origin-removed: the workspace that a maximized window came from empties while the monitor
# shows the window's own workspace. Dynamic workspaces remove the empty origin, and KWin renumbers
# the own workspace. The removal and the renumber change nothing for the windows on T. Each check
# of a window's desktop or the monitor's desktop compares desktop ids, not numbers. Runner: 1
# output, no flags.
# Staging: KWin's per-output virtual desktops on, dynamic workspaces and the Workspaces.Behavior
#   MaximizedOwnWorkspace option on, Virtual-0 scrolling, two windows a and b on desktop D0, and b
#   maximized on its own workspace T. Then a closes, and D0 goes. Staging gate: b is on T, Virtual-0
#   shows T, D0 is gone after a closed, and the number of T changed.
# Asserts: b stays on T, maximized and in the strip. A new window d opens on T, in the strip, not
#   floating, in a column of its own, and its frame does not cover b's frame. The restore of b
#   leaves b on T, not maximized, in a column beside d.
# A FAIL means: the daemon kept a desktop number that the renumber made stale, and moved a window,
#   dropped it from the strip, or put d over b.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
cur() { jsread CUR 'workspace.currentDesktopForScreen(workspace.screens[0]).x11DesktopNumber'; }
curid() { jsread CID 'workspace.currentDesktopForScreen(workspace.screens[0]).id'; }
windesk() { wprop "$1" 'w.desktops.length === 1 ? w.desktops[0].id : ""'; }
count() { jsread CNT 'workspace.desktops.length'; }
per_output_desktops
CFG="$XDG_CONFIG_HOME/phosphor-works/plasmazones/config.json"
CFG_REV=$(config_rev)
python3 -I - "$CFG" <<'PYEOF' || stage_fail "could not write the config"
import json, os, sys
path = sys.argv[1]
data = json.load(open(path)) if os.path.exists(path) else {}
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
openapp a org.pzr.fown.a
openapp b org.pzr.fown.b
sleep 2
ids
D0=$(deskof "$(geo b)")
[ "$(deskof "$(geo a)")" = "$D0" ] || stage_fail "a and b are not on one desktop"
[ "$(cur)" = "$D0" ] || stage_fail "Virtual-0 does not show the desktop of a and b"
[ "$(instrip b)" = yes ] || stage_fail "b is not in the strip of Virtual-0 on D0"
D0ID=$(windesk b)
[ -n "$D0ID" ] || stage_fail "no desktop id for b"
activate b 1.5

echo "== user maximize of b"
dmark
on b 'w[i].setMaximize(true, true);'
sleep 4
T=$(deskof "$(geo b)")
dlog "opening own workspace.*" | sed 's/^/    /'
[ "$T" != "$D0" ] && [ "$(cur)" = "$T" ] || stage_fail "b did not get its own workspace ($(geo b), Virtual-0 shows $(cur))"
N1=$(count)
TID=$(windesk b)
[ -n "$TID" ] && [ "$TID" != "$D0ID" ] || stage_fail "no own-workspace desktop id for b"
echo "  b $(geo b) on $T | Virtual-0 shows $(cur) | desktops $N1"

echo "== a closes, and D0 goes"
dmark
on a 'w[i].closeWindow();'
sleep 4
N2=$(count)
echo "  b $(geo b) | Virtual-0 shows $(cur) | desktops $N2"
[ "$N2" -lt "$N1" ] || stage_fail "no desktop went after a closed ($N1 -> $N2)"
deskids | grep -qxF "$D0ID" && stage_fail "D0 ($D0ID) is still there after a closed"
[ "$(deskof "$(geo b)")" != "$T" ] || stage_fail "KWin did not renumber T (b still on $T)"
check "b stays on T" "$(windesk b)" = "$TID"
check "Virtual-0 shows T" "$(curid)" = "$TID"
check "b still maximized" "$(maxof "$(geo b)")" = 3
check "b in the strip" "$(instrip b)" = yes

echo "== d opens on T"
dmark
openapp d org.pzr.fown.d
sleep 4
ids
G=$(geo d)
B=$(geo b)
echo "  d $G | b $B | Virtual-0 shows $(cur) | strip $(striporder Virtual-0)"
DU=$(uuid d)
[ -n "$DU" ] || stage_fail "d did not open"
check "d on T" "$(windesk d)" = "$TID"
check "d in the strip" "$(instrip d)" = yes
check "d not floating" "$(floating "org.pzr.fown.d|$DU")" = false
check "d does not cover b" "$(echo "$(rect "$G") $(rect "$B")" | awk 'NF != 8 || $3 <= 0 || $7 <= 0 { print "missing"; next } { ox = ($1 < $5 + $7 - 2 && $5 < $1 + $3 - 2); oy = ($2 < $6 + $8 - 2 && $6 < $2 + $4 - 2); print (ox && oy) ? "overlap" : "apart" }')" = apart
check "b and d in separate columns" "$(striporder Virtual-0)" '~' '(^| )(b \| d|d \| b)( |$)'

echo "== restore of b"
dmark
on b 'w[i].setMaximize(false, false);'
sleep 4
echo "  b $(geo b) | Virtual-0 shows $(cur) | strip $(striporder Virtual-0)"
check "b stays on T" "$(windesk b)" = "$TID"
check "b not maximized" "$(maxof "$(geo b)")" = 0
check "b in the strip" "$(instrip b)" = yes
check "d in the strip" "$(instrip d)" = yes
check "b and d in separate columns" "$(striporder Virtual-0)" '~' '(^| )(b \| d|d \| b)( |$)'
finish
