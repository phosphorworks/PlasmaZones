#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fown-return-laid-out: a strip window that comes back from its own workspace is in its slot when
# its origin shows. The origin shows laid out, and its other columns do not move after the switch.
# Runner: 1 output, no flags. PZ_FOWN_MODE picks the trigger: fullscreen (FullscreenOwnWorkspace)
#   or maximize (MaximizedOwnWorkspace).
# Staging: KWin's per-output virtual desktops on, dynamic workspaces and the option of the trigger
#   on, Virtual-0 scrolling with five windows s1 to s5, so the strip scrolls. s2 is active. Staging
#   gate: the own workspace opens. A KWin script stays loaded and prints every frame change of s1
#   to s5 with the desktop that Virtual-0 shows.
# Asserts: after s2 comes back, Virtual-0 shows the origin, KWin's active window and the strip's
#   active column are s2, and s2 is inside the output. While Virtual-0 shows the origin, no frame of
#   s1, s3, s4 or s5 changes to a rect that the output shows. A parked column that the effect puts
#   back below the output after KWin's keep-visible clamp does not count. The first strip batch
#   after the switch holds all five windows, so s2 is in its slot when the origin shows. The daemon
#   placed s2 with the switch, and the effect committed the hidden origin's layout before the
#   switch.
# A FAIL means: the origin showed with the layout it had when s2 left, and s2 took its slot only
#   when KWin announced it there. The columns then moved, and the view scrolled from a neighbor to
#   s2.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
cur() { jsread CUR 'workspace.currentDesktopForScreen(workspace.screens[0]).x11DesktopNumber'; }
per_output_desktops
MODE="${PZ_FOWN_MODE:-maximize}"
case "$MODE" in
    fullscreen) OPTION=FullscreenOwnWorkspace ENTER='w[i].fullScreen = true;' LEAVE='w[i].fullScreen = false;' ;;
    maximize) OPTION=MaximizedOwnWorkspace ENTER='w[i].setMaximize(true, true);' LEAVE='w[i].setMaximize(false, false);' ;;
    *) stage_fail "unknown PZ_FOWN_MODE $MODE" ;;
esac
CFG="$XDG_CONFIG_HOME/phosphor-works/plasmazones/config.json"
CFG_REV=$(config_rev)
python3 -I - "$CFG" "$OPTION" <<'PYEOF' || stage_fail "could not write the config"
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
assign Virtual-0 "scrolling:"
sleep 2
for c in s1 s2 s3 s4 s5; do
    open "$c"
done
sleep 1
ids
read -r OX OY OW OH <<< "$(scr Virtual-0)"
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
onoutput() {
    rect "$(geo "$1")" | awk -v ox="$OX" -v oy="$OY" -v ow="$OW" -v oh="$OH" \
        '{ print ($1 >= ox && $2 >= oy && $1 + $3 <= ox + ow && $2 + $4 <= oy + oh) ? "yes" : "no" }'
}
activate s2 1.5
[ "$(stripactive)" = s2 ] || stage_fail "s2 is not the strip's active column"
D0=$(cur)
echo "strip: $(stripx) | active column $(stripactive) | Virtual-0 shows $D0"

echo "== s2: $ENTER"
dmark
on s2 "$ENTER"
sleep 4
dlog "opening own workspace" | grep -q . || stage_fail "no own workspace opened for s2"
echo "  Virtual-0 shows $(cur)"

WATCH="$NEST/fownwatch-$$.js"
cat > "$WATCH" <<'EOF'
function watch(w) {
    if (!/^s[1-5]$/.test(w.caption)) return;
    w.frameGeometryChanged.connect(function () {
        const g = w.frameGeometry;
        print("FRAMEW " + w.caption + " " + Math.round(g.x) + " " + Math.round(g.y) + " " + Math.round(g.width) + " "
              + Math.round(g.height) + " d=" + workspace.currentDesktopForScreen(workspace.screens[0]).x11DesktopNumber
              + " t=" + Date.now());
    });
}
const ws = workspace.windowList();
for (var i = 0; i < ws.length; i++) watch(ws[i]);
EOF
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript "$WATCH" fownwatch >/dev/null
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.start >/dev/null 2>&1
on_exit "qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript fownwatch >/dev/null 2>&1; rm -f '$WATCH'"
sleep 1
START=$(($(wc -l < "$LOG") + 1))

echo "== s2: $LEAVE"
dmark
on s2 "$LEAVE"
sleep 4
echo "  strip: $(stripx) | active column $(stripactive) | Virtual-0 shows $(cur) | s2 $(geo s2)"
echo "  frame changes on the origin after the leave:"
tail -n +"$START" "$LOG" | grep -aoE "FRAMEW s[1-5] .* d=$D0 t=[0-9]+" | sed 's/^/    /'
MOVED=$(tail -n +"$START" "$LOG" | grep -aoE "FRAMEW s[13-5] .* d=$D0 t=[0-9]+" \
    | awk -v ox="$OX" -v oy="$OY" -v ow="$OW" -v oh="$OH" \
        '$3 < ox + ow && $3 + $5 > ox && $4 < oy + oh && $4 + $6 > oy { n++ } END { print n + 0 }')
check "Virtual-0 shows the origin again" "$(cur)" = "$D0"
check "KWin's active window" "$(activecap)" = s2
check "the strip's active column" "$(stripactive)" = s2
check "s2 inside the output" "$(onoutput s2)" = yes
check "frame changes of s1, s3, s4 and s5 in view while the origin shows" "$MOVED" = 0
SWITCHLINE=$(tail -n +"$START" "$LOG" | grep -an "desktop switch: [0-9]* -> $D0 output= \"Virtual-0\"" | head -1 | cut -d: -f1)
FIRSTBATCH=$(tail -n +"$START" "$LOG" | tail -n +"${SWITCHLINE:-999999}" | grep -aoE "batch arrived: [0-9]+ entries" | head -1 | grep -oE "[0-9]+")
check "windows in the first strip batch after the switch" "${FIRSTBATCH:-0}" = 5
check "the daemon placed s2 with the switch" "$(dlog "own workspace return: .* with the switch" | grep -c .)" -ge 1
check "the effect committed the hidden origin" "$(tail -n +"$START" "$LOG" | grep -c "slotHiddenWindowsTileRequested: applied [1-9]")" -ge 1
finish
