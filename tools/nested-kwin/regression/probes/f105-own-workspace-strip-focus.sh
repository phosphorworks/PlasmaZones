#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f105-own-workspace-strip-focus: a strip window that comes back from its own workspace is the
# strip's active column again and is in view (PlasmaZones#105). Runner: 1 output, no flags.
# PZ_FOWN_MODE picks the trigger: fullscreen (FullscreenOwnWorkspace, fullScreen on and off) or
#   maximize (MaximizedOwnWorkspace, setMaximize on and off). PZ_FOWN_CENTER (0, 1 or 2) sets
#   Scrolling.CenterFocusedColumn. 1 is always.
# Staging: KWin's per-output virtual desktops on, dynamic workspaces and the option of the trigger
#   on, Virtual-0 scrolling with five windows s1 to s5, so the strip scrolls. s2 is active. Staging
#   gate: s2 is the strip's active column before the trigger, and the own workspace opens. With
#   PZ_FOWN_CENTER=1, the strip centers s2.
# Asserts: after s2 comes back, KWin's active window is s2, the strip's active column holds s2, and
#   s2's frame is inside the output. With PZ_FOWN_CENTER=1, the strip centers s2 again.
# A FAIL means: the compositor's focus report for s2 came before s2 was back in the strip and was
#   dropped, so the strip kept the neighbor that took the focus when s2 left, and the view
#   scrolled to that neighbor.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
cur() { jsread CUR 'workspace.currentDesktopForScreen(workspace.screens[0]).x11DesktopNumber'; }
per_output_desktops
MODE="${PZ_FOWN_MODE:-fullscreen}"
case "$MODE" in
    fullscreen) OPTION=FullscreenOwnWorkspace ENTER='w[i].fullScreen = true;' LEAVE='w[i].fullScreen = false;' ;;
    maximize) OPTION=MaximizedOwnWorkspace ENTER='w[i].setMaximize(true, true);' LEAVE='w[i].setMaximize(false, false);' ;;
    *) stage_fail "unknown PZ_FOWN_MODE $MODE" ;;
esac
CFG="$XDG_CONFIG_HOME/phosphor-works/plasmazones/config.json"
CFG_REV=$(config_rev)
CENTER="${PZ_FOWN_CENTER:-}"
case "$CENTER" in "" | 0 | 1 | 2) ;; *) stage_fail "PZ_FOWN_CENTER must be 0, 1 or 2" ;; esac
python3 -I - "$CFG" "$OPTION" "$CENTER" <<'PYEOF' || stage_fail "could not write the config"
import json, os, sys
path, option, center = sys.argv[1], sys.argv[2], sys.argv[3]
data = json.load(open(path)) if os.path.exists(path) else {}
if center:
    data.setdefault("Scrolling", {})["CenterFocusedColumn"] = int(center)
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
assign Virtual-0 "scrolling:"
sleep 2
for c in s1 s2 s3 s4 s5; do
    open "$c"
done
sleep 1
ids
read -r OX OY OW OH <<< "$(scr Virtual-0)"
# stripactive -> the captions of the strip's active column ("a+b" for a stack)
stripactive() {
    pzctl strip get Virtual-0 --field model | python3 -c '
import json, re, sys
names = dict(re.findall(r"IDWIN \{([0-9a-f-]+)\} cap=(\S+)", open(sys.argv[1], errors="replace").read()))
m = json.load(sys.stdin)
cols = m.get("columns", [])
i = m.get("activeColumn", -1)
if not 0 <= i < len(cols):
    print("(none)"); sys.exit()
print("+".join(names.get(t.get("windowId", "").split("|")[-1].strip("{}"), "?") for t in cols[i].get("tiles", [])))' "$LOG"
}
# onoutput CAPTION -> yes when the window's frame is inside Virtual-0
onoutput() {
    rect "$(geo "$1")" | awk -v ox="$OX" -v oy="$OY" -v ow="$OW" -v oh="$OH" \
        '{ print ($1 >= ox && $2 >= oy && $1 + $3 <= ox + ow && $2 + $4 <= oy + oh) ? "yes" : "no" }'
}
activate s2 1.5
[ "$(stripactive)" = s2 ] || stage_fail "s2 is not the strip's active column"
if [ "$CENTER" = 1 ]; then
    [ "$(centered "$(geo s2)" Virtual-0)" = yes ] || stage_fail "the strip does not center the active s2"
fi
D0=$(cur)
echo "strip: $(stripx) | active column $(stripactive) | Virtual-0 shows $D0"

echo "== s2: $ENTER"
dmark
on s2 "$ENTER"
sleep 4
dlog "opening own workspace" | grep -q . || stage_fail "no own workspace opened for s2"
echo "  Virtual-0 shows $(cur)"

echo "== s2: $LEAVE"
on s2 "$LEAVE"
sleep 4
echo "  strip: $(stripx) | active column $(stripactive) | Virtual-0 shows $(cur) | s2 $(geo s2)"
check "Virtual-0 shows the origin again" "$(cur)" = "$D0"
check "KWin's active window" "$(activecap)" = s2
check "the strip's active column" "$(stripactive)" = s2
check "s2 inside the output" "$(onoutput s2)" = yes
if [ "$CENTER" = 1 ]; then
    check "the strip centers s2 again" "$(centered "$(geo s2)" Virtual-0)" = yes
fi
finish
