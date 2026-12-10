#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f1333-tile-self-resize: a tiled Wayland window that resizes itself after it takes its tile is put
# back in the tile once (issue #1333). Runner: 1 output, flag S.
# Staging: Virtual-0 autotile:master-stack, o1 a plain_gtk and s1 a selfresize_qt.py that takes
#   its tile and, 10 s after it shows, resizes itself to 400x300 with no configure, as Zen Browser
#   goes back to its saved size. Staging gate: both are tiled, and s1 fills a tile wider than
#   400 px before it resizes itself.
# Asserts: after the resize s1 is back at its tile, and the effect logged one re-assert for it.
# A FAIL means: the centering pass had consumed s1's tile when s1 took it, so nothing commanded the
#   tile again and s1 stayed at its own size, centered on its old frame.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
assign Virtual-0 "autotile:master-stack"
sleep 2
open o1 400 300
qtclient selfresize_qt.py s1 400 300 10000
sleep 2
ids
S1=$(uuid s1)
[ -n "$S1" ] || stage_fail "s1 never mapped"
[ "$(tiles Virtual-0 | cut -d' ' -f1)" = 2 ] || stage_fail "o1 and s1 are not both tiled on Virtual-0"
T=$(geo s1)
echo "s1 at its tile: $T | o1 $(geo o1)"
[ "$(rect "$T" | awk '{ print $3 }')" -gt 410 ] || stage_fail "s1 does not fill a tile wider than 400 px ($T)"

echo "== s1 resizes itself to 400x300"
[ "$(grep -c "Autotile tile re-asserted: [^ ]*$S1" "$LOG")" = 0 ] || stage_fail "s1 resized itself before the mark"
emark
sleep 8
A=$(geo s1)
echo "  s1 $A"
elog "Autotile tile re-asserted: [^ ]*$S1.*" | sed 's/^/    /'
check "s1 back at its tile after it resized itself" "$(rect "$A")" = "$(rect "$T")"
check "re-asserts of s1's tile" "$(elog "Autotile tile re-asserted: [^ ]*$S1" | wc -l)" = 1
finish
