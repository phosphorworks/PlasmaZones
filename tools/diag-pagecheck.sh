#!/bin/bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
# Diagnostic only (do not merge): runs the settings page check N times under
# gdb, and keeps a backtrace when a Kirigami "Cannot find member" warning
# fires. Usage: diag-pagecheck.sh MODE N, MODE one of normal, cpu1, gc,
# loaded (the other tests run beside it, as in the CI job).
set -uo pipefail
mode=$1
runs=$2
out="$GITHUB_WORKSPACE/diag-out"
mkdir -p "$out"
json=$(ctest --test-dir build -R '^test_settings_page_check$' --show-only=json-v1)
mapfile -t envs < <(python3 -c 'import json,sys
t=json.load(sys.stdin)["tests"][0]
for p in t["properties"]:
    if p["name"]=="ENVIRONMENT":
        for e in p["value"]: print(e)' <<<"$json")
mapfile -t cmd < <(python3 -c 'import json,sys
for c in json.load(sys.stdin)["tests"][0]["command"]: print(c)' <<<"$json")
# cmd: dbus-run-session --config-file=... -- BIN --check-pages
launcher=("${cmd[@]:0:3}")
program=("${cmd[@]:3}")
extra=()
prefix=()
limit=1500
case "$mode" in
    cpu1) prefix=(taskset -c 0) ;;
    gc) extra=(QV4_MM_AGGRESSIVE_GC=1); limit=19000 ;;
esac
hits=0
if [ "$mode" = loaded ]; then
    ( while true; do ctest --test-dir build -j2 -E '^test_settings_page_check$' > /dev/null 2>&1; done ) &
    load=$!
fi
for i in $(seq 1 "$runs"); do
    log="$out/$mode-$i.log"
    timeout "$limit" xvfb-run -a env "${envs[@]}" "${extra[@]}" PZ_PAGECHECK_TRAP=1 "${prefix[@]}" \
        "${launcher[@]}" gdb -q -batch -ex 'set pagination off' -ex 'handle SIG32 nostop noprint' \
        -ex 'handle SIG33 nostop noprint' -ex run -ex 'bt 120' -ex 'info threads' -ex 'thread apply all bt 40' \
        --args "${program[@]}" > "$log" 2>&1
    rc=$?
    if grep -q PZ_PAGECHECK_TRAP "$log"; then
        hits=$((hits + 1))
        echo "::warning::$mode run $i: the warning fired (see $log)"
    fi
    echo "$mode run $i: rc=$rc trap=$(grep -c PZ_PAGECHECK_TRAP "$log") result=$(grep -o 'page-check: [a-z0-9 ]*$' "$log" | tail -1)"
done
if [ "$mode" = loaded ]; then
    kill "$load"
fi
echo "$mode: $hits of $runs runs fired the warning"
