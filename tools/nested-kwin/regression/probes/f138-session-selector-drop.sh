#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f138-session-selector-drop: with "Layout switches: This session only", a window dropped on a
# card of another layout in the drag zone selector switches the screen's layout but does not save
# it, and a daemon restart brings the saved layout back. In Remember mode the same drop is saved.
# The number is workspace#138. Runner: 1 output, flag F.
# Staging: Snap Assist off, the zone selector on at the top edge (position 1) with a 60 px trigger
#   distance, Virtual-0 assigned COLS3 directly. w opens on Virtual-0. A first plain Meta+left drag
#   to the top edge reads the window geometry and the card rects of the selector from the daemon
#   log. Each test drag then goes to the top edge, holds, moves onto the middle of a card, holds,
#   and drops there. The probe tries the cards in order until a drop switches the layout.
# Asserts: after the session drop and drestart, Virtual-0 is on COLS3 again. After the Remember
#   drop and drestart, Virtual-0 keeps the dropped layout.
# A FAIL means: the session drop was saved as an assignment (or the Remember drop was not).
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
layout_of() { PZ org.phosphor_works.Placement.LayoutRegistry.getLayoutForScreen Virtual-0 | tr -d ' \n'; }
setting snapAssistEnabled false
setting zoneSelectorEnabled true
echo "selector position: $(gsetting zoneSelectorPosition "<1>") | trigger distance: $(gsetting zoneSelectorTriggerDistance "<60>")"
assign Virtual-0 "$COLS3"
sleep 1.5
[ "$(layout_of)" = "$COLS3" ] || stage_fail "Virtual-0 is not on COLS3 ($(layout_of))"
open w 300 300
ids
WU=$(uuid w)
[ -n "$WU" ] || stage_fail "w never mapped"
read -r SX SY SW SH <<< "$(scr Virtual-0)"
EX=$((SX + SW / 2))
EY=$((SY + 2))

# todrop X Y: a plain Meta+left drag of w from its center to the top edge, held, then onto X Y,
# held, and released there
todrop() {
    local cx cy
    read -r cx cy <<< "$(centre w)"
    [ -n "$cx" ] || stage_fail "no frame for w to drag"
    fake abs "$cx" "$cy" wait 100 keydown 125 wait 50 down left wait 150 \
        path "$cx" "$cy" "$EX" "$EY" 20 30 wait 1200 path "$EX" "$EY" "$1" "$2" 12 40 wait 1200 \
        up left wait 80 keyup 125
    sleep 2.5
}

echo "== read the selector"
dmark
todrop "$EX" $((SY + SH / 2))
WG=$(dlog "selector hit-test: .*winGeom= QRect\([^)]*\)" | tail -1 | grep -o "winGeom= QRect([^)]*)" | grep -o "[-0-9]*" | tr '\n' ' ')
echo "  selector window: $WG"
read -r WX WY _ _ <<< "$WG"
[ -n "${WX:-}" ] || stage_fail "the zone selector did not show on Virtual-0's top edge"
mapfile -t CARDS < <(dlog "card\[ [0-9]+ \] QRect.*" | sort -u -t']' -k1,1 | head -8)
printf '    %s\n' "${CARDS[@]}"
[ "${#CARDS[@]}" -ge 2 ] || stage_fail "fewer than 2 selector cards were laid out"
# card centers in global coordinates
CENTRES=()
for c in "${CARDS[@]}"; do
    read -r x y w h <<< "$(echo "$c" | sed 's/.*QRect[F]*(//' | grep -o "[-0-9.]*" | head -4 | tr '\n' ' ')"
    CENTRES+=("$(awk -v a="$WX" -v b="$WY" -v x="$x" -v y="$y" -v w="$w" -v h="$h" 'BEGIN { printf "%d %d", a + x + w / 2, b + y + h / 2 }')")
done
# trydrop: drop on each card until the layout of Virtual-0 is not FROM; prints the new layout
trydrop() {
    local from="$1" c now
    for c in "${CENTRES[@]}"; do
        todrop $c
        now=$(layout_of)
        echo "  drop at $c -> $now" >&2
        if [ -n "$now" ] && [ "$now" != "$from" ]; then
            echo "$now"
            return 0
        fi
    done
    return 1
}

echo "== This session only"
setting sessionOnlyLayoutSwitches true
sleep 1
S1=$(trydrop "$COLS3") || stage_fail "no selector drop switched the layout of Virtual-0"
echo "  after the drop: $S1"
drestart
sleep 2
echo "  after restart: $(layout_of)"
check "session drop is not saved" "$(layout_of)" = "$COLS3"

echo "== Remember"
setting sessionOnlyLayoutSwitches false
sleep 1
R1=$(trydrop "$COLS3") || stage_fail "no selector drop switched the layout of Virtual-0"
echo "  after the drop: $R1"
drestart
sleep 2
echo "  after restart: $(layout_of)"
check "remembered drop is saved" "$(layout_of)" = "$R1"
finish
