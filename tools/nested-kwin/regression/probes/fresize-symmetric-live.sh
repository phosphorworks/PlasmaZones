#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fresize-symmetric-live: a user resize of one edge of a scrolling column that the strip centers
# moves the other edge by the same distance during the drag, and nothing moves at the release.
# Runner: 1 output, flags FS. PZ_SYMRESIZE_SCALE (default 1) is the output scale.
# Staging: Virtual-0 scrolling, scrollingCenterFocusedColumn 1 (Always). c1 (size_gtk.py, which
#   logs each size its content gets) opens as the lone column, centered. Each drag is KWin's
#   Meta+right resize from the middle of a side third, which takes that edge only. The drag stops
#   with the button held for 3 s, and the probe reads c1 during that hold and again after the
#   release. It reads the client's size first, about 1.5 s before the release. The drags: the
#   right edge 150 px out, the left edge 100 px in, the right edge past the screen edge, then
#   under scrollingCenterFocusedColumn 0 (Never) the right edge 300 px in, then 100 px out.
#   scrollingAlwaysCenterSingleColumn is off, so that nothing centers the lone c1 under Never.
# Asserts: during each hold under Always, c1's width is the start width plus or minus twice the
#   drag, c1 is centered on the output, and the last size the client logged changed by the same
#   amount, so the client got its size during the drag. After the release, c1 is where it was
#   during the hold. Past the screen edge, the width stops at the work area and c1 stays centered.
#   Under Never, the left edge stays where it was and the width changes by the drag.
# A FAIL means: the drag moved one edge only, so the strip moved the column at the release, or
#   the client did not get the size that KWin showed.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
SCALE="${PZ_SYMRESIZE_SCALE:-1}"
read -r OX OY OW OH <<< "$(scr Virtual-0)"
if [ "$SCALE" != 1 ]; then
    on_exit 'ksd output.Virtual-0.scale.1 >/dev/null'
    WANTW=$(awk -v w="$OW" -v s="$SCALE" 'BEGIN { printf "%d", w / s + 0.5 }')
    ksd "output.Virtual-0.scale.$SCALE"
    for _ in $(seq 10); do
        sleep 1
        SCR=$(screens)
        read -r OX OY OW OH <<< "$(scr Virtual-0)"
        [ "$OW" = "$WANTW" ] && break
    done
    echo "Virtual-0 $OX,$OY ${OW}x$OH at scale $SCALE"
    [ "$OW" = "$WANTW" ] || stage_fail "Virtual-0 is not $WANTW logical px wide at scale $SCALE (${OW})"
fi
assign Virtual-0 "scrolling:"
gsetting_ok scrollingCenterFocusedColumn "<1>"
gsetting_ok scrollingAlwaysCenterSingleColumn "<false>"
sleep 2
SIZES="$NEST/fresize-symmetric-c1.sizes"
rm -f "$SIZES"
client size_gtk.py c1 "$SIZES" 500 400
sleep 2
activate c1
sleep 1
ids
C1U=$(uuid c1)
[ -n "$C1U" ] || stage_fail "c1 never mapped"
ID="org.pz.size|$C1U"
SPAN=$(PZ org.phosphor_works.Placement.Scrolling.centeredResizeSpan "$ID")
SLOW=$(echo "$SPAN" | grep '^low:' | grep -o -- '-\?[0-9]*')
SEXT=$(echo "$SPAN" | grep '^extent:' | grep -o '[0-9]*')
echo "span of c1: low $SLOW extent $SEXT"
[ -n "$SEXT" ] || stage_fail "the daemon gives no span for c1 under Always ($SPAN)"

# cframe: read c1's frame into X Y W H, whole pixels
cframe() {
    read -r X Y W H <<< "$(rect "$(geo c1)")"
}
# csize: the last content width the client logged
csize() { tail -1 "$SIZES" 2>/dev/null | cut -d' ' -f1; }
CENTRE=$((OX + OW / 2))
cframe
echo "before: c1 $X,$Y ${W}x$H | output $OX $OY ${OW}x$OH"
[ -n "$W" ] || stage_fail "no frame for c1"
[ "$(within $((X + W / 2)) "$CENTRE" 4)" = yes ] || stage_fail "c1 is not centered before the resize ($(geo c1))"

# hold_drag PX PY DX: a Meta+right drag from (PX, PY) by DX px, then the button held for 3 s. The
# drag runs in the background. The caller reads c1 during the hold, then waits for the release.
# The path ends about 0.8 s after the start, and the button comes up about 3.8 s after it.
[ -x "$PZR_FAKEINPUT" ] || stage_fail "no fakeinput binary (the probe needs flag F; run.sh builds it)"
hold_drag() {
    WAYLAND_DISPLAY="$WAYLAND_DISPLAY" "$PZR_FAKEINPUT" abs "$1" "$2" wait 100 keydown 125 wait 50 \
        down right wait 150 path "$1" "$2" $(($1 + $3)) "$2" 15 30 wait 3000 up right wait 50 keyup 125 &
    DRAG_PID=$!
    sleep 2.2
}
release() {
    wait "$DRAG_PID" || stage_fail "fakeinput failed during the drag"
    sleep 2.5
}

# drag NAME EDGE DX WANTW: drag EDGE (left or right) by DX and check c1 during the hold and after
# it under a policy that centers c1. WANTW is the width that the hold must show.
drag() {
    local name="$1" edge="$2" dx="$3" wantw="$4" w0="$W" c0 px hx hw cs hold
    c0=$(csize)
    if [ "$edge" = left ]; then px=$((X + W / 6)); else px=$((X + W * 5 / 6)); fi
    hold_drag "$px" $((Y + H / 2)) "$dx"
    # The client's size first. The geo script reads the frame about 0.1 s after it starts. The
    # button must still be down then, so the drag must still run when geo returns.
    cs=$(csize)
    hold=$(geo c1)
    kill -0 "$DRAG_PID" 2>/dev/null || stage_fail "$name: the hold was read after the release"
    read -r hx _ hw _ <<< "$(rect "$hold")"
    echo "$name, during the hold: c1 $hold, client content ${c0} -> ${cs}"
    release
    cframe
    echo "$name, after the release: c1 $(geo c1)"
    [ "$hw" != "$w0" ] || stage_fail "$name: the Meta+right drag did not resize c1"
    check "$name: c1's width during the hold against $wantw" "$(within "$hw" "$wantw" 4)" = yes
    check "$name: c1 centered during the hold ($CENTRE)" "$(within $((hx + hw / 2)) "$CENTRE" 2)" = yes
    check "$name: the client's content width changed with the frame during the hold" \
        "$(within $((cs - c0)) $((hw - w0)) 4)" = yes
    check "$name: c1's left edge after the release where it was during the hold ($hx)" \
        "$(within "$X" "$hx" 1)" = yes
    check "$name: c1's width after the release as during the hold ($hw)" "$(within "$W" "$hw" 1)" = yes
}

drag "the right edge 150 px out" right 150 $((W + 300))
drag "the left edge 100 px in" left 100 $((W - 200))
# Past the screen edge: the width stops at the span, the work area less the outer gaps.
drag "the right edge past the screen edge" right $((OX + OW - X - W / 6)) "$SEXT"
check "c1 starts where the span starts ($SLOW)" "$(within "$X" "$SLOW" 1)" = yes

# The control: under Never nothing centers, so the drag moves one edge, and there is no span.
gsetting_ok scrollingCenterFocusedColumn "<0>"
sleep 2
SPAN=$(PZ org.phosphor_works.Placement.Scrolling.centeredResizeSpan "$ID")
check "no span for c1 under Never (the empty map, got '$SPAN')" "$SPAN" = ""
# Narrower first, from the right edge, so that the right edge has room for the control drag.
cframe
hold_drag $((X + W * 5 / 6)) $((Y + H / 2)) -300
release
cframe
X0=$X
W0=$W
echo "control start: c1 $(geo c1)"
hold_drag $((X + W * 5 / 6)) $((Y + H / 2)) 100
HOLD=$(geo c1)
kill -0 "$DRAG_PID" 2>/dev/null || stage_fail "control: the hold was read after the release"
read -r HX _ HW _ <<< "$(rect "$HOLD")"
echo "control, during the hold: c1 $HOLD"
release
[ "$HW" != "$W0" ] || stage_fail "control: the Meta+right drag did not resize c1"
check "control: the left edge stays under Never ($X0)" "$(within "$HX" "$X0" 2)" = yes
check "control: the width changes by the drag ($((W0 + 100)))" "$(within "$HW" $((W0 + 100)) 4)" = yes
finish
