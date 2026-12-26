#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fu-dbusctx-spoof-refused: a snap-assist thumbnail push from a process that is not the compositor
# is refused with an ACCESS_DENIED error on the placement bridge. Runner: 1 output, no flags.
# Staging: none beyond the session. plasmazonesctl, run from this probe's shell, calls
#   bridge.call Overlay setSnapAssistThumbnail with a 2x2 payload, twice.
# Asserts: both calls answer ACCESS_DENIED "only the compositor can call the target 'bridge'".
# On main (8ca183308): the call answers "(true,)" or "(false,)" with no error.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
KP=$(kwinpid)
[ -n "$KP" ] || stage_fail "no nested kwin_wayland pid for socket $WAYLAND_DISPLAY"
push() {
    pzctl bridge call Overlay setSnapAssistThumbnail \
        '["{00000000-0000-0000-0000-000000000001}",2,2,"AAAAAAAAAAAAAAAAAAAAAA=="]' 2>&1 | tr '\n' ' '
}
R1=$(push) || true
echo "first push: $R1"
check "first push: the error" "$R1" '~' "ACCESS_DENIED"
check "first push: the message" "$R1" '~' "only the compositor can call the target 'bridge'"
sleep 0.5
R2=$(push) || true
echo "second push: $R2"
check "second push: the error" "$R2" '~' "ACCESS_DENIED"
check "second push: the message" "$R2" '~' "only the compositor can call the target 'bridge'"
finish
