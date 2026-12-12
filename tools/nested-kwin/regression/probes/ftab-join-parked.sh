#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# ftab-join-parked: a new window joins a parked column as a tab, and the old window of the column
# stays at its park as the hidden tab. When the new tab closes, the hidden tab comes in from its
# park, not from the bottom edge of the output (#152). Runner: 1 output, S (1600x900).
# Staging: the output scrolls. "Group same app as tabs" is on, and the tab indicator sits in the
#   column and hides for a single tab, so a column of two tabs gives each tab a smaller rect than a
#   column of one. t1 opens, then o1 and o2 of other apps open, and the strip parks the column of
#   t1 out of view. t2, of the same app as t1, opens and joins the column of t1 as its shown tab.
#   t1 stays at its park as the hidden tab and gets the smaller rect there: a resize with no move.
#   The test then closes t2 with KWin's close, as the close button of a title bar does.
# Asserts: t1 is still at its park after the join, and t1 is at the park when the effect commands
#   its arrival: the "Setting window geometry from" line that follows the tile request of t1 to its
#   column starts below the output. That line names no window, so the probe finds it after the
#   tile request, which names t1.
# A FAIL means: KWin's keep-visible clamp pulled t1 up to the output bottom, and the counter-assert
#   did not put it back. The strip then animated t1 from the bottom edge up into its column. The
#   close of t2 activates t1, and t1 acks the activation while the batch that brings it in waits
#   in its cascade behind o1 and o2. That batch made the park command of t1 stale when it arrived.
#   The counter-assert then did not put the clamp back. On a build without the fix, the line
#   "Counter-assert left scroll-managed window" shows "stampCurrent false". A build with the fix
#   logs "stripHolds" there.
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
openapp t1 org.pz.tabjoin 900 500
sleep 1
openapp o1 org.pz.tabjoinother1 900 500
sleep 1
openapp o2 org.pz.tabjoinother2 900 500
sleep 2
H=$(scr Virtual-0 | awk '{ print $2 + $4 }')
ytop() { rect "$(geo "$1")" | awk '{ print $2 }'; }
echo "output bottom $H | t1 $(geo t1) | o1 $(geo o1) | o2 $(geo o2)"
[ "$(ytop t1)" -ge "$H" ] || stage_fail "the column of t1 is not parked"
SIZE0=$(size "$(geo t1)")
START=$(wc -l < "$LOG")
openapp t2 org.pz.tabjoin 900 500
sleep 3
ids
[ -n "$(uuid t1)" ] && [ -n "$(uuid t2)" ] || stage_fail "a tab never mapped"
echo "after the join: t1 $(geo t1) | t2 $(geo t2)"
[ "$(ytop t2)" -lt "$H" ] || stage_fail "t2 is not the shown tab"
SIZE1=$(size "$(geo t1)")
note "t1 size at its park: $SIZE0 before the join, $SIZE1 after"
[ "$SIZE0" != "$SIZE1" ] || stage_fail "the join did not resize t1 at its park"
tail -n +"$START" "$LOG" | grep -E "Re-seating scroll-managed window|Counter-assert left scroll-managed window|Holding parked column" | head -5
check "t1 is still at its park after the join" "$(ytop t1)" -ge "$H"
START=$(wc -l < "$LOG")
on t2 "w[i].closeWindow();"
sleep 3
echo "after the close: t1 $(geo t1)"
FINAL=$(ytop t1)
[ -n "$FINAL" ] && [ "$FINAL" -lt "$H" ] || stage_fail "t1 did not come into view"
SIZE=$(size "$(geo t1)")
T1=$(uuid t1)
# The first tile request of t1 to its column after the close, then the "Setting window geometry
# from" line of its apply. The next tile request ends the search, so an apply that logged no such
# line gives no rect, not the rect of another window.
FROM=$(tail -n +"$START" "$LOG" | awk -v id="|$T1\"" -v to=",$FINAL $SIZE)" '
    index($0, "Autotile tile request:") && index($0, id) && index($0, to) { armed = 1; next }
    armed && index($0, "Autotile tile request:") { exit }
    armed && index($0, "Setting window geometry from") { print; exit }' | sed 's/.*RectF(\([^)]*\)).*/\1/')
note "the arrival of t1 was commanded from: $FROM"
[ -n "$FROM" ] || stage_fail "no 'Setting window geometry' line follows a tile request of t1 to $FINAL $SIZE"
FROMY=$(echo "$FROM" | cut -d, -f2 | cut -d' ' -f1 | cut -d. -f1)
check "t1 is at the park when the effect commands its arrival" "$([ -n "$FROMY" ] && [ "$FROMY" -ge "$H" ] && echo yes || echo no)" = yes
finish
