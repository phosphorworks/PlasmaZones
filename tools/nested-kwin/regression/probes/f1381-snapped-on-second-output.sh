#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f1381-snapped-on-second-output: the staging half of #1381. Two apps are snapped on the second
# output, and the daemon is stopped with the windows still open, so session.json holds the
# records that a login reads. Runner: 2 outputs, flag S. It leaves the state home that
# f1381-login-autostart runs on next.
# Staging: Virtual-0 and Virtual-1 run COLS3, Snap Assist off. a1 (app id org.pz.alpha) and b1
#   (app id org.pz.beta) are sent to Virtual-1 and snapped into its zones 1 and 3. The daemon is
#   then stopped with its activation kept blocked, so the compositor's teardown cannot touch
#   session.json.
# Asserts: session.json holds a snapped record of each app on Virtual-1.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
SESSION="$XDG_CONFIG_HOME/phosphor-works/plasmazones/session.json"
kwjs_ok
need_outputs 2
setting snapAssistEnabled false
assign Virtual-0 "$COLS3"
assign Virtual-1 "$COLS3"
sleep 2
openapp a1 org.pz.alpha 400 300
openapp b1 org.pz.beta 400 300
sendto a1 Virtual-1 || stage_fail "a1 not on Virtual-1 ($(geo a1))"
sendto b1 Virtual-1 || stage_fail "b1 not on Virtual-1 ($(geo b1))"
ids
AU=$(uuid a1)
BU=$(uuid b1)
[ -n "$AU" ] && [ -n "$BU" ] || stage_fail "a window never mapped (a1=$AU b1=$BU)"
pzctl placement moveToZone "org.pz.alpha|$AU" 1 Virtual-1 >/dev/null
pzctl placement moveToZone "org.pz.beta|$BU" 3 Virtual-1 >/dev/null
sleep 2
case "$(zoneof "org.pz.alpha|$AU")" in "{"*) ;; *) stage_fail "a1 did not snap into Virtual-1 zone 1" ;; esac
case "$(zoneof "org.pz.beta|$BU")" in "{"*) ;; *) stage_fail "b1 did not snap into Virtual-1 zone 3" ;; esac
echo "a1 snapped: $(geo a1)"
echo "b1 snapped: $(geo b1)"
dkill
# Keep activation blocked past finish: the teardown must not start a daemon that rewrites the file.
REC=$(python3 -I -c '
import json, sys
d = json.load(open(sys.argv[1]))["WindowTracking"]["WindowPlacements"]
d = json.loads(d) if isinstance(d, str) else d
for app in ("org.pz.alpha", "org.pz.beta"):
    for r in d.get(app, []):
        print(app, r.get("screen"), r.get("engines", {}).get("snap", {}).get("state"))
' "$SESSION" 2>&1)
echo "records on disk after the stop:"
echo "$REC" | sed 's/^/    /'
check "alpha has a snapped record on Virtual-1" "$(echo "$REC" | grep -c '^org.pz.alpha Virtual-1 snapped')" -ge 1
check "beta has a snapped record on Virtual-1" "$(echo "$REC" | grep -c '^org.pz.beta Virtual-1 snapped')" -ge 1
finish
