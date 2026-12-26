#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fdbus-typed-array-setting: settings.set accepts typed JSON list shapes and refuses mistyped ones
#   without crashing the daemon. Runner: 1 output, no flags.
# Staging: none beyond the session. plasmazonesctl settings set calls.
# Asserts: scrollingWheelFocusTriggers set as an aa{sv} reads back as that trigger (Back, no
#   modifier), not an empty list. setSetting of an ai and of an a{si} to that key answers false,
#   the trigger stays as it was, and the daemon keeps the same pid through all three calls.
# A FAIL means: the adaptor read a typed array as an array of variants, so the list arrived empty
#   or libdbus crashed the daemon, or a trigger setter stored a list the schema emptied.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
P0=$(dpid) || stage_fail "no nested daemon"
[ -n "$P0" ] || stage_fail "no nested daemon pid"

echo "== valid trigger list"
R=$(gsetting scrollingWheelFocusTriggers '[{"modifier":0,"mouseButton":8}]') || true
echo "  settings.set: $R"
check "settings.set of the trigger list" "$R" = "true"
sleep 1
GOT=$(pzctl settings get '["scrollingWheelFocusTriggers"]' --compact 2>&1)
echo "  settings.get: $GOT"
check "the stored trigger's mouse button" "$(echo "$GOT" | grep -c '"mouseButton":8')" -eq 1

echo "== invalid array and object shapes to the same key"
R=$(gsetting scrollingWheelFocusTriggers '[1,2]') || true
echo "  int array: $R"
check "settings.set of an int array to a trigger key refused" "$R" '~' "INVALID_ARG"
R=$(gsetting scrollingWheelFocusTriggers '{"modifier":1}') || true
echo "  object: $R"
check "settings.set of an object to a trigger key refused" "$R" '~' "INVALID_ARG"
sleep 1
P1=$(dpid)
check "the daemon pid after the invalid writes" "$P1" = "$P0"
GOT=$(pzctl settings get '["scrollingWheelFocusTriggers"]' --compact 2>&1)
echo "  settings.get: $GOT"
check "the trigger after the refused writes" "$(echo "$GOT" | grep -c '"mouseButton":8')" -eq 1
finish
