#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# ftab-close-parked: when the shown tab of a two-tab column closes, the hidden tab comes in from its
# park, not from the bottom edge of the output (#152). Runner: 1 output, S (1600x900).
# Staging: the output scrolls. "Group same app as tabs" is on, and the tab indicator sits in the
#   column and hides for a single tab, so a column of two tabs gives each tab a smaller rect than a
#   column of one. t1 opens, then t2 of the same app joins it as a tab, and t1 is parked as the
#   hidden tab. A KWin script stays loaded and prints every frame change of t1. The test then
#   closes t2 with KWin's close, as the close button of a title bar does.
# Asserts: the last frame of t1 before it reaches its column is not between the output bottom and
#   its column, and t1 is at the park when the effect commands its arrival (the "Setting window
#   geometry from" rect of t1 starts below the output). A clamp that the counter-assert puts back
#   at once is not a failure.
# A FAIL means: KWin's keep-visible clamp left t1 near the output bottom, and the counter-assert
#   did not put it back at its park. The strip then animated t1 from the bottom edge up into its
#   column. The compositor log line "Counter-assert left scroll-managed window" names the gate
#   that refused. The probe guards the path, but #152 does not reproduce with it. Here t1 is the
#   only entry of the batch that brings it in, so its arrival applies before the clamp. See
#   ftab-join-parked, where t1 waits in the cascade behind other columns.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
assign Virtual-0 "scrolling:"
gsetting_ok scrollingGroupSameAppAsTabs "<true>"
gsetting_ok scrollingTabIndicatorHideWhenSingleTab "<true>"
gsetting_ok scrollingTabIndicatorPlaceWithinColumn "<true>"
sleep 2
openapp t1 org.pz.tabclose 900 500
sleep 1
openapp t2 org.pz.tabclose 900 500
sleep 2
ids
T1=$(uuid t1)
[ -n "$T1" ] && [ -n "$(uuid t2)" ] || stage_fail "a tab never mapped"
H=$(scr Virtual-0 | awk '{ print $2 + $4 }')
ytop() { rect "$(geo "$1")" | awk '{ print $2 }'; }
echo "output bottom $H | t1 $(geo t1) | t2 $(geo t2)"
[ "$(ytop t2)" -lt "$H" ] || stage_fail "t2 is not the shown tab"
[ "$(ytop t1)" -ge "$H" ] || stage_fail "t1 is not parked as the hidden tab"
WATCH="$NEST/ftab-watch.js"
cat > "$WATCH" <<'EOF'
const ws = workspace.windowList();
for (var i = 0; i < ws.length; i++) {
    if (ws[i].caption !== "t1") continue;
    const w = ws[i];
    w.frameGeometryChanged.connect(function () {
        print("FRAMEW t1 " + Math.round(w.frameGeometry.y) + " " + Math.round(w.frameGeometry.height));
    });
}
EOF
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript "$WATCH" ftabwatch >/dev/null
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.start >/dev/null 2>&1
on_exit "qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript ftabwatch >/dev/null 2>&1; rm -f '$WATCH'"
sleep 1
START=$(wc -l < "$LOG")
on t2 "w[i].closeWindow();"
sleep 3
echo "after the close: t1 $(geo t1)"
FINAL=$(ytop t1)
[ -n "$FINAL" ] && [ "$FINAL" -lt "$H" ] || stage_fail "t1 did not come into view"
YS=$(tail -n +"$START" "$LOG" | grep "js: FRAMEW t1 " | awk '{ print $4 }' | tr '\n' ' ')
[ -n "$YS" ] || stage_fail "the watch script printed no frame change of t1"
note "t1 frame tops after the close: $YS"
echo " $YS " | grep -q " $FINAL " || stage_fail "no frame change of t1 reached its column top $FINAL"
# The frame t1 had just before its first frame in its column, when one came after the close. When
# none did, t1 left from its frame before the close, which the arrival check below reads.
BEFORE=$(echo "$YS" | tr ' ' '\n' | awk -v f="$FINAL" 'NF && $1 == f { print p; exit } NF { p = $1 }')
LIFT=$(for y in $BEFORE; do [ "$y" -lt "$H" ] && [ "$y" -gt $((FINAL + 1)) ] && echo "$y"; done | head -1)
check "t1 did not leave from between the output bottom and its column" "${LIFT:-none}" = none
SIZE=$(rect "$(geo t1)" | awk '{ print $3 "x" $4 }')
FROM=$(tail -n +"$START" "$LOG" | grep "Setting window geometry from" | grep "to QRect([0-9-]*,$FINAL $SIZE)" | head -1 \
    | sed 's/.*RectF(\([^)]*\)).*/\1/')
note "the arrival of t1 was commanded from: $FROM"
[ -n "$FROM" ] || stage_fail "no 'Setting window geometry' line commands t1 to $FINAL $SIZE"
FROMY=$(echo "$FROM" | cut -d, -f2 | cut -d' ' -f1 | cut -d. -f1)
check "t1 is at the park when the effect commands its arrival" "$([ -n "$FROMY" ] && [ "$FROMY" -ge "$H" ] && echo yes || echo no)" = yes
finish
