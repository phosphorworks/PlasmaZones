#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f1155-compositor-only-gate: the daemon's compositor-only IPC bridge admits the registered KWin
# effect and refuses any other caller (#1155). Runner: 1 output, no flags.
# Staging: Virtual-0 scrolling with two Wayland tiles s1 and s2, both columns of the strip. The
#   daemon is restarted, and the effect registers again and replays its state.
# Asserts: across the session and the restart both daemons accept the compositor bridge, and
#   neither daemon's log nor the compositor log holds a bridge refusal, so the real bridge is
#   always admitted. The restarted daemon still knows s1's metadata and its strip is the one from
#   before the restart. A call from this shell (another IPC peer) to Scrolling.reportCommittedSize,
#   WindowTracking.pruneStaleWindows and Tiling.windowClosed is answered with ACCESS_DENIED, and
#   the strip is still the same.
# A FAIL means: the gate refused the effect (a report sent before bridge registration, or a bridge
#   handshake failure), or it let a stranger's call through.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
assign Virtual-0 "scrolling:"
sleep 2
open s1
open s2
sleep 2
ids
S1=$(uuid s1)
S2=$(uuid s2)
[ -n "$S1" ] && [ -n "$S2" ] || stage_fail "s1 or s2 never mapped"
STRIP=$(striporder Virtual-0)
echo "Virtual-0's strip: $STRIP"
[ "$(instrip s1)" = yes ] && [ "$(instrip s2)" = yes ] || stage_fail "the strip did not take both s1 and s2 ($STRIP)"

echo "== restart the daemon"
drestart
sleep 4
# Both daemons must have registered the compositor bridge, and neither daemon's log nor the
# compositor log may hold a bridge refusal before the stranger calls below. drestart moved the
# first daemon's log to daemon.log.earlier.
REFUSAL_RE="only the compositor can (call the target 'bridge'|be the bridge)|this connection is not the bridge|the placement host refuses this compositor|ACCESS_DENIED|NOT_COMPOSITOR"
check "compositor bridge handshakes across both daemons" \
    "$(cat "$NEST/daemon.log.earlier" "$NEST/daemon.log" 2>/dev/null | grep -cE 'the compositor is .* with version [0-9]+ of the bridge')" -ge 2
check "bridge refusals in both daemons' logs" \
    "$(cat "$NEST/daemon.log.earlier" "$NEST/daemon.log" 2>/dev/null | grep -cE "$REFUSAL_RE")" -eq 0
check "bridge refusals in the compositor log" \
    "$(elog "$REFUSAL_RE" | wc -l)" -eq 0
check "s1's metadata after the restart" "$(pzctl placement window "$S1" --field appId 2>/dev/null)" '~' "org.pz.plain"
check "Virtual-0's strip after the restart" "$(striporder Virtual-0)" = "$STRIP"

echo "== bridge calls from this shell (non-compositor)"
r=$(pzctl bridge call "Scrolling" reportCommittedSize "[\"org.pz.plain|$S1\",400,300,3000,300]" 2>&1) || true
echo "  reportCommittedSize: $r"
check "reportCommittedSize from a stranger" "$r" '~' "ACCESS_DENIED"
r=$(pzctl bridge call "WindowTracking" pruneStaleWindows '["x"]' 2>&1) || true
echo "  pruneStaleWindows: $r"
check "pruneStaleWindows from a stranger" "$r" '~' "ACCESS_DENIED"
r=$(pzctl bridge call "Tiling" windowClosed "[\"org.pz.plain|$S2\"]" 2>&1) || true
echo "  windowClosed: $r"
check "Tiling.windowClosed from a stranger" "$r" '~' "ACCESS_DENIED"
sleep 1
check "Virtual-0's strip after the stranger's calls" "$(striporder Virtual-0)" = "$STRIP"
finish
