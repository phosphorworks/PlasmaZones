#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fpip-recenter: a scrolling column whose client answers every configure with its own 16:9 frame,
# one pixel wider than the column, stays centered across the column on every later batch. It never
# goes back to the top of the column. Runner: 1 output, flags US.
# Staging: Virtual-0 scrolling. pip is an untiledclient in aspect mode, as the Picture-in-Picture
#   window of Firefox: for an even column W wide it commits W + 1 by (W + 1) * 9 / 16. ob and oc
#   are untiledclients in obey mode, each in a column of its own, so the strip is wider than the
#   output. A KWin script prints each frame of pip. The probe then moves the focus between pip and
#   oc 6 times, and each move scrolls the strip and sends a strip batch.
#   Last, with smart gaps on, ob and oc close, so the strip offers pip a column without the gaps.
#   pip answers it with a frame a few pixels larger than before.
# Asserts: pip rests centered across its column, and no frame of pip on the output during the
#   focus moves leaves that centered position. A frame in the park below the output is no frame on
#   the output. After ob and oc close, pip ends centered across its new column.
# The old build (main before the fix): the batch carries a client's committed size forward only
#   when the size fits the column (ScrollDecisions::mayCarryCommittedSize). pip is a pixel wider
#   than its column, which is rounding to the engine (CommittedSizeTolerancePx). So nothing widens
#   the column, and every batch offers pip the whole column again at the column's top. pip answers
#   at its own size there, and the centering pass moves it back down: one frame at the top for
#   each focus move. pip answers the offer without the gaps with a size within a few pixels of the
#   one before. The effect reads that as a client that ignored the offer (WaylandNudgeDecisions), so
#   it sends the offer again with a KWin tile state. Nothing reads the answer to that again, and pip stays at the top
#   of its column.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
# colrect: the column that the last strip batch since emark gave pip, from the effect's log, as
# "X Y W H"
colrect() {
    elog "Autotile tile request: \"pip\\|[^\"]*\" QRect= QRect\([-0-9]+,[-0-9]+ [0-9]+x[0-9]+\)" | tail -1 \
        | grep -oE "[-0-9]+,[-0-9]+ [0-9]+x[0-9]+" | tr ',x' '  '
}
assign Virtual-0 "scrolling:"
sleep 2
SCR=$(screens)
read -r _ _ _ OUTH <<< "$(scr Virtual-0)"
[ -n "${OUTH:-}" ] || stage_fail "no geometry for Virtual-0"
emark
uclient pip aspect
uclient ob obey
uclient oc obey
sleep 2
ids
[ -n "$(uuid pip)" ] || stage_fail "pip never mapped"
[ -n "$(uuid ob)" ] && [ -n "$(uuid oc)" ] || stage_fail "ob or oc never mapped"
[ "$(striporder Virtual-0)" = "pip | ob | oc" ] \
    || stage_fail "the strip is not [pip | ob | oc] ($(striporder Virtual-0))"
activate pip
sleep 2

read -r CX CY CW CH <<< "$(colrect)"
[ -n "${CH:-}" ] || stage_fail "no strip batch for pip in the compositor log"
P=$(geo pip)
read -r _ PY PW PH _ <<< "$(rect "$P")"
echo "pip column $CX,$CY ${CW}x$CH | pip $P | ob $(geo ob) | oc $(geo oc)"
[ "$PW" -eq $((CW + 1)) ] || stage_fail "pip is not one pixel wider than its column ($PW against $CW)"
[ "$PH" -lt $((CH - 20)) ] || stage_fail "pip is not shorter than its column ($PH against $CH)"
WANT=$((CY + (CH - PH) / 2))
check "pip rests centered across its column at y $WANT" "$(within "$PY" "$WANT" 1)" = yes

# Print every frame of pip while the focus moves.
NONCE="PIPF$RANDOM$RANDOM"
WATCH="$NEST/fpip-watch-$RANDOM.js"
cat > "$WATCH" << EOF
workspace.windowList().forEach(function (w) {
    if (w.caption !== "pip") {
        return;
    }
    w.frameGeometryChanged.connect(function () {
        const g = w.frameGeometry;
        print("$NONCE " + g.x + " " + g.y + " " + g.width + " " + g.height);
    });
});
EOF
SID=$(qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript "$WATCH" fpipwatch 2>&1)
[ "$SID" -ge 0 ] 2> /dev/null || stage_fail "KWin did not load the frame watcher ($SID)"
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.start > /dev/null 2>&1
on_exit "qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript fpipwatch > /dev/null 2>&1; rm -f '$WATCH'"
sleep 1
emark
for _ in 1 2 3; do
    activate oc
    sleep 1.5
    activate pip
    sleep 1.5
done
BATCHES=$(elog "Autotile tile request: \"pip\\|" | wc -l)
[ "$BATCHES" -ge 3 ] || stage_fail "the focus moves sent pip only $BATCHES strip batches"
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript fpipwatch > /dev/null 2>&1

FRAMES=$(grep "js: $NONCE " "$LOG" | sed "s/.*js: $NONCE //")
# Each focus move scrolls the strip and moves pip, so the watcher prints frames on every build.
NFRAMES=$(echo "$FRAMES" | awk -v outh="$OUTH" 'NF == 4 && $2 < outh' | wc -l)
[ "$NFRAMES" -ge 3 ] || stage_fail "the watcher printed only $NFRAMES frames of pip on the output"
echo "frames of pip during the focus moves ($BATCHES strip batches):"
echo "${FRAMES:-(none)}" | sed 's/^/    /' | head -40
OFF=$(echo "$FRAMES" | awk -v want="$WANT" -v outh="$OUTH" \
    'NF == 4 && $2 < outh { d = $2 - want; if (d < 0) d = -d; if (d > 1) n++ } END { print n + 0 }')
check "frames of pip on the output away from its centered y $WANT" "$OFF" = 0
P2=$(geo pip)
read -r _ PY2 _ _ _ <<< "$(rect "$P2")"
check "pip ends centered across its column at y $WANT" "$(within "$PY2" "$WANT" 1)" = yes

echo "== ob and oc close with smart gaps on, so pip's column is offered again without its gaps"
gsetting_ok scrollingSmartGaps "<true>"
sleep 1
emark
on ob "w[i].closeWindow();"
on oc "w[i].closeWindow();"
sleep 3
read -r _ CY2 _ CH2 <<< "$(colrect)"
[ -n "${CH2:-}" ] && [ "$CH2" != "$CH" ] || stage_fail "no new column height for pip after ob and oc closed"
P3=$(geo pip)
read -r _ PY3 _ PH3 _ <<< "$(rect "$P3")"
echo "pip column height $CH2 at y $CY2 | pip $P3"
elog "Wayland client ignored non-tiled resize for \"pip\\|.*" | head -2 | sed 's/^/    /'
WANT2=$((CY2 + (CH2 - PH3) / 2))
check "pip ends centered across its new column at y $WANT2" "$(within "$PY3" "$WANT2" 1)" = yes
finish
