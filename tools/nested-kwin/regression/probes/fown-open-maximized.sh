#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fown-open-maximized: a window that maps maximized, as an app that restores its maximized state
# does, gets a workspace of its own at once and stays maximized there (#1201).
# Runner: 1 output, no flags. PZ_FOWN_MODE picks the placement mode of Virtual-0: snap (COLS3, the
#   default), tile (autotile:master-stack) or scroll (scrolling).
# Staging: KWin's per-output virtual desktops on, dynamic workspaces and the Workspaces.Behavior
#   MaximizedOwnWorkspace option on, two windows a and b on desktop D0, which Virtual-0 shows.
#   Staging gate: a and b are on D0, and Virtual-0 shows D0.
# Asserts: a new window m that maps maximized moves to a new desktop that Virtual-0 then shows, stays
#   maximized there and covers the output, and its own workspace is not closed again. In the tile
#   and scroll modes, the engine of the own workspace holds m. a and b stay on D0.
# A FAIL means: m opened no own workspace. Or the placement engine of the own workspace took m's
#   maximize away, so the own workspace closed and m went back to D0 as a plain window.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
MODE="${PZ_FOWN_MODE:-snap}"
case "$MODE" in
    snap) LAYOUT="$COLS3" ;;
    tile) LAYOUT="autotile:master-stack" ;;
    scroll) LAYOUT="scrolling:" ;;
    *) stage_fail "unknown PZ_FOWN_MODE $MODE" ;;
esac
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
assign Virtual-0 "$LAYOUT"
sleep 1.5
open a
open b
sleep 2
ids
D0=$(deskof "$(geo b)")
echo "a $(geo a) | b $(geo b) | Virtual-0 shows $(cur) | desktops $(count)"
[ -n "$D0" ] && [ "$(deskof "$(geo a)")" = "$D0" ] || stage_fail "a and b are not on one desktop"
[ "$(cur)" = "$D0" ] || stage_fail "Virtual-0 does not show the desktop of a and b"

echo "== m maps maximized"
dmark
client plain_gtk.py m 400 300 max
sleep 5
ids
M=$(geo m)
dlog "opening own workspace.*|closing own workspace.*" | sed 's/^/    /'
echo "  m $M | a $(geo a) | Virtual-0 shows $(cur) | desktops $(count)"
[ -n "$M" ] || stage_fail "m did not map"
check "own workspace opened" "$(dlog 'opening own workspace' | wc -l)" -ge 1
check "own workspace not closed again" "$(dlog 'closing own workspace' | wc -l)" -eq 0
check "m on another desktop" "$(deskof "$M")" != "$D0"
check "Virtual-0 shows m's desktop" "$(cur)" = "$(deskof "$M")"
check "m still maximized there" "$(maxof "$M")" = 3
SCR=$(screens)
check "m covers the output" "$(echo "$(rect "$M") $(scr Virtual-0)" | awk '{ d = 0; for (i = 1; i <= 4; i++) { x = $i - $(i + 4); if (x < -2 || x > 2) d = 1 } print d ? "no" : "yes" }')" = yes
case "$MODE" in
    tile) check "m is in the tiles there" "$(tileorder Virtual-0)" = m ;;
    scroll) check "m is in the strip there" "$(instrip m)" = yes ;;
esac
check "a stays on D0" "$(deskof "$(geo a)")" = "$D0"
check "b stays on D0" "$(deskof "$(geo b)")" = "$D0"
finish
