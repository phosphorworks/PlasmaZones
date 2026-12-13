#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fchord-button-pill: a tab indicator does not take the pointer while a mouse button is down, so
# the release of that button reaches the window or the chord hold (#181).
# Runner: 1 output, flag F.
# Staging: Virtual-0 scrolling, the focus wheel chord set to the Back button with no keyboard
#   modifier (scrollingWheelFocusTriggers). Three Qt windows w, b and c log every button event
#   they receive to one file (buttonlog_qt.py). b joins the column of w as a tab, so the column
#   has a tab indicator, and c has a column of its own. The probe reads the bounds of the
#   indicator from the effect's "tab band" log line. Staging gate: the setting is taken, the
#   windows map and the band is in the log.
# Asserts: Back pressed 4 px off the indicator, moved onto it, two wheel notches, moved off and
#   released: the chord moves the strip's focus forward to c, no window logs a Back press or
#   release, and a wheel turn after it leaves the strip alone. A left drag from w onto the
#   indicator reaches w as one press and one release. With the chord on the left button, a left
#   click on the second tab while the right button is down shows that tab and reaches no window.
# A FAIL means: the indicator took the pointer while the button was down. Its interception then
#   consumed the release: the chord hold replayed Back as a click (a browser goes back a page),
#   or w never saw the end of its drag (a text selection keeps selecting). Or the chord hold kept
#   a left click from the indicator.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
BLOG="$NEST/fchord-pill-buttonlog.txt"
rm -f "$BLOG"
on_exit 'rm -f "$BLOG"'
gsetting_ok scrollingWheelFocusTriggers "<[{'modifier': <0>, 'mouseButton': <8>}]>"
assign Virtual-0 "scrolling:"
sleep 2
qtclient buttonlog_qt.py w "$BLOG"
qtclient buttonlog_qt.py b "$BLOG"
qtclient buttonlog_qt.py c "$BLOG"
sleep 2
ids
for c in w b c; do [ -n "$(geo "$c")" ] || stage_fail "$c never mapped"; done
activate w
START=$(wc -l < "$LOG")
for s in scroll_consume_window scroll_toggle_column_tabbed; do
    shortcut "$s"
    sleep 1.5
done
activate w
sleep 1
echo "strip: $(striporder Virtual-0)"
BAND=$(tail -n +"$START" "$LOG" | grep "tab band" | tail -1 | sed -n 's/.*QRect(\([-0-9]*\),\([-0-9]*\) \([0-9]*\)x\([0-9]*\)).*/\1 \2 \3 \4/p')
[ -n "$BAND" ] || stage_fail "no tab band in the log"
read -r BX BY BW BH <<< "$BAND"
read -r X Y W H _ <<< "$(rect "$(geo w)")"
echo "band $BX $BY ${BW}x$BH | w $X $Y ${W}x$H"
# band_points: IX IY a point on the first tab of the indicator, OX OY one 4 px off its edge
# toward the middle of w, and CX CY the middle of w. The band runs along the long side of its
# rect, beside the column or across it.
band_points() {
    CX=$((X + W / 2))
    CY=$((Y + H / 2))
    if [ "$BH" -gt "$BW" ]; then
        IX=$((BX + BW / 2))
        IY=$((BY + BH / 4))
        OY=$IY
        if [ "$CX" -gt "$IX" ]; then OX=$((BX + BW + 3)); else OX=$((BX - 4)); fi
    else
        IX=$((BX + BW / 4))
        IY=$((BY + BH / 2))
        OX=$IX
        if [ "$CY" -gt "$IY" ]; then OY=$((BY + BH + 3)); else OY=$((BY - 4)); fi
    fi
}
band_points
echo "on the indicator $IX $IY | off it $OX $OY"
# The hold replays a press that travels more than 8 px with no chord as the start of a drag, so
# the move onto the indicator must stay within that.
TRAVEL=$(( (IX > OX ? IX - OX : OX - IX) + (IY > OY ? IY - OY : OY - IY) ))
[ "$TRAVEL" -le 8 ] || stage_fail "the indicator is too thick: $TRAVEL px from off it to on it"
# Check the press point is on no tab: a left click there must reach w, not change tabs.
fake abs "$OX" "$OY" wait 300
fake down left wait 60 up left wait 400
touch "$BLOG"
[ "$(grep -c '^press 1$' "$BLOG")" -ge 1 ] || stage_fail "the point off the indicator is not on a window ($(cat "$BLOG"))"
: > "$BLOG"
A0=$(activecap)

echo "== Back pressed off the indicator, moved onto it, two wheel notches forward, moved off, released"
fake abs "$OX" "$OY" wait 200 down 275 wait 100 abs "$IX" "$IY" wait 300 wheel 15 wait 300 wheel 15 wait 300 \
    abs "$OX" "$OY" wait 300 up 275 wait 500
echo "  log: $(tr '\n' ' ' < "$BLOG") | active $A0 -> $(activecap)"
check "the chord moved the strip's focus" "$(activecap)" != "$A0"
check "Back presses the windows received" "$(grep -c '^press 8$' "$BLOG")" -eq 0
check "Back releases the windows received" "$(grep -c '^release 8$' "$BLOG")" -eq 0
# Backward, so a Back that stayed pressed would move the focus from c to the column of w.
A1=$(activecap)
fake wheel -15 wait 300 wheel -15 wait 500
check "a wheel with no button held after the chord left the strip's focus" "$(activecap)" = "$A1"

echo "== a left drag from w onto the indicator"
START=$(wc -l < "$LOG")
activate w
sleep 1
# The band after the chord moved the strip: the one logged after this activation, else the last
# one before it when the band did not move.
BAND=$( { tail -n +"$START" "$LOG" | grep "tab band" || grep "tab band" "$LOG"; } | tail -1 | sed -n 's/.*QRect(\([-0-9]*\),\([-0-9]*\) \([0-9]*\)x\([0-9]*\)).*/\1 \2 \3 \4/p')
[ -n "$BAND" ] || stage_fail "no tab band in the log after the chord"
read -r BX BY BW BH <<< "$BAND"
read -r X Y W H _ <<< "$(rect "$(geo w)")"
band_points
echo "band $BX $BY ${BW}x$BH | w $X $Y ${W}x$H | on the indicator $IX $IY"
[ "$BW" -gt 0 ] && [ "$BH" -gt 0 ] || stage_fail "the tab band is empty"
: > "$BLOG"
fake abs "$CX" "$CY" wait 200 down left wait 100 path "$CX" "$CY" "$IX" "$IY" 8 30 wait 300 up left wait 500
echo "  log: $(tr '\n' ' ' < "$BLOG")"
check "left presses w received from the drag" "$(grep -c '^press 1$' "$BLOG")" -eq 1
check "left releases w received from the drag" "$(grep -c '^release 1$' "$BLOG")" -eq 1

# With the right button down the indicator does not take the pointer, so this effect's own
# input filter handles a left press on it. A wheel chord on the left button must not hold that
# press back: it activates the tab.
echo "== the chord on the left button, a left click on the second tab with the right button down"
gsetting_ok scrollingWheelFocusTriggers "<[{'modifier': <0>, 'mouseButton': <1>}]>"
sleep 1
activate w
sleep 1
read -r X Y W H _ <<< "$(rect "$(geo w)")"
band_points
if [ "$BH" -gt "$BW" ]; then TX=$IX; TY=$((BY + BH * 3 / 4)); else TX=$((BX + BW * 3 / 4)); TY=$IY; fi
A3=$(activecap)
: > "$BLOG"
fake abs "$OX" "$OY" wait 200 down right wait 100 abs "$TX" "$TY" wait 300 down left wait 60 up left wait 300 \
    abs "$OX" "$OY" wait 200 up right wait 500
echo "  log: $(tr '\n' ' ' < "$BLOG") | active $A3 -> $(activecap)"
check "the click on the second tab changed the shown tab" "$(activecap)" != "$A3"
check "left presses the windows received from the click" "$(grep -c '^press 1$' "$BLOG")" -eq 0
finish
