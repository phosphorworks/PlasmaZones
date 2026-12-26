#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fu-dbusctx-settings-errors: the settings IPC target answers a bad request with an error at once
# instead of leaving the caller waiting. Runner: 1 output, no flags.
# Staging: none beyond the session. plasmazonesctl settings calls, timed.
# Asserts: settings.get ["noSuchSetting"] answers NO_KEY "no setting 'noSuchSetting'" in under 3 s;
#   settings.get [""] answers NO_KEY "no setting ''"; settings.set {"borderWidth":"bogus"} answers
#   INVALID_ARG; settings.get ["borderWidth"] answers a numeric value.
# On main (8ca183308): the error reply never reaches the caller, so each bad request runs into the
#   5 s timeout ("Timeout was reached") and the daemon logs Qt's "could not send reply message".
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
# call ARGS...: a plasmazonesctl settings call; sets REPLY (one line), RC and MS (elapsed)
call() {
    local t0 t1 raw
    t0=$(date +%s%N)
    raw=$(pzctl settings "$@" 2>&1)
    RC=$?
    REPLY=$(printf '%s' "$raw" | tr '\n' ' ')
    t1=$(date +%s%N)
    MS=$(((t1 - t0) / 1000000))
    echo "  settings $*: (rc=$RC) $REPLY (${MS} ms)"
}
call get '["noSuchSetting"]'
check "settings get noSuchSetting: the error" "$REPLY" '~' "NO_KEY"
check "settings get noSuchSetting: the message" "$REPLY" '~' "no setting 'noSuchSetting'"
check "settings get noSuchSetting: answered within 3 s (ms)" "$MS" -lt 3000
call get '[""]'
check "settings get '': the error" "$REPLY" '~' "NO_KEY"
check "settings get '': the message" "$REPLY" '~' "no setting ''"
call set '{"borderWidth":"bogus"}'
check "settings set bad type: the error" "$REPLY" '~' "INVALID_ARG"
call get '["borderWidth"]' --field borderWidth
check "settings get borderWidth: exit 0" "$RC" -eq 0
check "settings get borderWidth: a numeric value" "$REPLY" '~' "^[0-9]+[[:space:]]*$"
finish
