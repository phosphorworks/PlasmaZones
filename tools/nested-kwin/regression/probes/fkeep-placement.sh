#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fkeep-placement: the KeepPlacement rule action keeps a window in the zone, tile or column that its
# engine placed it in, with one mechanism in every mode. A window without the rule keeps the
# default of its mode. Runner: 1 output, flags UFS. PZ_FKEEP_MODE picks the scene.
# Staging: a rule keepPlacement=true matches app id lk. lk and fr are untiledclients in obey mode:
#   each takes every configure, resizes itself to 640x480 on SIGUSR1 and asks for a maximize on
#   SIGUSR2. fr has no rule. Snap Assist off.
#   snap     COLS3, lk in zone 1 and fr in zone 3.
#   tile     autotile:master-stack, lk and fr tiled.
#   scroll   scrolling, lk and fr in columns.
#   restart  COLS3, lk in zone 1, then the daemon restarts.
#   resnap   COLS3, lk in zone 1, then the output scale goes to 1.25 and the zones resnap lk.
# Asserts:
#   snap     lk goes back to its zone after it resizes itself and after it maximizes itself, fr
#            keeps 640x480. In zone 2, the lock stops after 6 put-backs and logs it once. After a
#            user resize of lk in zone 1, lk keeps the user's size.
#   tile     the first self-resize of each goes back (the autotile hold, issue #1333). The second
#            goes back for lk only. lk goes back to its tile after it maximizes itself.
#   scroll   lk keeps its column size after it resizes itself and after it maximizes itself. fr's
#            column takes fr's own width, 640.
#   restart  after the restart lk goes back to zone 1 when it resizes itself.
#   resnap   lk goes back to the resnapped zone 1, not to the old one.
# A FAIL means: the lock did not act in that mode, it acted on a window without the rule, it did
#   not stop at its budget, it undid the user's own resize, or it kept a stale target.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
MODE="${PZ_FKEEP_MODE:-snap}"
R='{"actions":[{"value":true,"type":"keepPlacement"}],"enabled":true,"match":{"all":[{"field":"appId","op":"equals","value":"lk"}]},"name":"probe fkeep-placement","priority":50}'
RID=$(rule_add "$R") || stage_fail "rules.save refused the keepPlacement rule"
on_exit "rule_remove '$RID'"
sleep 1
snapto() { pzctl placement moveToZone "$1" "$2" Virtual-0 >/dev/null; }
puts() { elog "Placement lock puts [^ ]*$1" | wc -l; }
LK=""
FR=""
open_pair() {
    uclient lk obey
    uclient fr obey
    sleep 1
    ids
    LK="lk|$(uuid lk)"
    FR="fr|$(uuid fr)"
    [ "$LK" != "lk|" ] && [ "$FR" != "fr|" ] || stage_fail "lk or fr never mapped"
}
selfresize_both() {
    usig lk USR1
    usig fr USR1
    sleep 2.5
}
maximize_lk() {
    emark
    usig lk USR2
    sleep 2.5
    A=$(geo lk)
    echo "  lk after it maximized itself: $A"
    check "lk back at $1 after it maximized itself" "$(rect "$A")" = "$(rect "$2")"
    check "lk maximized" "$(maxof "$A")" = 0
    check "lock put-backs of lk" "$(puts "$(uuid lk)")" -ge 1
}
case "$MODE" in
snap | restart | resnap)
    setting snapAssistEnabled false
    assign Virtual-0 "$COLS3"
    sleep 2
    open_pair
    snapto "$LK" 1
    snapto "$FR" 3
    sleep 2
    Z1=$(geo lk)
    echo "lk in zone 1: $Z1 | fr in zone 3: $(geo fr)"
    [ "$(size "$Z1")" != 640x480 ] || stage_fail "lk did not take zone 1"
    case "$MODE" in
    snap)
        echo "== lk and fr resize themselves"
        emark
        selfresize_both
        check "lk back in zone 1" "$(rect "$(geo lk)")" = "$(rect "$Z1")"
        check "fr keeps its own size" "$(size "$(geo fr)")" = 640x480
        check "lock put-backs of fr" "$(puts "$(uuid fr)")" = 0
        echo "== lk maximizes itself"
        maximize_lk "zone 1" "$Z1"
        echo "== lk in zone 2 resizes itself 7 times"
        snapto "$LK" 2
        sleep 2
        Z2=$(geo lk)
        emark
        for _ in 1 2 3 4 5 6 7; do
            usig lk USR1
            sleep 1.3
        done
        sleep 1
        echo "  lk $(geo lk)"
        elog "Placement lock stops.*" | sed 's/^/    /'
        check "lock put-backs of lk in zone 2" "$(puts "$(uuid lk)")" = 6
        check "lock stops logged" "$(elog "Placement lock stops for [^ ]*$(uuid lk)" | wc -l)" = 1
        check "lk keeps its own size after the budget" "$(size "$(geo lk)")" = 640x480
        echo "== the user resizes lk in zone 1"
        snapto "$LK" 1
        sleep 2
        [ "$(rect "$(geo lk)")" = "$(rect "$Z1")" ] || stage_fail "lk did not go back to zone 1 ($(geo lk))"
        read -r cx cy <<< "$(centre lk)"
        emark
        metaresize "$cx" "$cy" -120 -100
        sleep 1
        U=$(geo lk)
        echo "  lk after the user resize: $U"
        check "lk keeps the user's size" "$(size "$U")" != "$(size "$Z1")"
        check "lock put-backs after the user resize" "$(puts "$(uuid lk)")" = 0
        ;;
    restart)
        echo "== the daemon restarts"
        drestart
        sleep 4
        emark
        usig lk USR1
        sleep 2.5
        A=$(geo lk)
        echo "  lk after it resized itself: $A"
        check "lk back in zone 1 after the restart" "$(rect "$A")" = "$(rect "$Z1")"
        check "lock put-backs of lk" "$(puts "$(uuid lk)")" -ge 1
        ;;
    resnap)
        echo "== the output scale goes to 1.25"
        on_exit 'ksd output.Virtual-0.scale.1 >/dev/null'
        ksd output.Virtual-0.scale.1.25
        sleep 4
        N1=$(geo lk)
        echo "  lk after the resnap: $N1"
        [ "$(rect "$N1")" != "$(rect "$Z1")" ] || stage_fail "the scale change did not resnap lk ($N1)"
        emark
        usig lk USR1
        sleep 2.5
        A=$(geo lk)
        echo "  lk after it resized itself: $A"
        check "lk back in the resnapped zone 1" "$(rect "$A")" = "$(rect "$N1")"
        ;;
    esac
    ;;
tile)
    assign Virtual-0 "autotile:master-stack"
    sleep 2
    open_pair
    [ "$(tiles Virtual-0 | cut -d' ' -f1)" = 2 ] || stage_fail "lk and fr are not both tiled"
    TL=$(geo lk)
    TF=$(geo fr)
    echo "lk tile $TL | fr tile $TF"
    echo "== the first self-resize"
    emark
    selfresize_both
    check "lk back at its tile" "$(rect "$(geo lk)")" = "$(rect "$TL")"
    check "fr back at its tile (the hold)" "$(rect "$(geo fr)")" = "$(rect "$TF")"
    echo "== the second self-resize"
    emark
    selfresize_both
    check "lk back at its tile" "$(rect "$(geo lk)")" = "$(rect "$TL")"
    check "fr keeps its own size" "$(size "$(geo fr)")" = 640x480
    check "lock put-backs of fr" "$(puts "$(uuid fr)")" = 0
    echo "== lk maximizes itself"
    maximize_lk "its tile" "$TL"
    ;;
scroll)
    assign Virtual-0 "scrolling:"
    sleep 2
    open_pair
    CL=$(geo lk)
    echo "lk column $CL | fr column $(geo fr)"
    [ "$(size "$CL")" != 640x480 ] || stage_fail "lk did not take its column"
    emark
    selfresize_both
    echo "  lk $(geo lk) | fr $(geo fr)"
    check "lk keeps its column size" "$(size "$(geo lk)")" = "$(size "$CL")"
    check "fr's column takes fr's width" "$(rect "$(geo fr)" | awk '{ print $3 }')" = 640
    check "lock put-backs of fr" "$(puts "$(uuid fr)")" = 0
    echo "== lk maximizes itself"
    emark
    usig lk USR2
    sleep 2.5
    A=$(geo lk)
    echo "  lk $A"
    check "lk keeps its column size after it maximized itself" "$(size "$A")" = "$(size "$CL")"
    check "lk maximized" "$(maxof "$A")" = 0
    ;;
*) stage_fail "unknown PZ_FKEEP_MODE $MODE" ;;
esac
echo "== effect log"
elog "Placement lock.*|Wayland client.*|re-asserted.*" | sed 's/^/    /' | head -20
finish
