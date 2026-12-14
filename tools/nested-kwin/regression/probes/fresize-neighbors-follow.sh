#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fresize-neighbors-follow: during a user resize of a scrolling column, the columns beside it move
# with its edges in the paint, and they move on from there at the release.
# Runner: 1 output, flags FS. Needs Pillow and dbus-python (capture-output.py).
# Staging: Virtual-0 scrolling. c1, c2 and c3 (size_gtk.py, which draws an orange line along each
#   edge of its content) open as three columns, and c2 is focused. Each drag is KWin's Meta+right
#   resize from the middle of c2's right third, which takes the right edge, with the button held
#   for 6 s. The probe reads the committed frames with KWin scripting and the painted edges from a
#   capture of the output (the orange lines on one row), before the drag, during the hold and
#   after the release. Under scrollingCenterFocusedColumn 0 (Never) the right edge goes 120 px out,
#   then 120 px out again and Escape ends the drag, then 200 px in. Under 1 (Always) the right
#   edge goes 100 px out, and the drag moves both edges of c2.
# Asserts: during each hold the committed frames of c1 and c3 do not change, c3's left content edge
#   is painted as far from its frame as c2's right edge moved, and c1's right content edge as far as
#   c2's left edge moved. In 8 captures over about 2 s after the release, each content edge is still
#   painted there. After the release settles, and after Escape, each content edge is painted where
#   its committed frame puts it.
# A FAIL means: the columns beside a resized column kept their places during the drag (the window
#   covered them or left a gap), or they were painted away from their frames after it.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
python3 -c 'import PIL, dbus' 2>/dev/null || stage_fail "the probe needs Pillow and dbus-python"
[ -x "$PZR_FAKEINPUT" ] || stage_fail "no fakeinput binary (the probe needs flag F, and run.sh builds it)"
read -r OX OY OW OH <<< "$(scr Virtual-0)"
assign Virtual-0 "scrolling:"
gsetting_ok scrollingCenterFocusedColumn "<0>"
gsetting_ok scrollingAlwaysCenterSingleColumn "<false>"
sleep 2
for c in c1 c2 c3; do
    client size_gtk.py "$c" "" 500 400
done
sleep 1
activate c2
sleep 2

SHOT="$NEST/fresize-neighbors-follow.png"
# capture: capture Virtual-0 into SHOT. It runs in the probe's own shell, so that stage_fail ends
# the probe.
capture() {
    python3 "$PZR_REPO/tools/nested-kwin/capture-output.py" Virtual-0 "$SHOT" >/dev/null \
        || stage_fail "the capture of Virtual-0 failed"
}
# runs Y: print the orange runs on row Y of SHOT as "start end" lines, in logical px (the probe
# checks that the capture has one pixel for each logical pixel).
runs() {
    python3 - "$SHOT" "$1" "$OX" <<'EOF'
import sys
from PIL import Image
img = Image.open(sys.argv[1]).convert("RGB")
y = int(sys.argv[2])
ox = int(sys.argv[3])
start = None
for x in range(img.width):
    r, g, b = img.getpixel((x, y))
    # The orange of the edge lines, also when the window is dimmed as inactive.
    orange = r > 120 and r > 1.5 * g and g > 1.5 * b and g > 50
    if orange and start is None:
        start = x
    elif not orange and start is not None:
        print(start + ox, x - 1 + ox)
        start = None
if start is not None:
    print(start + ox, img.width - 1 + ox)
EOF
}
# frames: read the committed frames of c1, c2 and c3 into X1 W1 X2 W2 X3 W3 (and Y2 H2)
frames() {
    read -r X1 _ W1 _ <<< "$(rect "$(geo c1)")"
    read -r X2 Y2 W2 H2 <<< "$(rect "$(geo c2)")"
    read -r X3 _ W3 _ <<< "$(rect "$(geo c3)")"
}
# runnear RUNS FIELD WANT: print the value of FIELD (1 start, 2 end) of the run nearest to WANT
runnear() {
    echo "$1" | awk -v f="$2" -v w="$3" '
        { d = $f - w; if (d < 0) d = -d; if (best == "" || d < best) { best = d; v = $f } }
        END { print v }'
}

frames
echo "before: c1 $X1+$W1, c2 $X2+$W2, c3 $X3+$W3 | output $OX $OY ${OW}x$OH"
[ -n "$W3" ] && [ -n "$W1" ] || stage_fail "the three columns did not map"
ROW=$((Y2 + H2 / 4))
capture
SHOTW=$(python3 -c 'import sys; from PIL import Image; print(Image.open(sys.argv[1]).width)' "$SHOT")
[ "$SHOTW" = "$OW" ] || stage_fail "the capture is $SHOTW px wide for a $OW px output (the probe needs scale 1)"

DRAG_PID=""
hold_drag() {
    WAYLAND_DISPLAY="$WAYLAND_DISPLAY" "$PZR_FAKEINPUT" abs "$1" "$2" wait 100 keydown 125 wait 50 \
        down right wait 150 path "$1" "$2" $(($1 + $3)) "$2" 15 30 wait 6000 up right wait 50 keyup 125 &
    DRAG_PID=$!
    sleep 2.2
}
# release: wait for the button to come up, then capture the output 8 times in about 2 s and keep
# the orange runs of each capture in AFTER. The series covers the drain of the resize, the strip's
# batch and the legs it starts. Then let it settle.
AFTER=()
release() {
    local k
    wait "$DRAG_PID" || stage_fail "fakeinput failed during the drag"
    AFTER=()
    for k in 1 2 3 4 5 6 7 8; do
        capture
        AFTER+=("$(runs "$ROW")")
        sleep 0.1
    done
    sleep 1
}
# insets: from a capture at rest, read how far inside its frame c3's left content edge and c1's
# right content edge are (the decoration) into IN3 and IN1. Each is empty when that edge is not
# on the output (a parked column is committed off every output).
insets() {
    local r d
    capture
    r=$(runs "$ROW")
    echo "orange runs at rest on row $ROW:" $r
    IN3="" IN1=""
    d=$(( $(runnear "$r" 1 "$X3") - X3 ))
    if [ "$d" -ge 0 ] && [ "$d" -le 30 ] && [ "$X3" -ge "$OX" ] && [ "$X3" -lt $((OX + OW - 40)) ]; then IN3=$d; fi
    d=$(( X1 + W1 - $(runnear "$r" 2 $((X1 + W1))) ))
    if [ "$d" -ge 0 ] && [ "$d" -le 30 ] && [ $((X1 + W1)) -gt $((OX + 40)) ] && [ $((X1 + W1)) -le $((OX + OW)) ]; then
        IN1=$d
    fi
    echo "content insets: c3 left '${IN3}', c1 right '${IN1}'"
}

# follow NAME DX ESC NEED: drag c2's right edge by DX, check the hold, and after the release (or
# after Escape when ESC is 1) check that each edge is painted at its frame. NEED names the
# columns whose edge must be on the output ("3" or "13").
follow() {
    local name="$1" dx="$2" esc="$3" need="$4" x1 w1 x2 w2 x3 hold hx2 hw2 hx1 hw1 hx3 dl dh p
    frames
    x1=$X1 w1=$W1 x2=$X2 w2=$W2 x3=$X3
    insets
    case "$need" in *3*) [ -n "$IN3" ] || stage_fail "$name: c3's left content edge is not on the output" ;; esac
    case "$need" in *1*) [ -n "$IN1" ] || stage_fail "$name: c1's right content edge is not on the output" ;; esac
    hold_drag $((x2 + w2 * 5 / 6)) "$ROW" "$dx"
    capture
    hold=$(runs "$ROW")
    read -r hx2 _ hw2 _ <<< "$(rect "$(geo c2)")"
    read -r hx1 _ hw1 _ <<< "$(rect "$(geo c1)")"
    read -r hx3 _ _ _ <<< "$(rect "$(geo c3)")"
    kill -0 "$DRAG_PID" 2>/dev/null || stage_fail "$name: the hold was read after the release"
    dl=$((hx2 - x2))
    dh=$((hx2 + hw2 - x2 - w2))
    echo "$name, during the hold: c2 $hx2+$hw2 (edges moved $dl, $dh), c1 $hx1+$hw1, c3 $hx3; runs:" $hold
    [ "$dh" != 0 ] || stage_fail "$name: the Meta+right drag did not resize c2"
    case "$need" in *1*) [ "$dl" != 0 ] || stage_fail "$name: the drag did not move c2's left edge" ;; esac
    if [ -n "$IN3" ] && { [ $((x3 + IN3 + dh)) -lt "$OX" ] || [ $((x3 + IN3 + dh)) -ge $((OX + OW)) ]; }; then
        stage_fail "$name: c3's left content edge is not on the output during the hold"
    fi
    if [ -n "$IN1" ] && { [ $((x1 + w1 - IN1 + dl)) -lt "$OX" ] || [ $((x1 + w1 - IN1 + dl)) -ge $((OX + OW)) ]; }; then
        stage_fail "$name: c1's right content edge is not on the output during the hold"
    fi
    check "$name: c1's frame does not change during the hold" "$hx1 $hw1" = "$x1 $w1"
    check "$name: c3's frame does not change during the hold" "$hx3" = "$x3"
    if [ -n "$IN3" ]; then
        p=$(runnear "$hold" 1 $((x3 + IN3 + dh)))
        check "$name: c3 is painted $dh px from its frame (left content edge $p)" \
            "$(within "$p" $((x3 + IN3 + dh)) 2)" = yes
    fi
    if [ -n "$IN1" ]; then
        p=$(runnear "$hold" 2 $((x1 + w1 - IN1 + dl)))
        check "$name: c1 is painted $dl px from its frame (right content edge $p)" \
            "$(within "$p" $((x1 + w1 - IN1 + dl)) 2)" = yes
    fi
    if [ "$esc" = 1 ]; then
        WAYLAND_DISPLAY="$WAYLAND_DISPLAY" "$PZR_FAKEINPUT" keydown 1 wait 50 keyup 1
    fi
    release
    if [ "$esc" = 0 ]; then
        # The release moves no edge again: the frames go where the paint already is. A column
        # that the hand-over paints elsewhere during one of the captures shows here.
        local k=0 bad3="" bad1=""
        for hold in "${AFTER[@]}"; do
            k=$((k + 1))
            echo "$name, capture $k after the release; runs:" $hold
            if [ -n "$IN3" ]; then
                p=$(runnear "$hold" 1 $((x3 + IN3 + dh)))
                [ "$(within "$p" $((x3 + IN3 + dh)) 2)" = yes ] || bad3="$bad3 $k:$p"
            fi
            if [ -n "$IN1" ]; then
                p=$(runnear "$hold" 2 $((x1 + w1 - IN1 + dl)))
                [ "$(within "$p" $((x1 + w1 - IN1 + dl)) 2)" = yes ] || bad1="$bad1 $k:$p"
            fi
        done
        if [ -n "$IN3" ]; then
            check "$name: c3 stays where it was painted at the release, in all $k captures (off:$bad3)" \
                "$bad3" = ""
        fi
        if [ -n "$IN1" ]; then
            check "$name: c1 stays where it was painted at the release, in all $k captures (off:$bad1)" \
                "$bad1" = ""
        fi
    fi
    frames
    capture
    hold=$(runs "$ROW")
    echo "$name, after the release: c1 $X1+$W1, c2 $X2+$W2, c3 $X3+$W3; runs:" $hold
    if [ "$esc" = 1 ]; then
        check "$name: Escape puts c2 back" "$X2 $W2" = "$x2 $w2"
    fi
    if [ -n "$IN3" ] && [ "$X3" -ge "$OX" ] && [ "$X3" -lt $((OX + OW - 40)) ]; then
        p=$(runnear "$hold" 1 $((X3 + IN3)))
        check "$name: c3 is painted at its frame after the release ($p)" "$(within "$p" $((X3 + IN3)) 1)" = yes
    elif [ -n "$IN3" ]; then
        stage_fail "$name: c3's left content edge is off the output after the release"
    fi
    if [ -n "$IN1" ] && [ $((X1 + W1)) -gt $((OX + 40)) ] && [ $((X1 + W1)) -le $((OX + OW)) ]; then
        p=$(runnear "$hold" 2 $((X1 + W1 - IN1)))
        check "$name: c1 is painted at its frame after the release ($p)" "$(within "$p" $((X1 + W1 - IN1)) 1)" = yes
    elif [ -n "$IN1" ]; then
        stage_fail "$name: c1's right content edge is off the output after the release"
    fi
}

follow "Never, the right edge 120 px out" 120 0 3
follow "Never, the right edge 120 px out, then Escape" 120 1 3
follow "Never, the right edge 200 px in" -200 0 3
gsetting_ok scrollingCenterFocusedColumn "<1>"
sleep 2
follow "Always, the right edge 100 px out, both edges move" 100 0 13
finish
