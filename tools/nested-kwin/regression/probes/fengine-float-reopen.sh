#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fengine-float-reopen: a window that the scrolling engine floated by its own verdict does not make
# the next window of its app open floating. Runner: 1 output, flag S.
# Staging: Virtual-0 scrolling. t is insist_qt.py (app id org.pz.insist) and a is a plain GTK
#   window opened after it. scroll_consume_window from t stacks a under t in one column. t then
#   holds a frame 4 px shorter than the column. That frame fits the work area but not the column
#   beside a, so the engine floats t (the f1156 cross-floor verdict). The user never floats it.
#   t closes, and n, a second insist_qt.py window that follows every configure, opens.
# Asserts: n is not floating and takes a column, and n is not at the frame t closed at.
# When the probe fails, the close capture gave the engine's float to n through the reopen's
#   same-app fallback. n opened floating at t's frame, on top of the strip.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
assign Virtual-0 "scrolling:"
sleep 2
CTL="$NEST/fengine-t.ctl"
qtclient insist_qt.py t "$CTL" 0 0
open a 400 300
sleep 1
ids
TU=$(uuid t)
[ -n "$TU" ] || stage_fail "t never mapped"
[ -n "$(uuid a)" ] || stage_fail "a never mapped"
[ "$(striporder Virtual-0)" = "t | a" ] || stage_fail "the strip is not [t | a] ($(striporder Virtual-0))"
activate t
shortcut scroll_consume_window
sleep 2.5
[ "$(striporder Virtual-0)" = "t+a" ] || stage_fail "consume did not stack a under t ($(striporder Virtual-0))"

# rd CAPTION: CAPTION's frame into RX RY RW RH, whole pixels
rd() {
    local g
    g=$(geo "$1")
    [ -n "$g" ] || stage_fail "no frame for $1"
    read -r RX RY RW RH _ <<< "$g"
    RX=${RX%.*}
    RY=${RY%.*}
    RW=${RW%.*}
    RH=${RH%.*}
}
rd t
TY=$RY
TH=$RH
rd a
AY=$RY
AH=$RH
GAP=$((AY - TY - TH))
SPAN=$((AY + AH - TY))
[ -r "$CTL.size" ] || stage_fail "t wrote no client size to $CTL.size"
read -r _ CH0 < "$CTL.size"
[[ "$CH0" =~ ^[0-9]+$ ]] || stage_fail "t wrote no client height to $CTL.size ($CH0)"
TB=$((TH - CH0))
[ "$GAP" -ge 0 ] && [ "$GAP" -lt 40 ] || stage_fail "t and a are not stacked one above the other (gap $GAP)"
[ "$(within "$TH" "$AH" 4)" = yes ] || stage_fail "t and a do not split the column evenly ($TH vs $AH)"
# The engine floats t only when the gap and a's minimum together pass 5 (f1156-cross-floor).
[ "$GAP" -ge 6 ] || stage_fail "the gap between t and a is $GAP, and the float needs the default inner gap"
dmark
printf '0 %s\n' $((SPAN - 4 - TB)) > "$CTL"
sleep 4
[ "$(floating "$TU")" = true ] || stage_fail "the engine did not float t ($(geo t), strip $(striporder Virtual-0))"
TFRAME=$(rect "$(geo t)")
echo "t floated by the engine at $TFRAME"

ckill t || stage_fail "no test client pid for t"
sleep 3
qtclient insist_qt.py n /dev/null 0 0
sleep 2
ids
NU=$(uuid n)
[ -n "$NU" ] || stage_fail "n never mapped"
GN=$(geo n)
[ -n "$GN" ] || stage_fail "no frame for n"
echo "n: $GN floating=$(floating "$NU") strip $(striporder Virtual-0)"
dlog "takeForReopen: [^ ]* consumed [^ ]*org.pz.insist.*" | sed 's/^/    /'
check "n is not floating" "$(floating "$NU")" = false
check "n takes a column" "$(instrip n)" = yes
check "n is not at t's closing frame" "$(rect "$GN")" != "$TFRAME"
finish
