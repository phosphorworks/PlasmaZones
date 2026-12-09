#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fstrip-epoch-seed: an effect that loads while the daemon already runs retires strip state on its
# first desktop switch (phosphor-works-archive/workspace#29). Runner: 1 output, no flags.
# Staging: two desktops, Virtual-0 scrolling, Snap Assist off, c1 and c2 open as columns on desktop
#   1. The effect is unloaded and loaded again in the running compositor, so the daemon announced
#   the screen's strip before this effect instance connected.
# Asserts: the reloaded effect logs "Loaded strip epochs" with one or more screens, and the first
#   switch to desktop 2 logs "retiring strip state" and no "first epoch".
# A FAIL means: the effect did not read Scrolling.stripEpochs at bring-up, so it took the first
#   announcement as a record and kept the strip state of desktop 1.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
setting snapAssistEnabled false
newdesk 1 D2
assign Virtual-0 "scrolling:"
sleep 2
desk 1
for c in c1 c2; do
    open "$c"
done
sleep 2
ids
echo "staged: desktop $(curdesk) | c1 $(geo c1) | c2 $(geo c2) | strip $(striporder Virtual-0)"
[ "$(striporder Virtual-0)" = "c1 | c2" ] || stage_fail "the strip is not c1 | c2"
echo "== effect reloaded"
emark
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect kwin_effect_plasmazones >/dev/null
sleep 1
[ "$(qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.isEffectLoaded kwin_effect_plasmazones)" = false ] \
    || stage_fail "the effect did not unload"
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.loadEffect kwin_effect_plasmazones >/dev/null
sleep 4
[ "$(qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.isEffectLoaded kwin_effect_plasmazones)" = true ] \
    || stage_fail "the effect did not load again"
SEED=$(elog "Loaded strip epochs for [0-9]+" | tail -1 | grep -oE "[0-9]+" | tail -1)
echo "  seed: $(elog 'Loaded strip epochs.*' | tail -1)"
check "strip epochs loaded at bring-up" "${SEED:-0}" -ge 1
echo "== first switch after the reload"
emark
desk 2
sleep 2
echo "  desktop $(curdesk)"
echo "  strip lines: $(elog 'strip context: .*' | tr '\n' ';' | cut -c1-300)"
check "the first switch retires strip state" "$(elog 'strip context: retiring strip state for' | wc -l)" -ge 1
check "the first switch is not a first epoch" "$(elog 'strip context: first epoch for' | wc -l)" -eq 0
finish
