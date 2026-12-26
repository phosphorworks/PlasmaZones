#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f1101-desktop-names-relay: the daemon relays desktop names, so settings hears a desktop added or
# renamed. Runner: 1 output, no flags.
# Staging: the session's one desktop and an IPC subscriber on desktops.changed. Desktop D2
#   then D3 are created through KWin's VirtualDesktopManager, then D3 is renamed R3 from a KWin
#   script.
# Asserts: after each create and rename, desktops.changed fires and desktops.list carries the new
#   names (D2, then D2 and D3, then R3).
# A FAIL means: only virtualDesktopCountChanged went out, so the settings desktop list went stale.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
MON="$NEST/f1101-monitor.log"
ipc_mon_start "$MON" desktops.changed
names() {
    pzctl desktops list 2>/dev/null | python3 -c '
import json, sys
try:
    ds = json.load(sys.stdin)
except Exception:
    sys.exit()
print(",".join(d.get("name", "") for d in ds))'
}
desksigs() { ipc_events "$MON" | grep '"desktops"' | sed 's/^/    /'; }
changed_count() { ipc_events "$MON" | grep -c '"changed"'; }
echo "names at start: $(names)"
echo "== desktop D2 created"
mmark "$MON"
newdesk 1 D2
sleep 2
desksigs
N=$(names)
echo "  desktops.list names: $N"
check "desktops.changed fired for D2" "$(changed_count)" -ge 1
check "desktops.list names include D2" "$N" '~' "(^|,)D2(,|$)"
echo "== desktop D3 created"
mmark "$MON"
newdesk 2 D3
sleep 2
desksigs
N=$(names)
echo "  desktops.list names: $N"
check "desktops.changed fired for D3" "$(changed_count)" -ge 1
check "desktops.list names include D2 and D3" "$N" '~' "D2.*D3"
echo "== D3 renamed R3"
mmark "$MON"
js 'workspace.desktops[2].name = "R3";'
sleep 2
KN=$(jsread DNAMES 'workspace.desktops.map(function (d) { return d.name; }).join(",")')
echo "  KWin's names: $KN"
case "$KN" in *R3*) ;; *) stage_fail "KWin did not take the rename ($KN)" ;; esac
desksigs
N=$(names)
echo "  desktops.list names: $N"
check "desktops.changed fired for rename to R3" "$(changed_count)" -ge 1
check "desktops.list names include R3" "$N" '~' "(^|,)R3(,|$)"
finish
