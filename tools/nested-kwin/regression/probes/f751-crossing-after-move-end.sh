#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f751-crossing-after-move-end: a drag whose drop goes unanswered reports its crossing onto the
# other monitor when KWin's move ends, not while it still runs. Runner: 2 outputs, flag F.
# Staging: the snapping drag trigger set to the right mouse button alone (Snapping.Behavior
#   Triggers in the nested config.json, reloaded by the config watcher), both outputs COLS3, Snap
#   Assist off. f1 is Meta+left dragged, the right button pressed to activate snapping and the left
#   let go, then dragged onto Virtual-1 and held while the right button stays down. The daemon is
#   frozen across the left-button release so endDrag times out unanswered, then resumed while f1 is
#   already on Virtual-1 and KWin's move still runs. KWin scripts poll w.move and output while the
#   daemon log counts windowScreenChanged/windowCrossedScreens before and after the right button
#   releases.
# Asserts: endDrag times out while the move still runs; with the daemon running again and f1
#   already on Virtual-1 mid-move, zero crossing calls reach the daemon; once the right button
#   releases and KWin ends the move, f1 ends on Virtual-1 and a crossing call reaches the daemon.
# A FAIL means: the crossing was reported mid-move (before KWin's move ended).
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
need_outputs 2
setting snapAssistEnabled false
sleep 1
CFG="$XDG_CONFIG_HOME/phosphor-works/plasmazones/config.json"
CFG_REV=$(config_rev)
[ -f "$CFG" ] || stage_fail "no nested config.json to set the drag trigger in"
python3 -c '
import json, os, sys
path = sys.argv[1]
data = json.load(open(path))
data.setdefault("Snapping", {}).setdefault("Behavior", {})["Triggers"] = [{"modifier": 0, "mouseButton": 2}]
tmp = path + ".tmp"; json.dump(data, open(tmp, "w"), indent=4); os.replace(tmp, path)' "$CFG" || stage_fail "could not write the drag trigger"
wait_config_reload "$CFG_REV" || stage_fail "daemon did not reload config.json"
assign Virtual-0 "$COLS3"
assign Virtual-1 "$COLS3"
sleep 2
open f1 300 300
moveto f1 600 300
sleep 1
ids
F1U=$(uuid f1)
[ -n "$F1U" ] || stage_fail "f1 never mapped"
dpid >/dev/null || stage_fail "no gated nested daemon to freeze"
emark
dmark
fake abs 750 450 wait 100 keydown 125 wait 50 down left wait 150 \
    path 750 450 520 400 15 30 wait 200 down right wait 400 path 520 400 512 384 4 30 wait 300 \
    up left wait 300 path 512 384 1500 384 25 30 wait 3000 up right wait 80 keyup 125 &
FIPID=$!
on_exit "kill $FIPID 2>/dev/null"
# Freeze the daemon before up left (~1.77 s) so endDrag goes unanswered and hits its 500 ms timeout.
sleep 1.60
dstop || stage_fail "the daemon could not be frozen"
PRE_CROSS=$(dlog "(windowScreenChanged|windowCrossedScreens): .*$F1U" | wc -l)
# Wait until endDrag timed out and the pointer path onto Virtual-1 (~2.82 s) has finished, while
# the right mouse button is still held (until ~5.82 s).
sleep 1.75
kill -0 "$FIPID" 2>/dev/null || stage_fail "the drag finished before mid-move check"
TIMEOUT_LINES=$(elog "endDrag timed out" | wc -l)
dcont
# Let the resumed daemon drain any queued messages while KWin's move is still live on Virtual-1.
sleep 0.6
MID_MOVE=""
MID_OUT=""
MID_CROSS=""
for _ in $(seq 6); do
    kill -0 "$FIPID" 2>/dev/null || break
    nonce="$RANDOM$RANDOM"
    kwjs "const w = workspace.windowList(); for (var i = 0; i < w.length; i++) { if (w[i].caption === \"f1\") { print(\"MOVEST $nonce \" + w[i].move + \" \" + w[i].output.name); } }"
    sleep 0.2
    row=$(grep "js: MOVEST $nonce " "$LOG" | tail -1 | sed "s/.*js: MOVEST $nonce //")
    if [ -n "$row" ]; then
        read -r mv out <<< "$row"
        if [ "$mv" = true ] && [ "$out" = Virtual-1 ]; then
            MID_MOVE="$mv"
            MID_OUT="$out"
            MID_CROSS=$(dlog "(windowScreenChanged|windowCrossedScreens): .*$F1U" | wc -l)
            break
        fi
    fi
done
echo "mid-move after endDrag timeout ($TIMEOUT_LINES) & dcont: move=${MID_MOVE:-?} out=${MID_OUT:-?} crossings=${MID_CROSS:-?}"
[ "$TIMEOUT_LINES" -ge 1 ] || stage_fail "no endDrag timeout logged before dcont"
[ "$MID_MOVE" = true ] && [ "$MID_OUT" = Virtual-1 ] || stage_fail "did not observe f1 live-moving on Virtual-1 after endDrag timeout"
check "no crossing sent before the freeze" "$PRE_CROSS" -eq 0
check "no crossing sent mid-move after endDrag timeout" "$MID_CROSS" -eq 0
wait "$FIPID" 2>/dev/null || true
sleep 2
G=$(geo f1)
echo "f1 after the drop: $G"
[ "$(outof "$G")" = Virtual-1 ] || stage_fail "the drag did not end on Virtual-1 ($G)"
AFTER_CROSS=$(dlog "(windowScreenChanged|windowCrossedScreens): .*$F1U" | wc -l)
echo "crossing logs for f1 after move end: $AFTER_CROSS"
check "windowScreenChanged/windowCrossedScreens logged for f1 after move end" "$AFTER_CROSS" -ge 1
finish
