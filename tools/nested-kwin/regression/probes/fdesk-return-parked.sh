#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fdesk-return-parked: a parked strip column stays wholly below the output while its desktop is out
# of view and when the desktop comes back. Runner: 1 output, S (1600x900).
# Staging: two desktops. Desktop 1 of Virtual-0 scrolls, desktop 2 does not. On desktop 1 p1..p4
#   open, 900 px wide, so at least one column is parked. A KWin script stays loaded and prints
#   every frame change of p1..p4.
# Asserts: the test switches to desktop 2 and back four times. No frame change puts a parked
#   column (its top was past y 900) higher than y 900. After each return, every column that was
#   parked before the switch still starts below the output.
# A FAIL means: KWin clamped a parked column up to the bottom edge of the output while its desktop
#   was out of view, and the strip was not there to put it back. The return then showed the
#   column there, over a bottom panel, until the strip moved it back.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
newdesk 1 D2
assignd Virtual-0 1 "scrolling:"
sleep 1.5
echo "modes: 1=$(modeof Virtual-0 1) 2=$(modeof Virtual-0 2)"
desk 1
for c in p1 p2 p3 p4; do
    open "$c" 900 500
    sleep 0.8
done
sleep 3
ids
[ -n "$(uuid p4)" ] || stage_fail "p4 never mapped"
H=$(scr Virtual-0 | awk '{ print $2 + $4 }')
echo "output bottom $H | strip $(striporder Virtual-0)"
# parkedset -> the captions whose committed top is past the output bottom
parkedset() {
    local c g
    for c in p1 p2 p3 p4; do
        g=$(geo "$c")
        echo "  $c $g" >&2
        [ -n "$g" ] && [ "$(rect "$g" | awk '{ print $2 }')" -ge "$H" ] && printf '%s ' "$c"
    done
}
PARKED=$(parkedset)
echo "parked before the switches: ${PARKED:-none}"
[ -n "$PARKED" ] || stage_fail "no column is parked"
# A script that stays loaded: every frame change of p1..p4 as "FRAMEW caption y".
WATCH="$NEST/fdesk-watch.js"
cat > "$WATCH" <<'EOF'
function watch(w) {
    if (!/^p[1-4]$/.test(w.caption)) return;
    w.frameGeometryChanged.connect(function () {
        print("FRAMEW " + w.caption + " " + Math.round(w.frameGeometry.y) + " d=" + workspace.currentDesktop.x11DesktopNumber);
    });
}
const ws = workspace.windowList();
for (var i = 0; i < ws.length; i++) watch(ws[i]);
EOF
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript "$WATCH" fdeskwatch >/dev/null
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.start >/dev/null 2>&1
on_exit "qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript fdeskwatch >/dev/null 2>&1; rm -f '$WATCH'"
sleep 1
START=$(wc -l < "$LOG")
for n in 1 2 3 4; do
    desk 2
    desk 1
    sleep 1
    AFTER=$(parkedset)
    for c in $PARKED; do
        check "$c is still parked after return $n" "$(case " $AFTER " in *" $c "*) echo yes ;; *) echo no ;; esac)" = yes
    done
done
LOW=""
for c in $PARKED; do
    m=$(tail -n +"$START" "$LOG" | grep "js: FRAMEW $c " | awk -v h="$H" '$4 < h { print $4 "@" $5 }' | head -3 | tr '\n' ' ')
    [ -n "$m" ] && LOW="$LOW $c:$m"
done
note "frame changes of parked columns above the output bottom:${LOW:- none}"
check "no parked column came up over the output bottom" "${LOW:-none}" = none
finish
