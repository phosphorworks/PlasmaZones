#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fu-snap-hold-title-bar: the snap hold keeps a window in its zone when a rule hides its title bar,
# and records the free size that the window has out of the zone. Runner: 1 output, no flags.
# The probe environment gives RULE. With snapped, the rule hides the title bar while the window
#   is snapped. With zone, it hides the title bar while the window is in zone 2. With always, it
#   hides the title bar everywhere.
# Staging: Snap Assist off, Virtual-0 COLS3. The rule matches the title h1. h1 is a
#   selfresize_qt.py that resizes itself to 500x420 with no configure when the probe sends it
#   SIGUSR1. It opens free, and the probe reads the size of its title bar from its frame. KWin
#   then gives it a 600x500 free frame, so the self-resize changes the free size.
#   snapToZoneByNumber snaps the active h1 into zone 1 before the resize, as the Snap to Zone
#   shortcut does. With zone, a second snapToZoneByNumber moves h1 on to zone 2. The hide then
#   comes after the zone apply, when the zone notice of the daemon reaches the rules.
# Asserts: after the resize, the effect logged a re-assert of the zone for h1, and h1 is back at
#   its zone. The daemon logged the free size: 500x420 with the title bar added for snapped and
#   zone, and 500x420 for always. A float of h1 then gives it that frame size.
# A FAIL means: the re-assert of the title-bar hide reached the hold as a KWin request and ended
#   it, so h1 left its zone at its own size (snapped). Or the free size had the wrong title bar, so
#   the float gave h1 a frame that is one title bar too short or too tall.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
setting snapAssistEnabled false
assign Virtual-0 "$COLS3"
sleep 2
case "${RULE:-}" in
snapped) M=',{"field":"isSnapped","op":"equals","value":true}' ;;
zone)
    # The first eight hex digits of a zone id identify it in COLS3.
    Z2K=$(zoneid "$COLS3" 2 | tr -d '{}' | cut -c1-8)
    [ -n "$Z2K" ] || stage_fail "the id of zone 2 of COLS3 was not read"
    M=',{"field":"zone","op":"contains","value":"'"$Z2K"'"}'
    ;;
always) M='' ;;
*) stage_fail "RULE must be snapped, zone or always (it is '${RULE:-}')" ;;
esac
R='{"actions":[{"value":true,"type":"setHideTitleBar"}],"enabled":true,"id":"{11111111-2222-4333-8444-5555555500c2}","match":{"all":[{"field":"title","op":"equals","value":"h1"}'"$M"']},"name":"probe snap hold title bar","priority":50}'
ADD=$(PZ org.phosphor_works.Placement.Rules.addRule "$R")
echo "addRule: $ADD"
[ "$ADD" = true ] || stage_fail "the rule was not added ($ADD)"
sleep 1
W=500
H=420
qtclient selfresize_qt.py h1 "$W" "$H" usr1
CLIENT=$!
ids
U=$(uuid h1)
[ -n "$U" ] || stage_fail "h1 never mapped"
ID="org.pz.selfresize|$U"
F=$(geo h1)
echo "h1 free: $F"
FW=$(rect "$F" | awk '{ print $3 }')
FH=$(rect "$F" | awk '{ print $4 }')
if [ "$RULE" != always ]; then
    [ "$(nbof "$F")" = false ] || stage_fail "h1 has no title bar while free ($F)"
    [ "$FH" -gt "$H" ] || stage_fail "h1's free frame has no title bar to measure ($F)"
    EXPECT="${FW}x${FH}"
else
    [ "$(nbof "$F")" = true ] || stage_fail "the rule did not hide h1's title bar ($F)"
    EXPECT="${W}x${H}"
fi
[ "$FW" = "$W" ] || stage_fail "h1's frame has side borders, which the probe does not measure ($F)"
# A free frame of another size, so the self-resize changes the free size that the daemon has.
on h1 "w[i].frameGeometry = {x: w[i].frameGeometry.x, y: w[i].frameGeometry.y, width: 600, height: 500};"
sleep 1
F=$(geo h1)
echo "h1 free, resized by KWin: $F"
[ "$(size "$F")" = 600x500 ] || stage_fail "h1 did not take the 600x500 free frame ($F)"

emark
dmark
activate h1 0.5
PZ org.phosphor_works.Placement.Snap.snapToZoneByNumber 1 Virtual-0 > /dev/null
sleep 2
case "$(zoneof "$ID")" in "{"*) ;; *) stage_fail "h1 did not snap into zone 1 ($(zoneof "$ID"))" ;; esac
if [ "$RULE" = zone ]; then
    echo "h1 in zone 1: $(geo h1)"
    activate h1 0.5
    PZ org.phosphor_works.Placement.Snap.snapToZoneByNumber 2 Virtual-0 > /dev/null
    sleep 2
    [ "$(zoneof "$ID")" = "$(zoneid "$COLS3" 2)" ] || stage_fail "h1 did not move to zone 2 ($(zoneof "$ID"))"
fi
Z=$(geo h1)
echo "h1 snapped: $Z"
[ "$(nbof "$Z")" = true ] || stage_fail "the rule did not hide h1's title bar in the zone ($Z)"
[ "$(rect "$Z" | awk '{ print $4 }')" -gt "$H" ] || stage_fail "the zone is not taller than $H px ($Z)"

echo "== h1 resizes itself to ${W}x${H}"
kill -USR1 "$CLIENT" || stage_fail "h1's client (pid $CLIENT) is gone"
sleep 2
A=$(geo h1)
echo "  h1 $A"
elog "Snap hold: [^,]*, window [^ ]*$U.*" | sed 's/^/    /'
dlog "Window [^ ]*$U[^ ]* resized itself in its zone.*" | sed 's/^/    /'
check "re-asserts of h1's zone" "$(elog "Snap hold: re-asserted the zone, window [^ ]*$U" | wc -l)" -ge 1
check "h1 back at its zone after it resized itself" "$(rect "$A")" = "$(rect "$Z")"
check "the free size the daemon recorded" \
    "$(dlog "Window [^ ]*$U[^ ]* resized itself in its zone: free size now" | tail -1 | grep -oE "[0-9]+ x [0-9]+$" | tr -d ' ')" = "$EXPECT"

echo "== h1 floats"
PZ org.phosphor_works.Placement.Snap.toggleFloatForWindow "$ID" "Virtual-0" > /dev/null
sleep 2
G=$(geo h1)
echo "  h1 $G"
check "h1's frame size after the float" "$(size "$G")" = "$EXPECT"
finish
