#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f251-evicted-popout-reopen: a window that a title rule evicts from tiling and that then closes
# does not make the next window of its app open floating (#251). Runner: 1 output, no flags.
# Staging: Virtual-0 autotile (master-stack), and a rule Title equals pzr251-excluded ->
#   excludePlacement. m (plain_gtk.py, app id org.pz.plain) opens and tiles. p (retitle_gtk.py,
#   the same app id) opens beside it, and as soon as the daemon logs its open, p sets the title
#   that the rule matches. A KWin script then turns p's skipSwitcher on and off at once. The
#   effect evicts p on the first edge ("Flags-settle eviction"), and on the second the rule keeps
#   it out of tiling, so p stays evicted before a save captures its tile, as the browser pop-out
#   of #251 does. p and m close, and n, a new plain_gtk.py window, opens.
# Asserts: n is not floating and it tiles.
# When the probe fails, the close of p recorded a floating autotile slot at p's spawn frame, and n
#   took it through the reopen's same-app fallback ("takeForReopen ... consumed" p's record) and
#   opened floating at p's frame. The eviction must win the race against the save of p's tile, so
#   the old build shows the defect in most runs, not all.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
assign Virtual-0 "autotile:master-stack"
RID="{25125125-2222-4333-8444-555555525101}"
RULE='{"actions":[{"type":"excludePlacement"}],"enabled":true,"id":"'"$RID"'","match":{"field":"title","op":"equals","value":"pzr251-excluded"},"name":"probe 251 title","priority":50}'
[ "$(PZ org.phosphor_works.Placement.Rules.addRule "$RULE")" = true ] || stage_fail "Rules.addRule refused the title rule"
on_exit "PZ org.phosphor_works.Placement.Rules.removeRule '$RID' >/dev/null"
sleep 2

open pzr251main 600 500
ids
MU=$(uuid pzr251main)
[ -n "$MU" ] || stage_fail "m never mapped"

CTL="$NEST/f251-p.ctl"
rm -f "$CTL"
# A KWin script that stays loaded: the flag edges follow the retitle within the same turn.
WATCH="$NEST/f251-watch.js"
cat > "$WATCH" << 'JS'
workspace.windowAdded.connect(function (w) {
    w.captionChanged.connect(function () {
        if (w.caption === "pzr251-excluded") {
            w.skipSwitcher = true;
            w.skipSwitcher = false;
        }
    });
});
JS
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript "$WATCH" f251watch > /dev/null
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.start > /dev/null 2>&1
on_exit "qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript f251watch > /dev/null 2>&1"
dmark
emark
setsid env WAYLAND_DISPLAY="$WAYLAND_DISPLAY" GDK_BACKEND=wayland python3 "$PZR_CLIENTS/retitle_gtk.py" \
    pzr251pop "$CTL" 300 400 > /dev/null 2>&1 < /dev/null &
opened=no
for _ in $(seq 200); do
    if dlog "windowOpened: \"org.pz.plain\|[^\"]*\"" | grep -v -F "$MU" | grep -q .; then
        opened=yes
        break
    fi
    sleep 0.05
done
[ "$opened" = yes ] || stage_fail "the daemon never logged the open of p"
printf '%s\n' pzr251-excluded > "$CTL"
sleep 3
ids
PU=$(uuid pzr251-excluded)
[ -n "$PU" ] || stage_fail "p never took the excluded title"
elog "Flags-settle eviction: [^ ]*$PU" | grep -q . || stage_fail "the effect never evicted p"
elog "Flags-settle adoption: [^ ]*$PU" | grep -q . && stage_fail "the effect adopted p again, so the rule did not hold"
echo "p evicted: $(geo pzr251-excluded)"

ckill pzr251-excluded || stage_fail "no test client pid for p"
sleep 2
ckill pzr251main || stage_fail "no test client pid for m"
sleep 3
dmark
open pzr251next 600 500
sleep 1
ids
NU=$(uuid pzr251next)
[ -n "$NU" ] || stage_fail "n never mapped"
echo "n: $(geo pzr251next) floating=$(floating "$NU") tiles $(tiles Virtual-0)"
dlog "takeForReopen: [^ ]* consumed [^ ]*org.pz.plain.*" | sed 's/^/    /'
check "n is not floating" "$(floating "$NU")" = false
check "n tiles" "$(tiles Virtual-0 | cut -d' ' -f1)" = 1
finish
