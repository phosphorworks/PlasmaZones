#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f1435-float-toggle-title-bar: with Hide title bars on (scope: tiled windows), each float toggle
# leaves the title bar in the state of the window's new placement, in every mode. Runner: 1
# output, no flags.
# Staging: Snap Assist off, hideWindowTitleBars on. p1 and p2 open. For each mode (COLS3 with p1
#   snapped into zone 1, autotile:bsp, scrolling:), p1 is activated and the float shortcut is
#   pressed again and again: first one press at a time with a check after each, then bursts of
#   presses 0.6 s, 0.3 s and 0.15 s apart with a check after each burst.
# Asserts: after each check, p1's title bar is hidden exactly when the daemon does not hold p1
#   floating (noBorder == !floating), for every press in every mode.
# A FAIL means: a title-bar decision read the placement before the toggle committed it, so a
#   snapped or tiled p1 kept its title bar, or a floating p1 kept it hidden (issue #1435).
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
setting snapAssistEnabled false
gsetting_ok hideWindowTitleBars "<true>"
open p1 400 300
open p2 400 300
ids
P1U=$(uuid p1)
[ -n "$P1U" ] || stage_fail "p1 never mapped"
P1="org.pz.plain|$P1U"
press() {
    activate p1 0.2
    shortcut toggle_window_float
}
# state -> "noBorder=B floating=B" for p1
state() { echo "noBorder=$(nbof "$(geo p1)") floating=$(floating "$P1")"; }
# consistent -> yes when p1's title bar matches its placement
consistent() {
    local s
    s=$(state)
    case "$s" in
    "noBorder=true floating=false" | "noBorder=false floating=true") echo yes ;;
    *) echo "no ($s)" ;;
    esac
}
run_mode() {
    local mode="$1" bad=0 n=0 r gap i
    echo "== $mode"
    if [ "$mode" = snapping ]; then
        assign Virtual-0 "$COLS3"
        sleep 2.5
        if [ "$(floating "$P1")" = true ]; then
            press
            sleep 1.5
        fi
        pzctl placement moveToZone "$P1" \
            "{2bb43b1d-3506-40b7-8f2b-e0fe59c0e90e}" >/dev/null
        sleep 1.5
        case "$(zoneof "$P1")" in "{"*) ;; *) stage_fail "p1 did not snap into zone 1 ($(zoneof "$P1"))" ;; esac
        # The zone apply of moveWindowToZone arrives after the daemon's float notice, as the
        # unfloat of the shortcut does.
        check "p1's title bar after moveWindowToZone" "$(consistent)" = yes
    else
        assign Virtual-0 "$mode"
        sleep 3
        if [ "$(floating "$P1")" = true ]; then
            press
            sleep 1.5
        fi
    fi
    [ "$(floating "$P1")" = false ] || stage_fail "p1 is not placed in $mode ($(state))"
    # An activation runs the full decoration sweep, which brings a title bar that a decision
    # missed back to the placement. The presses below start from that state.
    activate p2
    activate p1
    r=$(consistent)
    [ "$r" = yes ] || stage_fail "p1's title bar is wrong after an activation in $mode: $r"
    echo "  placed: $(geo p1)"
    for i in $(seq 10); do
        press
        sleep 1
        r=$(consistent)
        n=$((n + 1))
        [ "$r" = yes ] || { bad=$((bad + 1)); echo "  press $i one at a time: $r"; }
    done
    for gap in 0.6 0.3 0.15; do
        for i in $(seq 6); do
            for _ in $(seq $((i % 3 + 1))); do
                shortcut toggle_window_float
                sleep "$gap"
            done
            sleep 1.5
            r=$(consistent)
            n=$((n + 1))
            [ "$r" = yes ] || { bad=$((bad + 1)); echo "  burst $i, $gap s apart: $r"; }
        done
    done
    check "checks in $mode where p1's title bar does not match its placement, of $n" "$bad" -eq 0
}
run_mode snapping
run_mode "autotile:bsp"
run_mode "scrolling:"
finish
