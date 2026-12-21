#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fu-dbusctx-thumbnail-admitted: the effect's snap-assist thumbnail push is admitted by the
# compositor trust gate, with kwin_wayland as the session's own compositor (no wrapper).
# Runner: 1 output, flag F, PHOSPHOR_THUMBNAIL_TRACE=1 in the compositor's environment (kenv).
#   The -pixels row adds PHOSPHOR_DMABUF_THUMBNAILS=0, so the pushes take the raw-pixel
#   setSnapAssistThumbnail path instead of the dma-buf one. It also gives the probe
#   THUMBNAIL_PATH=pixels. THUMBNAIL_PATH is dma-buf when it is not set, and any other value
#   fails the stage. The -keyboard row gives the probe ORDER=keyboard. ORDER is drag when it is
#   not set, and any other value fails the stage.
# Staging: Snap Assist on, Virtual-0 COLS3, three windows a, b, c. a is Alt-dragged into zone 1,
#   so Snap Assist opens with b and c as candidates and the effect captures and pushes their
#   thumbnails, logging one "result=" trace line per push.
#   With ORDER=keyboard, no overlay draws before Snap Assist. The navigation OSD and the layout
#   switch OSD are off. a snaps to zone 1 with the snap_to_zone_1 shortcut, which opens no Snap
#   Assist, and an assignment of COLS2 then resnaps a. The resnap opens Snap Assist for the empty
#   zone. The row guards the daemon's knowledge of its Vulkan device: until it knows the device,
#   it answers notReady, and the effect sends raw pixels for that window. The row passes because
#   the warm-up at daemon start maps the passive overlay shell for one frame, so the device is
#   known before any snap.
# Asserts, every row: the daemon logs "compositor: pid <kwin> trusts its children false" and
#   "trustIfCompositor: admitted <name> pid= <kwin> compositor= <kwin>" (the equality arm), with
#   <kwin> the pid of the nested kwin_wayland. It logs no "trustIfCompositor: rejecting" line.
#   Snap Assist opens. At least one push logs result=accepted, and none logs result=error. The
#   daemon logs no "authenticateKwinSender: refused" line.
# Asserts, dma-buf rows: the effect announces "path: dma-buf", and at least one dma-buf push logs
#   result=accepted, and none logs result=notready. The effect logs no "rest of this session"
#   line, which says that it went to raw pixels. The import runs on the render thread when a card
#   loads its thumbnail, so the probe waits (10 s at most) until the daemon logs one import line
#   per window with an accepted dma-buf push. Then at least one import logs "created GPU
#   thumbnail texture", and no other "dmabuf import:" line appears. Such a line reports a buffer
#   that the daemon accepted and could not show. Its card has no thumbnail, and the effect never
#   falls back to pixels for it. A "dmabuf provider: refusing" line is not one. That line comes
#   with an accepted=false reply, and the effect captures the window again. When the daemon
#   refuses every dma-buf push (a Vulkan device that cannot import), the row cannot test the
#   import, and the stage fails. The keyboard row asserts the same.
# Asserts, pixel row: the effect announces "path: pixels", and the daemon logs no import line.
# On main (8ca183308): the gate is validateExeAndTrust, which logs "validateExeAndTrust: cannot
#   resolve /proc/<kwin>/exe — rejecting" where kwin_wayland carries a file capability, and no
#   "trustIfCompositor:" lines exist.
# On main before the LINEAR export target: on radeonsi, every push exports a texture with an
#   implicit modifier, and the daemon imports it as LINEAR. A padded buffer fails its import with a
#   "dmabuf import:" line, and a tight one draws stripes, which no log line shows.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
case "${THUMBNAIL_PATH:-dma-buf}" in
dma-buf | pixels) ;;
*) stage_fail "THUMBNAIL_PATH must be dma-buf or pixels (it is '$THUMBNAIL_PATH')" ;;
esac
case "${ORDER:-drag}" in
drag | keyboard) ;;
*) stage_fail "ORDER must be drag or keyboard (it is '$ORDER')" ;;
esac
kwjs_ok
KP=$(kwinpid)
[ -n "$KP" ] || stage_fail "no nested kwin_wayland pid for socket $WAYLAND_DISPLAY"
grep -q "PHOSPHOR_THUMBNAIL_TRACE set" "$LOG" || note "the effect has not announced the thumbnail trace yet (it does at the first capture)"
dlog "compositor: pid.*|trustIfCompositor: .*|validateExeAndTrust: .*" | head -6 | sed 's/^/    /'
check "the compositor read (nested kwin $KP, no wrapper)" \
    "$(dlog "compositor: pid $KP trusts its children false" | wc -l)" -ge 1
check "trustIfCompositor admitted the nested kwin" \
    "$(dlog "trustIfCompositor: admitted [^ ]+ pid= $KP compositor= $KP" | wc -l)" -ge 1
check "trustIfCompositor refusals" "$(dlog "trustIfCompositor: rejecting" | wc -l)" -eq 0
setting snapAssistEnabled true
assign Virtual-0 "$COLS3"
sleep 1.5
for c in a b c; do
    open "$c" 300 300
done
read -r _ _ SW SH <<< "$(scr Virtual-0)"
emark
dmark
if [ "${ORDER:-drag}" = keyboard ]; then
    # No overlay draws before Snap Assist: no OSD for the snap or the layout
    # switch, and no drag overlay. The resnap after the layout switch puts a
    # back in its zone and opens Snap Assist for the empty zones.
    gsetting_ok showNavigationOsd "<false>"
    gsetting_ok showOsdOnLayoutSwitch "<false>"
    activate a 0.5
    shortcut snap_to_zone_1
    sleep 1
    assign Virtual-0 "$COLS2"
else
    altdrag a $((SW / 6)) $((SH / 2))
fi
sleep 4
echo "a after the drop: $(geo a)"
# The probe reads the line of the daemon. The effect logs no "Snap Assist shown" line since its
# handlers moved to the shared libraries, so a check of the effect log could only stage-fail.
dlog "showSnapAssist: screen=.*" | sed 's/^/    /'
[ "$(dlog "showSnapAssist: screen=" | wc -l)" -ge 1 ] || stage_fail "Snap Assist did not open after the drop"
elog "result=[a-z]+" | sed 's/^/    /'
check "thumbnail pushes with result=accepted" "$(elog "result=accepted" | wc -l)" -ge 1
check "thumbnail pushes with result=error" "$(elog "result=error" | wc -l)" -eq 0
check "authenticateKwinSender refusals" "$(dlog "authenticateKwinSender: refused" | wc -l)" -eq 0
if [ "${THUMBNAIL_PATH:-dma-buf}" = pixels ]; then
    check "the effect takes the raw-pixel path" "$(grep -c "path: pixels" "$LOG")" -ge 1
    sleep 2
    check "dma-buf import lines in the pixel row" "$(dlog "dmabuf import: " | wc -l)" -eq 0
    finish
fi
check "the effect takes the dma-buf path" "$(grep -c "path: dma-buf" "$LOG")" -ge 1
# The probe expects one line for each window. The store keeps the latest buffer of each window,
# and a card imports it once.
ACCEPTED=$(elog "dmabuf \"[^\"]*\" .*result=accepted" | grep -o "dmabuf \"[^\"]*\"" | sort -u | wc -l)
if [ "$ACCEPTED" -eq 0 ] && [ "$(elog "dmabuf \"[^\"]*\" .*result=rejected" | wc -l)" -ge 1 ]; then
    stage_fail "the daemon refused every dma-buf push, so the import cannot be tested here"
fi
check "windows with a dma-buf push with result=accepted" "$ACCEPTED" -ge 1
check "raw-pixel fallback lines" "$(elog "rest of this session" | wc -l)" -eq 0
# The daemon knows its device before the first snap, so no push gets notReady. A notReady push
# would still show its thumbnail, as raw pixels, so the checks above alone cannot see it.
check "thumbnail pushes with result=notready" "$(elog "result=notready" | wc -l)" -eq 0
# The import runs on the render thread when a card loads its thumbnail, which can be after the
# pushes above. Wait for one import line per window instead of a fixed time.
for _ in $(seq 1 40); do
    [ "$(dlog "dmabuf import: " | wc -l)" -ge "$ACCEPTED" ] && break
    sleep 0.25
done
dlog "dmabuf import: |dmabuf provider: refusing" | grep -v "created GPU thumbnail texture" | head -3 | sed 's/^/    /'
check "dma-buf imports that made a GPU texture" "$(dlog "dmabuf import: created GPU thumbnail texture" | wc -l)" -ge 1
check "accepted dma-bufs that failed to import" \
    "$(dlog "dmabuf import: " | grep -vc "created GPU thumbnail texture")" -eq 0
finish
