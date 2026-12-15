#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fcross-host-placement: core placement behavior (layout assignment, autotile tiling, floating and
# unfloating on both tiling and snapping outputs, zone snap and float toggle, and workspace
# creation and switching) holds identically on KWin and Phosphor. Runner: 2 outputs, no flags.
# Staging: Snap Assist off, OUT0 assigned COLS3 (snapping), OUT1 assigned autotile:bsp. Two
#   windows (t1, t2) open on OUT1 and one window (s1) opens on OUT0 and snaps into zone 1.
# Asserts: layouts read back on both outputs; t1 and t2 tile on OUT1; floating t1 removes it from
#   OUT1 tiles and expands t2; unfloating t1 re-tiles both; snapping s1 puts it in zone 1 on OUT0;
#   floating s1 clears its zone and saves pre-float zone 1; toggle_window_float snaps s1 back into
#   zone 1; creating and switching to desktop 2 updates curdesk.
# A FAIL means: a placement operation diverged between hosts or broke in the shared runtime path.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
need_outputs 2
ZONE1=$(zoneid "$COLS3" 1)
[ -n "$ZONE1" ] || stage_fail "COLS3 has no zone 1"

gsetting_ok snapAssistEnabled "<false>"
assign "$OUT0" "$COLS3"
assign "$OUT1" "autotile:bsp"
sleep 2

check "$OUT0 assigned COLS3" "$(PZ org.phosphor_works.Placement.LayoutRegistry.getLayoutForScreen "$OUT0" | tr -d ' \n')" = "$COLS3"
check "$OUT1 assigned autotile:bsp" "$(PZ org.phosphor_works.Placement.LayoutRegistry.getLayoutForScreen "$OUT1" | tr -d ' \n')" = "autotile:bsp"

for c in t1 t2 s1; do
    open "$c" 300 300
    case "$c" in t*) out="$OUT1" ;; *) out="$OUT0" ;; esac
    sendto "$c" "$out" || stage_fail "$c not on $out ($(geo "$c"))"
done
ids
T1=$(uuid t1)
T2=$(uuid t2)
S1=$(uuid s1)
[ -n "$T1" ] && [ -n "$T2" ] && [ -n "$S1" ] || stage_fail "a window never mapped (T1='$T1' T2='$T2' S1='$S1')"

ID_T1="org.pz.plain|$T1"
ID_T2="org.pz.plain|$T2"
ID_S1="org.pz.plain|$S1"

PAIR0=$(frames t1 t2)
W2_TILED=$(rect "$(geo t2)" | awk '{ print $3 }')
TL0=$(tiles "$OUT1")
echo "initial OUT1 ($OUT1): $PAIR0 (t2 width=$W2_TILED) | tiles $TL0"
check "t1 and t2 both tiled on $OUT1" "$TL0" '~' "^2 "
check "t1 is in $OUT1 tiles" "$TL0" '~' "'${T1: -8}'"
check "t2 is in $OUT1 tiles" "$TL0" '~' "'${T2: -8}'"

echo "== float and unfloat t1 on $OUT1"
PZ org.phosphor_works.Placement.WindowTracking.setWindowFloating "$ID_T1" true >/dev/null
sleep 2
PAIR1=$(frames t1 t2)
W2_FLOAT=$(rect "$(geo t2)" | awk '{ print $3 }')
TL1=$(tiles "$OUT1")
echo "  floated t1: $PAIR1 (t2 width=$W2_FLOAT) | tiles $TL1"
check "t1 floated expands t2 width" "$W2_FLOAT" -gt "$W2_TILED"
check "t1 floated leaves 1 tile on $OUT1" "$TL1" '~' "^1 "
check "t2 remains in $OUT1 tiles" "$TL1" '~' "'${T2: -8}'"
check "t1 floated leaves $OUT1 tiles" "$TL1" '!~' "'${T1: -8}'"
check "t1 reads floating" "$(floating "$ID_T1")" = true

PZ org.phosphor_works.Placement.WindowTracking.setWindowFloating "$ID_T1" false >/dev/null
sleep 2
TL2=$(tiles "$OUT1")
echo "  unfloated t1: $(frames t1 t2) | tiles $TL2"
check "t1 unfloated returns to 2 tiles" "$TL2" '~' "^2 "
check "t1 unfloated is back in $OUT1 tiles" "$TL2" '~' "'${T1: -8}'"
check "t1 reads not floating" "$(floating "$ID_T1")" = false

echo "== snap, float and toggle-float s1 on $OUT0"
PZ org.phosphor_works.Placement.Snap.moveWindowToZone "$ID_S1" "$ZONE1" >/dev/null
sleep 2
echo "  s1 snapped: $(geo s1) zone=$(zoneof "$ID_S1")"
check "s1 snapped into zone 1" "$(zoneof "$ID_S1")" = "$ZONE1"
check "s1 stays on $OUT0" "$(outof "$(geo s1)")" = "$OUT0"

PZ org.phosphor_works.Placement.WindowTracking.setWindowFloating "$ID_S1" true >/dev/null
sleep 2
echo "  s1 floated: $(geo s1) floating=$(floating "$ID_S1") zone='$(zoneof "$ID_S1")'"
check "s1 reads floating" "$(floating "$ID_S1")" = true
check "s1 left zone 1" "$(zoneof "$ID_S1")" = ""
check "s1 keeps zone 1 as pre-float zone" \
    "$(PZ org.phosphor_works.Placement.WindowTracking.getPreFloatZone "$ID_S1" | paste -sd' ')" = "true $ZONE1"

activate s1
shortcut toggle_window_float
sleep 2
echo "  s1 after toggle_window_float: $(geo s1) floating=$(floating "$ID_S1") zone=$(zoneof "$ID_S1")"
check "toggle_window_float snaps s1 back into zone 1" "$(zoneof "$ID_S1")" = "$ZONE1"
check "s1 reads not floating after toggle" "$(floating "$ID_S1")" = false

echo "== workspace creation and switch"
newdesk 1 D2
desk 2
CD=$(curdesk)
echo "  curdesk: $CD"
check "switched to desktop 2" "$CD" '~' "^2 of [2-9]"
desk 1
finish
