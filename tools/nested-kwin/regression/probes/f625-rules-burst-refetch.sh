#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f625-rules-burst-refetch: the effect refetches the instant-restore cache once per rules burst, on
# the same 50 ms debounce as its getAllRules (F625, rules half). Runner: 1 output, no flags.
# Staging: none beyond the default session. Burst 1: one Python process over a single placement IPC
#   socket adds ten harmless rules back to back; burst 2 removes them the same way. A burst counts
#   only when its largest gap between consecutive replies is under 50 ms (the debounce coalesces
#   only those).
# Asserts: per counted burst, the effect logs one loadRuleAnimationsFromDbus and one
#   "Cached N pending restore geometries".
# A FAIL means: every rules change refetched the restore cache.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
IDS_FILE="$NEST/f625-burst-ids.txt"
rm -f "$IDS_FILE"
on_exit 'burst remove >/dev/null 2>&1 || true'
burst() {
    python3 -I - "$PZR_SOCK" "$IDS_FILE" "$1" << 'EOF'
import json, os, socket, sys, time

sock_path, ids_path, mode = sys.argv[1:4]
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.settimeout(5.0)
s.connect(sock_path)
rfile = s.makefile("r", encoding="utf-8", newline="\n")

def call(req_id, fn, args):
    req = {"id": req_id, "type": "call", "target": "rules", "fn": fn, "args": args}
    s.sendall((json.dumps(req, separators=(",", ":")) + "\n").encode("utf-8"))
    while True:
        line = rfile.readline()
        if not line:
            raise RuntimeError("socket closed")
        msg = json.loads(line)
        if msg.get("id") != req_id:
            continue
        if msg.get("type") == "reply":
            return msg.get("result")
        if msg.get("type") == "error":
            raise RuntimeError(f"{fn} failed: {msg}")

times = []
if mode == "add":
    ids = []
    for i in range(10):
        rule = {
            "actions": [{"value": True, "type": "setHideTitleBar"}],
            "enabled": True,
            "match": {"all": [{"field": "appId", "op": "equals", "value": f"org.pz.nothing{i}"}]},
            "name": f"probe F625 burst {i}",
            "priority": 50,
        }
        res = call(i + 1, "save", [rule])
        times.append(time.monotonic())
        ids.append(res["id"])
    with open(ids_path, "w") as f:
        for rid in ids:
            f.write(rid + "\n")
else:
    if not os.path.exists(ids_path):
        print("MAXGAP=0 COUNT=0")
        sys.exit(0)
    with open(ids_path) as f:
        ids = [line.strip() for line in f if line.strip()]
    for i, rid in enumerate(ids):
        call(i + 1, "remove", [rid])
        times.append(time.monotonic())
    os.remove(ids_path)

s.close()
max_gap = 0
for a, b in zip(times, times[1:]):
    g = int((b - a) * 1000)
    if g > max_gap:
        max_gap = g
print(f"MAXGAP={max_gap} COUNT={len(times)}")
EOF
}
COUNTED=0
# measure LABEL INFO: check the effect's debounced refetches since emark when burst gap < 50 ms
measure() {
    local label="$1" info="$2" gap count
    gap=$(echo "$info" | grep -o "MAXGAP=[0-9]*" | cut -d= -f2)
    count=$(echo "$info" | grep -o "COUNT=[0-9]*" | cut -d= -f2)
    echo "  $label: count=${count:-0} largest gap ${gap:-999} ms"
    [ "${count:-0}" = 10 ] || stage_fail "$label did not complete ten rule operations ($info)"
    if [ "${gap:-999}" -ge 50 ]; then
        note "$label's calls were 50 ms or more apart, so the debounce may split it; this burst does not count"
        return
    fi
    COUNTED=$((COUNTED + 1))
    check "$label: getAllRules refetches" "$(elog "loadRuleAnimationsFromDbus: forwarded" | wc -l)" -eq 1
    check "$label: restore-cache refetches" "$(elog "Cached [0-9]* pending restore geometries" | wc -l)" -eq 1
}
emark
INFO1=$(burst add)
sleep 2
measure "burst 1 (ten rules.save)" "$INFO1"
emark
INFO2=$(burst remove)
sleep 2
measure "burst 2 (ten rules.remove)" "$INFO2"
[ "$COUNTED" -gt 0 ] || stage_fail "neither burst was tight enough to count"
finish
