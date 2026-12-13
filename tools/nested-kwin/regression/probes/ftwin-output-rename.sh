#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# ftwin-output-rename: when a monitor of the same model leaves or comes back, the id of the other
# monitor flips between its connector-qualified form and its bare form. That monitor keeps its
# tiling on every desktop (workspace#102). Runner: 2 outputs, flag T. Both outputs report one
# manufacturer and model, so their ids are TST:Twin/Virtual-0 and TST:Twin/Virtual-1.
# Staging: the probe makes two desktops, turns Snap Assist off and assigns autotile:master-stack
#   to Virtual-0 on both desktops. On desktop 2 it opens t1, t2 and t3 on Virtual-0, swaps t3 up
#   the stack and raises the master ratio twice. It shows desktop 1 and opens e1 on Virtual-0.
#   Then it disables Virtual-1, so the id of Virtual-0 flips to TST:Twin. It shows desktop 2,
#   then desktop 1. It enables Virtual-1 again, so the id flips back, and shows desktop 2 again.
# Asserts: after each flip, the id of Virtual-0 and its mode on both desktops (autotile). Desktop
#   2 still tiles the three windows in the swapped order, with the master width that the user
#   set, and none of them floats.
# A FAIL means: the tiling of the desktop out of view, its rules or its tuning stayed under the id
#   that the monitor no longer has.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
need_outputs 2
on_exit 'ksd output.Virtual-1.enable >/dev/null'
QUALIFIED="TST:Twin/Virtual-0"
BARE="TST:Twin"
[ "$(screenid Virtual-0)" = "$QUALIFIED" ] \
    || stage_fail "Virtual-0 has the id '$(screenid Virtual-0)', not $QUALIFIED. The twinoutputs library did not take."
setting snapAssistEnabled false
newdesk 1 D2
assignd Virtual-0 1 "autotile:master-stack"
assignd Virtual-0 2 "autotile:master-stack"
sleep 1.5
[ "$(modeof Virtual-0 1)" = 1 ] && [ "$(modeof Virtual-0 2)" = 1 ] \
    || stage_fail "Virtual-0 is not autotile on both desktops ($(modeof Virtual-0 1), $(modeof Virtual-0 2))"
desk 2
for c in t1 t2 t3; do
    open "$c"
    sendto "$c" Virtual-0 || stage_fail "$c not on Virtual-0 ($(geo "$c"))"
done
sleep 2
ids
for c in t1 t2 t3; do
    [ -n "$(uuid "$c")" ] || stage_fail "$c did not map"
done
activate t3
shortcut swap_window_up
sleep 1.5
# The tile batches are kept by screen id, not by connector.
MASTER=$(tileorder "$QUALIFIED" | awk '{ print $1 }')
DEFAULT_WIDTH=$(size "$(geo "$MASTER")")
shortcut increase_master_ratio
sleep 0.8
shortcut increase_master_ratio
sleep 2
ORDER=$(tileorder "$QUALIFIED")
WIDTH=$(size "$(geo "$MASTER")")
[ "$WIDTH" != "$DEFAULT_WIDTH" ] || stage_fail "the master ratio did not change ($WIDTH)"
echo "staged: desktop 2 order '$ORDER', master $MASTER at $WIDTH"
[ "$(echo "$ORDER" | wc -w)" = 3 ] || stage_fail "Virtual-0 does not tile t1..t3 on desktop 2 ($ORDER)"
[ "$ORDER" != "t1 t2 t3" ] || stage_fail "the swap did not change the order ($ORDER)"
desk 1
open e1
sendto e1 Virtual-0 || stage_fail "e1 not on Virtual-0 ($(geo e1))"
sleep 2

# assert_kept ID: Virtual-0 has ID, both desktops are autotile, and desktop 2 still tiles the
# windows in the staged order and size. Ends on desktop 1.
assert_kept() {
    check "$1: the id of Virtual-0" "$(screenid Virtual-0)" = "$2"
    check "$1: the mode of desktop 1 (1 is autotile)" "$(modeof Virtual-0 1)" = 1
    check "$1: the mode of desktop 2 (1 is autotile)" "$(modeof Virtual-0 2)" = 1
    desk 2
    sleep 2
    PZ org.phosphor_works.Placement.Tiling.retile Virtual-0 >/dev/null
    sleep 2
    check "$1: the order on desktop 2" "$(tileorder "$2")" = "$ORDER"
    check "$1: the master size on desktop 2" "$(size "$(geo "$MASTER")")" = "$WIDTH"
    for c in t1 t2 t3; do
        check "$1: $c floats" "$(floating "org.pz.plain|$(uuid "$c")")" = false
    done
    desk 1
}

echo "== Virtual-1 disabled: the id of Virtual-0 flips to its bare form"
dmark
ksd output.Virtual-1.disable
sleep 4
note "rename lines: $(dlog "renamed|renameScreen" | wc -l)"
assert_kept "bare" "$BARE"

echo "== Virtual-1 enabled again: the id of Virtual-0 flips back"
dmark
ksd output.Virtual-1.enable
sleep 5
note "rename lines: $(dlog "renamed|renameScreen" | wc -l)"
assert_kept "qualified" "$QUALIFIED"
finish
