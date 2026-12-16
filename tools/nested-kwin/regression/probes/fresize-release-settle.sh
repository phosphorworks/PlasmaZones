#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fresize-release-settle: after a user resize of a scrolling column that the strip centers, the
# relayout at the release moves each column on from where it is painted, in one motion. When the
# drag already showed the whole resize, nothing moves at the release, also with a strip shader
# pack on the view.
# Runner: 1 output, flags FS (FSX for PZ_SETTLE_CLIENT=x11). Needs dbus-python.
# Staging: Virtual-0 scrolling, scrollingCenterFocusedColumn 1 (Always), the motion curve
#   spring:12.00,0.80 and window-width columns. PZ_SETTLE_JELLY=1 puts the strip-jelly pack with
#   wobble 1 on scrolling.view. c1, c2 and c3 (size_gtk.py, which draws an orange line along each
#   edge of its content) open as three columns, and c2 is focused. KWin's Meta+right resize from
#   the middle of c2's right third drags the right edge 150 px out, with the button held for 1 s.
#   A Wayland client takes the symmetric resize (fresize-symmetric-live), so the drag moves both
#   edges of c2 and the columns beside it follow (fresize-neighbors-follow). PZ_SETTLE_CLIENT=x11
#   opens the columns on Xwayland, which keeps the one-edge resize, so the strip centers c2 after
#   the release. The probe captures the output again and again from the release for 1.5 s, and
#   reads the orange edges on three lines of pixels of each capture. It matches the edges of each
#   capture to the ones before as one set, moved by one distance, as the strip moves.
# Asserts: Wayland: in each capture after the release, each edge on each line is painted where it
#   was during the hold, within 2 px. Xwayland: each edge moves in one direction only (back by
#   2 px at most, for the overshoot of the spring), and c2 ends centered.
# A FAIL means: the columns moved again after the release. The relayout started a view leg for
#   travel that the drag already showed. The resized column then jumped and slid back, and a strip
#   shader drew the still strip as if it moved (the jitter while the window centers). Or the
#   hand-over to the relayout made a column turn back.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
python3 -c 'import dbus' 2>/dev/null || stage_fail "the probe needs dbus-python"
[ -x "$PZR_FAKEINPUT" ] || stage_fail "no fakeinput binary (the probe needs flag F, and run.sh builds it)"
KIND="${PZ_SETTLE_CLIENT:-wayland}"
read -r OX OY OW OH <<< "$(scr Virtual-0)"
assign Virtual-0 "scrolling:"
gsetting_ok scrollingCenterFocusedColumn "<1>"
gsetting_ok scrollingAlwaysCenterSingleColumn "<false>"
gsetting_ok scrollingDefaultColumnWidthKind "<2>"
gsetting_ok animationEasingCurve "<'spring:12.00,0.80'>"
if [ "${PZ_SETTLE_JELLY:-0}" = 1 ]; then
    gsetting_ok shaderProfileTree \
        "<'{\"overrides\":[{\"path\":\"scrolling.view\",\"profile\":{\"effectId\":\"strip-jelly\",\"parameters\":{\"wobble\":1}}}]}'>"
fi
sleep 2
for c in c1 c2 c3; do
    if [ "$KIND" = x11 ]; then
        xclient size_gtk.py "$c" "" 500 400
    else
        client size_gtk.py "$c" "" 500 400
    fi
done
sleep 1
activate c2
sleep 2

read -r X2 Y2 W2 H2 <<< "$(rect "$(geo c2)")"
[ -n "$W2" ] && [ "$W2" -gt 0 ] || stage_fail "c2 did not map"
echo "c2 before: $X2,$Y2 ${W2}x$H2 | output $OX $OY ${OW}x$OH | client $KIND"
ROWS="$((Y2 + H2 / 4)) $((Y2 + H2 / 2)) $((Y2 + H2 * 3 / 4))"
SAMPLER="$NEST/fresize-release-settle.py"
# The sampler: capture Virtual-0 with ScreenShot2 for SECS seconds, as fast as KWin answers, and
# print one line for each capture and line of pixels: "Y start-end start-end ...", the orange runs
# on that line in logical px. It fails on a capture that is not one pixel for each logical pixel.
cat > "$SAMPLER" <<'EOF'
import os
import sys
import time

import dbus

name, ox, oy, ow, secs = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]), float(sys.argv[5])
rows = [int(r) for r in sys.argv[6:]]
iface = dbus.Interface(dbus.SessionBus().get_object("org.kde.KWin.ScreenShot2", "/org/kde/KWin/ScreenShot2"),
                       "org.kde.KWin.ScreenShot2")
end = time.monotonic() + secs
while True:
    r, w = os.pipe()
    res = iface.CaptureScreen(name, dbus.Dictionary({}, signature="sv"), dbus.types.UnixFd(w))
    os.close(w)
    data = bytearray()
    while True:
        chunk = os.read(r, 1 << 20)
        if not chunk:
            break
        data += chunk
    os.close(r)
    width, height = int(res["width"]), int(res["height"])
    stride = int(res.get("stride", width * 4))
    if width != ow:
        sys.exit(f"the capture is {width} px wide for an output of {ow} logical px")
    if len(data) < stride * height:
        sys.exit(f"short read from ScreenShot2: {len(data)} bytes for {height} rows of {stride}")
    # The 32-bit QImage formats, as capture-output.py reads them: the ARGB32 family is BGRA in
    # memory, the 8888 family RGBA. Any other layout would decode into wrong colors.
    fmt = int(res.get("format", 6))
    if fmt not in (4, 5, 6, 16, 17, 18):
        sys.exit(f"unsupported image format {fmt} from ScreenShot2")
    bgra = fmt in (4, 5, 6)
    for y in rows:
        runs, start = [], None
        base = (y - oy) * stride
        for x in range(width + 1):
            orange = False
            if x < width:
                px = data[base + 4 * x:base + 4 * x + 4]
                rr, g, b = (px[2], px[1], px[0]) if bgra else (px[0], px[1], px[2])
                orange = rr > 120 and rr > 1.5 * g and g > 1.5 * b and g > 50
            if orange and start is None:
                start = x
            elif not orange and start is not None:
                runs.append(f"{start + ox}-{x - 1 + ox}")
                start = None
        print(y, *runs, flush=True)
    if time.monotonic() >= end:
        break
EOF
SX=$((X2 + W2 * 5 / 6))
SY=$((Y2 + H2 / 2))
WAYLAND_DISPLAY="$WAYLAND_DISPLAY" "$PZR_FAKEINPUT" abs "$SX" "$SY" wait 100 keydown 125 wait 50 \
    down right wait 150 path "$SX" "$SY" $((SX + 150)) "$SY" 15 30 wait 3000 up right wait 20 keyup 125 &
DRAG_PID=$!
sleep 2.2
kill -0 "$DRAG_PID" 2>/dev/null || stage_fail "the drag ended before the hold was read"
HELD=$(python3 "$SAMPLER" Virtual-0 "$OX" "$OY" "$OW" 0 $ROWS) || stage_fail "the capture of Virtual-0 failed"
read -r HX2 _ HW2 _ <<< "$(rect "$(geo c2)")"
kill -0 "$DRAG_PID" 2>/dev/null || stage_fail "the hold was read after the release"
echo "c2 during the hold: $HX2+$HW2"
[ "$HW2" -gt "$W2" ] || stage_fail "the drag did not resize c2"
wait "$DRAG_PID" || stage_fail "fakeinput failed during the drag"
AFTER=$(python3 "$SAMPLER" Virtual-0 "$OX" "$OY" "$OW" 1.5 $ROWS) || stage_fail "the capture of Virtual-0 failed"
sleep 1
FINAL=$(python3 "$SAMPLER" Virtual-0 "$OX" "$OY" "$OW" 0 $ROWS) || stage_fail "the capture of Virtual-0 failed"
read -r FX2 _ FW2 _ <<< "$(rect "$(geo c2)")"
echo "c2 after the release: $FX2+$FW2"
echo "the hold:"
echo "$HELD"
echo "settled:"
echo "$FINAL"

# Each line of pixels: the edges of the hold, followed through the captures after the release and
# then the settled capture. In each capture the edges are matched as one set: the one distance
# that brings the most of them onto a run of that capture (the columns move together), then each
# edge to the run nearest to where that distance puts it, within 4 px. An edge with no run there
# is missing: it is not drawn as it was (a shader pass), or it left the output. Prints one line
# per edge: "Y HELD SETTLED TRAVEL BACKTRACK OFF MISSING | PATH", where BACKTRACK is how far the
# edge went back against its travel, OFF how far it was from its held position at most, MISSING
# the captures that lost it, and PATH the positions it took, each change once.
REPORT=$(python3 -I - "$HELD" "$AFTER" "$FINAL" <<'EOF'
import sys


def parse(text):
    rows = {}
    for line in text.splitlines():
        p = line.split()
        if not p:
            continue
        mids = [sum(int(v) for v in r.split("-")) / 2 for r in p[1:]]
        rows.setdefault(p[0], []).append(mids)
    return rows


held, after, final = parse(sys.argv[1]), parse(sys.argv[2]), parse(sys.argv[3])
for row, captures in held.items():
    edges = captures[0]
    prev = list(edges)
    paths = [[x] for x in edges]
    missing = [0] * len(edges)
    for mids in after.get(row, []) + final.get(row, []):
        shifts = {0.0} | {m - p for m in mids for p in prev}

        def cost(shift):
            return sum(min([abs(m - p - shift) for m in mids] + [20.0]) for p in prev)

        shift = min(sorted(shifts), key=lambda v: (cost(v), abs(v)))
        for i, p in enumerate(prev):
            near = min(mids, key=lambda m: abs(m - p - shift), default=None)
            if near is None or abs(near - p - shift) > 4:
                missing[i] += 1
                prev[i] = p + shift
            else:
                prev[i] = near
                paths[i].append(near)
    for i, path in enumerate(paths):
        travel = path[-1] - path[0]
        d = 1 if travel >= 0 else -1
        peak, back = path[0], 0.0
        for x in path:
            if (x - peak) * d > 0:
                peak = x
            back = max(back, (peak - x) * d)
        off = max(abs(x - path[0]) for x in path)
        steps = [round(path[0])]
        for x in path[1:]:
            if round(x) != steps[-1]:
                steps.append(round(x))
        print(row, round(path[0]), round(path[-1]), round(travel), round(back), round(off), missing[i], "|",
              *steps[:40])
EOF
) || stage_fail "the edge report failed"
printf '%s\n' "$AFTER" > "$NEST/fresize-release-settle.after"
NROWS=$(echo "$ROWS" | wc -w)
SAMPLES=$(( $(printf '%s\n' "$AFTER" | grep -c .) / NROWS ))
echo "edges after $SAMPLES captures (y held settled travel backtrack off missing | path):"
echo "$REPORT"
EDGES=$(echo "$REPORT" | grep -c .)
[ "$EDGES" -ge 6 ] || stage_fail "fewer than two edges on each line during the hold ($EDGES)"
[ "$SAMPLES" -ge 5 ] || stage_fail "fewer than 5 captures after the release ($SAMPLES)"
if [ "$KIND" = x11 ]; then
    check "c2 is centered after the release" "$(within $((FX2 + FW2 / 2)) $((OX + OW / 2)) 2)" = yes
    # An edge that leaves the output is missing at the end, and says nothing about the motion.
    MOVED=$(echo "$REPORT" | awk '$7 == 0 { t = $4 < 0 ? -$4 : $4; if (t > 20) n++ } END { print n + 0 }')
    check "the relayout moves the edges ($MOVED of $EDGES moved more than 20 px)" "$MOVED" -ge 6
    BACK=$(echo "$REPORT" | awk '$5 > 2 { printf " y %s edge %s back %s px;", $1, $2, $5 }')
    check "each edge moves one way only after the release (back by 2 px at most)" "$BACK" = ""
else
    check "c2 does not move at the release" "$FX2 $FW2" = "$HX2 $HW2"
    OFF=$(echo "$REPORT" | awk '$6 > 2 || $7 > 0 { printf " y %s edge %s off by %s px, missing in %s;", $1, $2, $6, $7 }')
    check "each edge stays where it was painted during the hold, in all $SAMPLES captures" "$OFF" = ""
fi
finish
