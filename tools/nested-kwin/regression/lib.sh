#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# lib.sh: the shared library of the nested-KWin regression probes. run.sh starts a fresh
# nested session per probe and runs `bash probes/NAME.sh NEST LOG`, where NEST is the session's
# PZ_NESTED_DIR and LOG the compositor's output. A probe begins
#   set -u
#   NEST="$1"
#   LOG="$2"
#   . "$(dirname "$0")/../lib.sh"
# Sourcing waits for the effect to come up, reads the session's env.sh and defines the helpers
# below. Nothing here starts or stops a session or builds anything.
#
# Result contract. A probe asserts with check and ends with finish:
#   exit 0  PASS            every check held
#   exit 1  FAIL            a check failed, or the nested daemon died while the probe ran
#   exit 2  STAGING-FAILED  stage_fail was called, the probe ended before finish, or it ran no
#                           check: the staging did not hold, so the verdict does not count. After
#                           a failed check it is a FAIL, so that the staging hides no fault
# The last line of the output says the same: "RESULT: PASS", "RESULT: FAIL" or
# "RESULT: STAGING-FAILED", with the reason in brackets.
#
# Readers go through committed geometry (KWin scripting), plasmazonesctl (placement IPC), event
# subscriptions and the two logs. Besides the test clients the library signals one process, the
# NESTED daemon, and only through the dpid gate.

PZR_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PZR_REPO="$(cd "$PZR_DIR/../../.." && pwd)"
PZR_CLIENTS="$PZR_DIR/clients"
PZR_FAKEINPUT="${PZR_FAKEINPUT:-}"
PZR_CHECKS=0
PZR_FAILS=0
PZR_DONE=0
PZR_CLEANUP=()
PZR_MONPIDS=""
# Set while a probe has stopped the daemon on purpose (dkill), so finish does not count the
# missing daemon as a crash.
PZR_DAEMON_DOWN=0
DSTOPPED=""

# --------------------------------------------------------------------------------------------
# Results
# --------------------------------------------------------------------------------------------

# on_exit 'COMMAND' adds a cleanup step that finish, stage_fail and an early exit run, in the
# order added. Restore anything a probe changed outside the session here. Call on_exit, the
# helpers that register a step (cstop, dstop, dkill, ipc_mon_start) and the marks (emark, dmark,
# mmark) directly and never inside $( ): what a subshell sets never reaches the probe's shell.
on_exit() { PZR_CLEANUP+=("$1"); }

_pzr_cleanup() {
    local c
    # dcont's body: this can run before the daemon helpers below are defined.
    [ -n "$DSTOPPED" ] && kill -CONT "$DSTOPPED"
    DSTOPPED=""
    for c in "${PZR_CLEANUP[@]}"; do
        eval "$c"
    done
    PZR_CLEANUP=()
    # shellcheck disable=SC2086
    [ -n "$PZR_MONPIDS" ] && kill $PZR_MONPIDS 2>/dev/null
    PZR_MONPIDS=""
}

_pzr_end() {
    PZR_DONE=1
    _pzr_cleanup
    echo "RESULT: $2 ($3)"
    exit "$1"
}

# _pzr_unstaged REASON: ends as STAGING-FAILED, or as FAIL when a check failed before
_pzr_unstaged() {
    [ "$PZR_FAILS" = 0 ] || _pzr_end 1 FAIL "$PZR_FAILS of $PZR_CHECKS checks failed, then no staging: $1"
    _pzr_end 2 STAGING-FAILED "$1"
}

_pzr_trap() {
    local rc=$?
    [ "$PZR_DONE" = 1 ] && return
    _pzr_unstaged "the probe ended before finish, status $rc"
}
trap _pzr_trap EXIT
trap 'exit 2' TERM INT HUP

# check DESC ACTUAL OP WANT: one assertion, printed as a PASS or FAIL line. OP is
#   =  !=                    string comparison
#   -eq -ne -lt -le -gt -ge  integer comparison (a non-integer ACTUAL fails)
#   ~  !~                    ACTUAL matches, or does not match, the extended regex WANT
check() {
    local desc="$1" got="$2" op="$3" want="$4" ok=1
    PZR_CHECKS=$((PZR_CHECKS + 1))
    case "$op" in
    =) [ "$got" = "$want" ] || ok=0 ;;
    !=) [ "$got" != "$want" ] || ok=0 ;;
    -eq | -ne | -lt | -le | -gt | -ge)
        if [[ "$got" =~ ^-?[0-9]+$ && "$want" =~ ^-?[0-9]+$ ]]; then
            [ "$got" "$op" "$want" ] || ok=0
        else
            ok=0
        fi
        ;;
    '~') [[ "$got" =~ $want ]] || ok=0 ;;
    '!~') [[ "$got" =~ $want ]] && ok=0 ;;
    *) stage_fail "probe bug: check '$desc' names an unknown operator '$op'" ;;
    esac
    if [ "$ok" = 1 ]; then
        echo "  PASS: $desc (got '$got')"
    else
        PZR_FAILS=$((PZR_FAILS + 1))
        echo "  FAIL: $desc: got '$got', want $op '$want'"
    fi
}

# stage_fail REASON: the staging did not hold. Ends the probe STAGING-FAILED, or FAIL when a check
# failed before.
stage_fail() {
    echo "STAGING FAILED: $1"
    _pzr_unstaged "$1"
}

# note TEXT: an informational line, never a verdict.
note() { echo "  note: $*"; }

# finish: run the cleanup, count a dead daemon as a failure, and end with the verdict.
finish() {
    _pzr_cleanup
    if [ "$PZR_DAEMON_DOWN" = 0 ] && ! dpid >/dev/null; then
        PZR_CHECKS=$((PZR_CHECKS + 1))
        PZR_FAILS=$((PZR_FAILS + 1))
        echo "  FAIL: the nested daemon is gone"
    elif [ "$PZR_DAEMON_DOWN" = 0 ] && ! dlogged_wait; then
        PZR_CHECKS=$((PZR_CHECKS + 1))
        PZR_FAILS=$((PZR_FAILS + 1))
        echo "  FAIL: the nested daemon was replaced ($(downer_note)): it died and another process took the IPC socket"
    fi
    if [ "$PZR_CHECKS" = 0 ]; then
        _pzr_end 2 STAGING-FAILED "no check ran"
    elif [ "$PZR_FAILS" -gt 0 ]; then
        _pzr_end 1 FAIL "$PZR_FAILS of $PZR_CHECKS checks failed"
    fi
    _pzr_end 0 PASS "$PZR_CHECKS checks"
}

# --------------------------------------------------------------------------------------------
# Session
# --------------------------------------------------------------------------------------------

[ -n "${NEST:-}" ] && [ -n "${LOG:-}" ] || stage_fail "probe bug: NEST and LOG must be set before sourcing lib.sh"
PZR_HOST="${PZR_HOST:-kwin}"
# A previous probe's pre-restart daemon log (drestart) is not this probe's. Removed before the wait
# below, so a probe that stage-fails there does not leave it to be filed under its own name.
rm -f "$NEST/daemon.log.earlier" "$NEST/idwin.log"
if [ "$PZR_HOST" = phosphor ]; then
    for _ in $(seq 60); do
        [ -r "$NEST/env.sh" ] && break
        sleep 0.5
    done
    [ -r "$NEST/env.sh" ] || stage_fail "no nested session state at $NEST/env.sh"
    . "$NEST/env.sh"
    [ -x "${PZR_PHOSPHOR_CTL:-}" ] || stage_fail "PZR_PHOSPHOR_CTL is unset or not executable"
    pctl() { "$PZR_PHOSPHOR_CTL" --socket "$PHOSPHOR_SOCKET" "$@"; }
    _pzr_up=0
    for _ in $(seq 60); do
        if pctl call placement.status 2>/dev/null | grep -Eq '"running"[[:space:]]*:[[:space:]]*true'; then
            _pzr_up=1
            break
        fi
        sleep 0.5
    done
    [ "$_pzr_up" = 1 ] || stage_fail "Phosphor placement runtime never came up (see $LOG)"
else
    # The effect logs "need snap restore" once it has its first answer from the daemon.
    for _ in $(seq 120); do
        grep -q "need snap restore" "$LOG" 2>/dev/null && break
        sleep 1
    done
    grep -q "need snap restore" "$LOG" 2>/dev/null || stage_fail "the effect never came up (no 'need snap restore' in $LOG)"
    [ -r "$NEST/env.sh" ] || stage_fail "no nested session state at $NEST/env.sh"
    . "$NEST/env.sh"
fi

# Distros ship the Qt6 D-Bus CLI under three names; probes call it qdbus6 for KWin / kglobalaccel.
if ! command -v qdbus6 >/dev/null 2>&1; then
    for _c in qdbus-qt6 qdbus; do
        if command -v "$_c" >/dev/null 2>&1; then
            eval "qdbus6() { $_c \"\$@\"; }"
            break
        fi
    done
fi

# Resolve plasmazonesctl beside the build-tree plasmazonesd (or PATH) and the session's IPC socket.
_pzr_resolve_ctl() {
    if [ -n "${PLASMAZONESCTL:-}" ]; then
        [ -f "$PLASMAZONESCTL" ] && [ -x "$PLASMAZONESCTL" ] && { printf '%s\n' "$PLASMAZONESCTL"; return 0; }
        return 1
    fi
    local build="${PZ_NESTED_BUILD:-build}"
    local cand
    for cand in "${PZ_NESTED_REPO:-$PZR_REPO}/$build/bin/plasmazonesctl" "$PZR_REPO/$build/bin/plasmazonesctl"; do
        if [ -f "$cand" ] && [ -x "$cand" ]; then
            printf '%s\n' "$cand"
            return 0
        fi
    done
    command -v plasmazonesctl 2>/dev/null || return 1
}
PZR_CTL=$(_pzr_resolve_ctl || true)
[ -f "$PZR_CTL" ] && [ -x "$PZR_CTL" ] || stage_fail "plasmazonesctl not found (build plasmazonesctl or set PLASMAZONESCTL)"
if [ "$PZR_HOST" = phosphor ]; then
    PZR_SOCK="${PHOSPHOR_SOCKET:-$NEST/phosphor.sock}"
else
    PZR_SOCK="$XDG_RUNTIME_DIR/plasmazones-$WAYLAND_DISPLAY.sock"
    [ -S "$PZR_SOCK" ] || PZR_SOCK="$XDG_RUNTIME_DIR/phosphor-placement-$WAYLAND_DISPLAY.sock"
fi

# pzctl ARGS...: invoke plasmazonesctl against the nested session's placement IPC socket, with
# LD_PRELOAD and host socket override variables stripped so it never reaches the host desktop.
pzctl() {
    env -u LD_PRELOAD -u PLASMAZONES_SOCKET -u PLASMAZONESD_SOCKET \
        -u PHOSPHOR_PLACEMENT_SOCKET -u PHOSPHOR_SOCKET \
        "$PZR_CTL" --socket "$PZR_SOCK" "$@"
}

COLS3="{678892d8-b63a-41a9-81b9-78caa95878e7}"
COLS2="{2bd3c71a-1609-4641-bbe2-b9c1284fcdc1}"
GRID4="{25828c9b-68f7-4256-a81b-9eaf4450a110}"

# kwjs 'JS BODY': run a one-off KWin script in the nested session. print() output lands in the
# compositor log as "js: ...". js is the same with the settle the readers below rely on.
kwjs() {
    [ "$PZR_HOST" = kwin ] || stage_fail "kwjs requires --host kwin"
    local f="$NEST/kwjs-$BASHPID-$RANDOM.js"
    printf '%s\n' "$1" > "$f"
    qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript "$f" >/dev/null
    qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.start >/dev/null 2>&1
    sleep 0.7
    qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript "$f" >/dev/null 2>&1
    rm -f "$f"
}
js() {
    kwjs "$1"
    sleep 0.4
}

# jsread TAG 'JS EXPR': print the value of EXPR from a KWin script and echo it. A fresh nonce per
# read, so a script that printed nothing reads as empty rather than as the last read's value.
jsread() {
    local nonce="$1$RANDOM$RANDOM"
    js "print(\"JSR $nonce \" + ($2));"
    grep "js: JSR $nonce " "$LOG" | tail -1 | sed "s/.*js: JSR $nonce //"
}

# _pzr_phosphor_win_id CAPTION -> the stableId of the mapped window with title CAPTION on Phosphor.
_pzr_phosphor_win_id() {
    pctl call windows.list 2>/dev/null | python3 -c '
import json, sys
cap = sys.argv[1]
try:
    wins = json.load(sys.stdin)
except Exception:
    sys.exit()
for w in wins:
    if w.get("title") == cap:
        print(w.get("stableId", ""))
        sys.exit()' "$1"
}

# geo CAPTION -> "x y w h max=N nb=B min=B d=[desktops] @output", empty when no window matches.
geo() {
    if [ "$PZR_HOST" = phosphor ]; then
        pctl call windows.list 2>/dev/null | python3 -c '
import json, sys
cap = sys.argv[1]
try:
    wins = json.load(sys.stdin)
except Exception:
    sys.exit()
for w in wins:
    if w.get("title") == cap:
        maxm = 3 if w.get("maximized") else 0
        mini = "true" if w.get("minimized") else "false"
        ws = w.get("workspace", 1)
        out = w.get("output", "")
        print("%s %s %s %s max=%d nb=false min=%s d=[%s] @%s" % (
            w.get("x", 0), w.get("y", 0), w.get("width", 0), w.get("height", 0),
            maxm, mini, ws, out))
        sys.exit()' "$1"
        return 0
    fi
    local nonce="$RANDOM$RANDOM"
    js "const w = workspace.windowList(); for (var i = 0; i < w.length; i++) { if (w[i].caption === \"$1\") { print(\"GEO $nonce \" + w[i].frameGeometry.x + \" \" + w[i].frameGeometry.y + \" \" + w[i].frameGeometry.width + \" \" + w[i].frameGeometry.height + \" max=\" + w[i].maximizeMode + \" nb=\" + w[i].noBorder + \" min=\" + w[i].minimized + \" d=[\" + w[i].desktops.map(function (d) { return d.x11DesktopNumber; }) + \"] @\" + w[i].output.name); } }"
    grep "js: GEO $nonce " "$LOG" | tail -1 | sed "s/.*js: GEO $nonce //"
}
# rect GEO and size GEO round to whole pixels. KWin derives a frame from the client size and the
# decoration margins in floating point, so one frame reads 243.99999999999994 wide after a
# configure and 244 after KWin recomputes it on a show, with no command in between. Compared as
# text, that read as a move.
rect() { echo "$1" | awk '{ printf "%.0f %.0f %.0f %.0f\n", $1, $2, $3, $4 }'; }
size() { echo "$1" | awk '{ printf "%.0fx%.0f\n", $3, $4 }'; }
maxof() { echo "$1" | grep -o "max=[0-9]*" | cut -d= -f2; }
nbof() { echo "$1" | grep -o "nb=[a-z]*" | cut -d= -f2; }
outof() { echo "$1" | grep -o "@[^ ]*$" | cut -c2-; }
deskof() { echo "$1" | grep -o "d=\[[0-9,]*\]" | sed 's/d=\[//; s/\]//'; }
# centered GEO OUTPUT -> yes when the frame's horizontal center is within 2 px of the output's center
centered() {
    echo "$(rect "$1") $(scr "$2")" | awk '{
        if (NF != 8 || $3 <= 0 || $7 <= 0) { print "no"; next }
        d = ($1 + $3 / 2) - ($5 + $7 / 2); print (d >= -2 && d <= 2) ? "yes" : "no" }'
}
# wprop CAPTION 'EXPR' -> EXPR evaluated on the window with CAPTION as w (w.pid, w.keepAbove ...)
wprop() {
    local nonce="$RANDOM$RANDOM"
    js "const ws = workspace.windowList(); for (var i = 0; i < ws.length; i++) { if (ws[i].caption === \"$1\") { var w = ws[i]; print(\"WPROP $nonce \" + ($2)); } }"
    grep "js: WPROP $nonce " "$LOG" | tail -1 | sed "s/.*js: WPROP $nonce //"
}
# wincount CAPTION -> how many windows the compositor lists with CAPTION now
wincount() {
    if [ "$PZR_HOST" = phosphor ]; then
        pctl call windows.list 2>/dev/null | python3 -c '
import json, sys
cap = sys.argv[1]
try:
    wins = json.load(sys.stdin)
except Exception:
    print(0); sys.exit()
print(sum(1 for w in wins if w.get("title") == cap))' "$1"
        return 0
    fi
    local nonce="$RANDOM$RANDOM"
    js "var n = 0; const w = workspace.windowList(); for (var i = 0; i < w.length; i++) { if (w[i].caption === \"$1\") { n++; } } print(\"WCOUNT $nonce \" + n);"
    grep "js: WCOUNT $nonce " "$LOG" | tail -1 | sed "s/.*js: WCOUNT $nonce //"
}
# screens -> "NAME=x,y,w,h ..." for every output
screens() {
    if [ "$PZR_HOST" = phosphor ]; then
        pctl call outputs.list 2>/dev/null | python3 -c '
import json, sys
try:
    outs = json.load(sys.stdin)
except Exception:
    sys.exit()
parts = []
for o in outs:
    if not o.get("enabled", True):
        continue
    parts.append("%s=%s,%s,%s,%s" % (o.get("name", ""), o.get("x", 0), o.get("y", 0), o.get("width", 0), o.get("height", 0)))
print(" ".join(parts))'
        return 0
    fi
    jsread SCR '(function () { var s = []; for (var i = 0; i < workspace.screens.length; i++) { var g = workspace.screens[i].geometry; s.push(workspace.screens[i].name + "=" + g.x + "," + g.y + "," + g.width + "," + g.height); } return s.join(" "); })()'
}
# scr NAME -> "x y w h" of output NAME from the last screens() read in $SCR
scr() { echo "$SCR" | tr ' ' '\n' | grep "^$1=" | sed "s/^$1=//" | tr ',' ' '; }
# outname INDEX -> 0-based output name from $SCR (Virtual-0/Virtual-1 on KWin, HEADLESS-1/HEADLESS-2 on Phosphor)
outname() { echo "$SCR" | awk -v i="$(($1 + 1))" '{ split($i, a, "="); print a[1] }'; }
# kwjs_ok: the KWin scripting flake is a session where scripts print nothing. Call it once right
# after sourcing; it also fills $SCR, $OUT0 and $OUT1. need_outputs N: stage_fail unless the session has N outputs.
kwjs_ok() {
    SCR=$(screens)
    [ -n "$SCR" ] || stage_fail "compositor returned no outputs (on KWin, rerun for the scripting flake)"
    OUT0=$(outname 0)
    OUT1=$(outname 1)
    echo "outputs: $SCR"
}
need_outputs() {
    local n
    n=$(echo "$SCR" | wc -w)
    [ "$n" -ge "$1" ] || stage_fail "the probe needs $1 outputs, the session has $n"
}
curdesk() {
    if [ "$PZR_HOST" = phosphor ]; then
        pctl call workspaces.list 2>/dev/null | python3 -c '
import json, sys
try:
    ws = json.load(sys.stdin)
except Exception:
    sys.exit()
cur = 1
for w in ws:
    if w.get("active"):
        cur = w.get("number", 1)
        break
print("%s of %d" % (cur, len(ws)))'
        return 0
    fi
    jsread CURD 'workspace.currentDesktop.x11DesktopNumber + " of " + workspace.desktops.length'
}
desk() {
    if [ "$PZR_HOST" = phosphor ]; then
        pctl call workspaces.activate --arg workspace="$1" >/dev/null
        sleep 1
        return 0
    fi
    js "workspace.currentDesktop = workspace.desktops[$(($1 - 1))];"
    sleep 2
}
activecap() {
    if [ "$PZR_HOST" = phosphor ]; then
        pctl call windows.list 2>/dev/null | python3 -c '
import json, sys
try:
    wins = json.load(sys.stdin)
except Exception:
    print("(none)"); sys.exit()
for w in wins:
    if w.get("focused"):
        print(w.get("title", "(none)"))
        sys.exit()
print("(none)")'
        return 0
    fi
    jsread ACTW '(workspace.activeWindow ? workspace.activeWindow.caption : "(none)")'
}
# on CAPTION 'STATEMENT' runs STATEMENT on the window with CAPTION as w[i]
on() { js "const w = workspace.windowList(); for (var i = 0; i < w.length; i++) { if (w[i].caption === \"$1\") { $2 } }"; }
# activate CAPTION [SECONDS]: focus the window, then settle SECONDS (default 0.6)
activate() {
    if [ "$PZR_HOST" = phosphor ]; then
        local sid
        sid=$(_pzr_phosphor_win_id "$1")
        [ -n "$sid" ] && pctl call windows.focus --arg windowId="$sid" >/dev/null
        sleep "${2:-0.6}"
        return 0
    fi
    on "$1" "workspace.activeWindow = w[i];"
    sleep "${2:-0.6}"
}
todesk() {
    if [ "$PZR_HOST" = phosphor ]; then
        local sid
        sid=$(_pzr_phosphor_win_id "$1")
        [ -n "$sid" ] && pctl call windows.moveToWorkspace --arg windowId="$sid" --arg workspace="$2" >/dev/null
        sleep 0.5
        return 0
    fi
    on "$1" "w[i].desktops = [workspace.desktops[$(($2 - 1))]];"
}
moveto() { on "$1" "w[i].frameGeometry = {x: $2, y: $3, width: w[i].frameGeometry.width, height: w[i].frameGeometry.height};"; }
# sendto_once CAPTION OUTPUT: move the window onto OUTPUT, unless it is there already, with no
# settle and no retry. sendto CAPTION OUTPUT: the same, retried; fails when the window is not on
# OUTPUT after three tries.
sendto_once() {
    if [ "$PZR_HOST" = phosphor ]; then
        local sid
        sid=$(_pzr_phosphor_win_id "$1")
        [ -n "$sid" ] && pctl call windows.moveToOutput --arg windowId="$sid" --arg outputName="$2" >/dev/null
        return 0
    fi
    js "var o = null; for (var i = 0; i < workspace.screens.length; i++) { if (workspace.screens[i].name === \"$2\") { o = workspace.screens[i]; } } const w = workspace.windowList(); for (var j = 0; j < w.length; j++) { if (w[j].caption === \"$1\" && o && w[j].output !== o) { workspace.sendClientToScreen(w[j], o); } }"
}
sendto() {
    for _ in 1 2 3; do
        sendto_once "$1" "$2"
        sleep 2
        [ "$(outof "$(geo "$1")")" = "$2" ] && return 0
    done
    return 1
}
newdesk() {
    if [ "$PZR_HOST" = phosphor ]; then
        pctl call workspaces.create --arg name="${2:-}" >/dev/null
        sleep 0.5
        return 0
    fi
    qdbus6 org.kde.KWin /VirtualDesktopManager org.kde.KWin.VirtualDesktopManager.createDesktop "$1" "$2" >/dev/null 2>&1
    sleep 1
}
# removedesk N: remove the 1-indexed virtual desktop or workspace N
removedesk() {
    if [ "$PZR_HOST" = phosphor ]; then
        pctl call workspaces.remove --arg workspace="$1" >/dev/null
        sleep 0.5
        return 0
    fi
    local id
    id=$(deskid "$1")
    [ -n "$id" ] || return 1
    qdbus6 org.kde.KWin /VirtualDesktopManager org.kde.KWin.VirtualDesktopManager.removeDesktop "$id" >/dev/null 2>&1
    sleep 1
}
# per_output_desktops: turn on KWin's per-output virtual desktops in the nested kwinrc
per_output_desktops() {
    [ "$PZR_HOST" = kwin ] || stage_fail "per_output_desktops requires --host kwin"
    printf '\n[Windows]\nPerOutputVirtualDesktops=true\n' >> "$XDG_CONFIG_HOME/kwinrc"
    qdbus6 org.kde.KWin /KWin reconfigure >/dev/null 2>&1
    sleep 1.5
}
ksd() {
    [ "$PZR_HOST" = kwin ] || stage_fail "ksd requires --host kwin"
    WAYLAND_DISPLAY="$WAYLAND_DISPLAY" kscreen-doctor "$@" > "$NEST/pzr-ksd.out" 2>&1
    echo "kscreen-doctor $* exit=$? $(head -c 140 "$NEST/pzr-ksd.out" | tr '\n' ' ')"
}

# ids: record every normal window's id, caption and frame as "IDWIN {id} cap=CAPTION geo=x,y wxh";
# uuid CAPTION then reads the newest one.
ids() {
    if [ "$PZR_HOST" = phosphor ]; then
        pctl call windows.list 2>/dev/null | python3 -c '
import json, sys
try:
    wins = json.load(sys.stdin)
except Exception:
    sys.exit()
for w in wins:
    print("IDWIN {%s} cap=%s geo=%s,%s %sx%s" % (
        w.get("stableId", ""), w.get("title", ""),
        w.get("x", 0), w.get("y", 0), w.get("width", 0), w.get("height", 0)))' >> "$NEST/idwin.log"
        return 0
    fi
    kwjs 'const wins = workspace.windowList();
for (var i = 0; i < wins.length; i++) {
    var w = wins[i];
    if (!w.normalWindow) continue;
    print("IDWIN " + w.internalId + " cap=" + w.caption + " geo=" + w.frameGeometry.x + "," + w.frameGeometry.y + " "
          + w.frameGeometry.width + "x" + w.frameGeometry.height);
}'
    sleep 1.5
}
uuid() {
    local src="$LOG"
    [ "$PZR_HOST" = phosphor ] && src="$NEST/idwin.log"
    grep "IDWIN .* cap=$1 " "$src" 2>/dev/null | tail -1 | sed 's/.*IDWIN {\([^}]*\)}.*/\1/'
}

# --------------------------------------------------------------------------------------------
# Test clients (clients/*.py)
# --------------------------------------------------------------------------------------------

# client SCRIPT ARG...: a test client on the nested Wayland display; xclient SCRIPT ARG...: the
# same on the nested Xwayland; qtclient SCRIPT ARG...: a PySide6 client, run without the session's
# QT_PLUGIN_PATH (it points at the build tree's plugins); xqtclient SCRIPT ARG...: the same on the
# nested Xwayland. Each waits 3 s for the window to map.
client() {
    local s="$1"
    shift
    setsid env WAYLAND_DISPLAY="$WAYLAND_DISPLAY" GDK_BACKEND=wayland python3 "$PZR_CLIENTS/$s" "$@" \
        >/dev/null 2>&1 < /dev/null &
    sleep 3
}
xclient() {
    local s="$1" xd
    shift
    xd=$(xdisplay) || stage_fail "no nested Xwayland display (the probe needs flag X)"
    setsid env DISPLAY="$xd" GDK_BACKEND=x11 python3 "$PZR_CLIENTS/$s" "$@" >/dev/null 2>&1 < /dev/null &
    sleep 3
}
qtclient() {
    local s="$1"
    shift
    setsid env -u QT_PLUGIN_PATH WAYLAND_DISPLAY="$WAYLAND_DISPLAY" QT_QPA_PLATFORM=wayland \
        python3 "$PZR_CLIENTS/$s" "$@" >/dev/null 2>&1 < /dev/null &
    sleep 3
}
xqtclient() {
    local s="$1" xd
    shift
    xd=$(xdisplay) || stage_fail "no nested Xwayland display (the probe needs flag X)"
    setsid env -u QT_PLUGIN_PATH -u WAYLAND_DISPLAY DISPLAY="$xd" QT_QPA_PLATFORM=xcb \
        python3 "$PZR_CLIENTS/$s" "$@" >/dev/null 2>&1 < /dev/null &
    sleep 3
}
# open CAPTION [W H]: plain_gtk.py (app id org.pz.plain); openapp CAPTION APPID [W H]: appid_gtk.py;
# xopen CAPTION [W H]: plain_gtk.py on Xwayland
open() { client plain_gtk.py "$1" "${2:-400}" "${3:-300}"; }
openapp() { client appid_gtk.py "$1" "$2" "${3:-400}" "${4:-300}"; }
xopen() { xclient plain_gtk.py "$1" "${2:-400}" "${3:-300}"; }
# xdisplay -> ":N", the nested Xwayland's display, status 1 when none is found in about 15 s. It is
# the first argument of the Xwayland process the nested compositor (kwinpid) started. Before that
# process exists, it is the lowest-numbered X socket that was not there when run.sh started the
# session (PZR_X11_BEFORE) and is not the host's own display: KWin opens two X sockets and serves
# the display on the lower one, so a client sent to the higher one never maps. That second reading
# needs PZR_X11_BEFORE set (run.sh sets it, empty when the host had no X socket). Without it every
# X socket on the host looks new, so with it unset only the Xwayland process is read.
xdisplay() {
    local k x d s
    for _ in $(seq 15); do
        k=$(kwinpid)
        if [ -n "$k" ]; then
            for x in $(pgrep -P "$k" -x Xwayland); do
                d=$(tr '\0' '\n' < "/proc/$x/cmdline" 2>/dev/null | sed -n 2p)
                case "$d" in :[0-9]*)
                    echo "$d"
                    return 0
                    ;;
                esac
            done
        fi
        if [ -n "${PZR_X11_BEFORE+set}" ]; then
            for s in $(ls /tmp/.X11-unix/ 2>/dev/null | sort -V); do
                d=":${s#X}"
                [ "$d" = "${PZR_HOST_DISPLAY:-}" ] && continue
                case " $PZR_X11_BEFORE " in *" $s "*) continue ;; esac
                echo "$d"
                return 0
            done
        fi
        sleep 1
    done
    return 1
}
# cpid CAPTION -> the pid of the test client showing CAPTION, gated on its command line naming a
# script under clients/ so a pid KWin reports for anything else is never signaled
cpid() {
    local p
    p=$(wprop "$1" 'w.pid')
    [ -n "$p" ] && [ "$p" != 0 ] || return 1
    tr '\0' ' ' < "/proc/$p/cmdline" 2>/dev/null | grep -q "$PZR_CLIENTS/" || return 1
    echo "$p"
}
# cstop CAPTION: freeze the client (SIGSTOP) so it stops answering configures, and leave its pid in
# CPID. Call it directly, never in $( ): the cleanup that resumes it must reach this shell. ccont PID
# resumes it earlier; finish resumes it otherwise.
cstop() {
    CPID=$(cpid "$1") || stage_fail "no test client pid for $1"
    kill -STOP "$CPID"
    on_exit "kill -CONT $CPID 2>/dev/null"
}
ccont() { kill -CONT "$1" 2>/dev/null; }
# ckill CAPTION: close the client the hard way (SIGTERM to its gated pid)
ckill() {
    local p
    p=$(cpid "$1") || return 1
    kill "$p"
}

# uclient CAPTION MODE: the untiledclient test client (flag U; see untiledclient/main.c), with app
# id and title CAPTION. MODE ignore takes the size of a configure only with a tiled, maximized or
# fullscreen state, as winewayland.drv does. MODE obey takes every configure. MODE aspect answers
# a configure of width W with its own 16:9 frame of an odd width (W + 1 for an even W), as a
# Firefox Picture-in-Picture window does. Its configures are logged in $NEST/uclient-CAPTION.log.
# usig CAPTION USR1 makes it resize itself to 640x480 with no configure, and usig CAPTION USR2
# makes it ask for a maximize.
uclient() {
    [ -x "${PZR_UNTILED:-}" ] || stage_fail "no untiledclient binary (the probe needs flag U; run.sh builds it)"
    setsid env WAYLAND_DISPLAY="$WAYLAND_DISPLAY" "$PZR_UNTILED" "$1" "$2" > "$NEST/uclient-$1.log" 2>&1 \
        < /dev/null &
    sleep 3
}
usig() {
    local p
    p=$(wprop "$1" 'w.pid')
    [ -n "$p" ] && [ "$p" != 0 ] && [ "$(readlink "/proc/$p/exe")" = "$(readlink -f "$PZR_UNTILED")" ] \
        || stage_fail "no untiledclient pid for $1"
    kill -"$2" "$p"
}

# fake CMD...: drive pointer and keyboard through the fakeinput tool (org_kde_kwin_fake_input; the
# probe needs flag F, which also turns KWin's permission checks off). See fakeinput/main.cpp.
fake() {
    [ -x "$PZR_FAKEINPUT" ] || stage_fail "no fakeinput binary (the probe needs flag F; run.sh builds it)"
    WAYLAND_DISPLAY="$WAYLAND_DISPLAY" "$PZR_FAKEINPUT" "$@"
}
# touchdrag CAPTION DX DY: a user Meta+left drag of CAPTION by (DX, DY), so KWin counts an
# interactive move
touchdrag() {
    local g x y w h cx cy
    g=$(geo "$1")
    read -r x y w h _ <<< "$g"
    cx=$((${x%.*} + ${w%.*} / 2))
    cy=$((${y%.*} + ${h%.*} / 2))
    fake abs "$cx" "$cy" wait 100 keydown 125 wait 50 down left wait 150 \
        path "$cx" "$cy" $((cx + $2)) $((cy + $3)) 10 30 wait 300 up left wait 50 keyup 125
    sleep 1.5
}
# altdrag CAPTION X Y: a Meta+left drag of CAPTION from its center to (X, Y) with the snap trigger
# (Alt, the default) pressed once the move is under way, dropped there
altdrag() {
    local g x y w h cx cy
    g=$(geo "$1")
    [ -n "$g" ] || stage_fail "no frame for $1 to drag"
    read -r x y w h _ <<< "$g"
    cx=$((${x%.*} + ${w%.*} / 2))
    cy=$((${y%.*} + ${h%.*} / 2))
    fake abs "$cx" "$cy" wait 100 keydown 125 wait 50 down left wait 150 \
        keydown 56 wait 150 path "$cx" "$cy" "$2" "$3" 20 30 wait 900 up left wait 80 keyup 56 keyup 125
    sleep 2
}
# metaresize X Y DX DY: KWin's modifier resize, a Meta+right drag from (X, Y) by (DX, DY), then a
# 2.5 s settle. KWin picks the edges from where the press lands: the middle third of a side takes
# that edge alone, a corner third takes both of its edges.
metaresize() {
    fake abs "$1" "$2" wait 100 keydown 125 wait 50 down right wait 150 \
        path "$1" "$2" $(($1 + $3)) $(($2 + $4)) 10 30 wait 300 up right wait 50 keyup 125
    sleep 2.5
}

# --------------------------------------------------------------------------------------------
# Daemon (placement IPC via plasmazonesctl)
# --------------------------------------------------------------------------------------------

floating() {
    local v
    v=$(pzctl placement window "$1" --field floating 2>/dev/null) || true
    case "$v" in
    true | false) echo "$v" ;;
    *) echo false ;;
    esac
}
zoneof() { pzctl placement window "$1" --field zones.0 2>/dev/null || true; }
# wstate ID -> compact JSON WindowInfo from placement.window
wstate() { pzctl placement window "$1" --compact 2>&1; }
wscreen() { pzctl placement window "$1" --field screen 2>/dev/null || true; }
# screenid [NAME] -> persistent screen ID for connector/screen NAME (or focused screen if empty)
screenid() {
    if [ -z "${1:-}" ]; then
        pzctl screens get "" --field screen 2>/dev/null || true
        return 0
    fi
    pzctl screens list 2>/dev/null | python3 -c '
import json, sys
want = sys.argv[1]
try:
    screens = json.load(sys.stdin)
except Exception:
    sys.exit()
for m in screens:
    if m.get("screen") == want or m.get("output") == want:
        print(m.get("screen", ""))
        sys.exit()
    for p in m.get("parts", []):
        if p.get("screen") == want:
            print(p.get("screen", ""))
            sys.exit()
if "/vs:" in want:
    base, suf = want.split("/vs:", 1)
    for m in screens:
        if m.get("output") == base or m.get("screen") == base:
            print("%s/vs:%s" % (m.get("screen", ""), suf))
            sys.exit()
' "$1"
}
# screen_scale SCREEN -> effective logical scale (pixelSize.width / geometry.width, e.g. 1.25)
screen_scale() {
    local sid
    sid=$(screenid "$1")
    [ -n "$sid" ] || sid="$1"
    pzctl screens get "$sid" 2>/dev/null | python3 -c '
import json, sys
try:
    d = json.load(sys.stdin)
except Exception:
    sys.exit()
gw = d.get("geometry", {}).get("width", 0)
pw = d.get("pixelSize", {}).get("width", 0)
if gw > 0 and pw > 0:
    print("%g" % round(pw / gw, 4))
'
}
# deskcount -> number of virtual desktops known to the daemon (from desktops.list)
deskcount() {
    pzctl desktops list 2>/dev/null | python3 -c '
import json, sys
try:
    print(len(json.load(sys.stdin)))
except Exception:
    print(0)
'
}
# cur_daemon_desk [SCREEN] -> current virtual desktop number known to the daemon for SCREEN
cur_daemon_desk() {
    local sid
    sid=$(screenid "${1:-${OUT0:-Virtual-0}}")
    [ -n "$sid" ] || sid="${1:-${OUT0:-Virtual-0}}"
    pzctl desktops list 2>/dev/null | python3 -c '
import json, sys
sid = sys.argv[1]
try:
    ds = json.load(sys.stdin)
except Exception:
    sys.exit()
for d in ds:
    if sid in d.get("current", []):
        print(d.get("number", ""))
        sys.exit()
' "$sid"
}
# modeof SCREEN DESKTOP -> the mode in effect (0 snapping, 1 tiling, 2 scrolling), or the error. It
# answers only for a connected monitor: use savedmodeof while the monitor is away.
modeof() {
    local sid mode
    sid=$(screenid "$1")
    [ -n "$sid" ] || sid="$1"
    mode=$(pzctl assignments resolve "$sid" "$2" --field mode 2>&1) || true
    case "$mode" in
    snapping) echo 0 ;;
    tiling) echo 1 ;;
    scrolling) echo 2 ;;
    *) echo "$mode" ;;
    esac
}
# savedmodeof SCREEN-ID DESKTOP -> the mode of the saved assignment of that desktop, also for a
# monitor that is away (0 snapping, 1 tiling, 2 scrolling), or empty without one
savedmodeof() {
    pzctl assignments list | python3 -c '
import json, sys
modes = {"snapping": 0, "tiling": 1, "scrolling": 2}
for a in json.load(sys.stdin):
    if a["screen"] == sys.argv[1] and a.get("desktop") == int(sys.argv[2]) and a["source"] == "saved":
        print(modes.get(a["mode"], a["mode"]))
        break
' "$1" "$2"
}
# getsetting KEY -> current effective value of setting KEY
getsetting() { pzctl settings get "[\"$1\"]" --field "$1" 2>/dev/null; }
# _pzr_setting_json KEY VALUE -> JSON object {"KEY": <value>} converting plain shell values and
# legacy GVariant syntax (<true>, <0>, <'str'>, <@as []>, <['a']>, <[{'k': <1>}]>) to JSON.
_pzr_setting_json() {
    python3 - "$1" "$2" <<'PY'
import ast, json, re, sys

key, raw = sys.argv[1], sys.argv[2]

TYPE_AT_RE = re.compile(r"@[a-zA-Z{}\(\)]+\s*")
TYPE_KW_RE = re.compile(
    r"\b(?:int16|uint16|int32|uint32|int64|uint64|double|byte|boolean|string)\s+"
)
TRUE_RE = re.compile(r"\btrue\b")
FALSE_RE = re.compile(r"\bfalse\b")

def split_quoted(text):
    """Split into (segment, is_quoted) preserving backslash-escaped string literals."""
    out = []
    buf = []
    in_s = False
    quote = ""
    esc = False
    for ch in text:
        if in_s:
            buf.append(ch)
            if esc:
                esc = False
            elif ch == "\\":
                esc = True
            elif ch == quote:
                out.append(("".join(buf), True))
                buf = []
                in_s = False
        else:
            if ch in ("'", '"'):
                if buf:
                    out.append(("".join(buf), False))
                    buf = []
                in_s = True
                quote = ch
                buf.append(ch)
            else:
                buf.append(ch)
    if buf:
        out.append(("".join(buf), in_s))
    return out

def parse_gvariant(s):
    s = s.strip()
    is_gvariant = (
        (len(s) >= 2 and s[0] == "<" and s[-1] == ">")
        or s.startswith("@")
        or (len(s) >= 1 and s[0] in "[{(")
    )
    segs = split_quoted(s)
    if is_gvariant:
        cleaned_segs = []
        for seg, is_q in segs:
            if not is_q:
                seg = seg.replace("<", "").replace(">", "")
                seg = TYPE_AT_RE.sub("", seg)
                seg = TYPE_KW_RE.sub("", seg)
            cleaned_segs.append((seg, is_q))
        segs = cleaned_segs
    cleaned = "".join(seg for seg, _ in segs).strip()
    if cleaned == "true":
        return True
    if cleaned == "false":
        return False
    try:
        return json.loads(cleaned)
    except Exception:
        pass
    py_parts = []
    for seg, is_q in segs:
        if not is_q:
            seg = TRUE_RE.sub("True", seg)
            seg = FALSE_RE.sub("False", seg)
        py_parts.append(seg)
    s_py = "".join(py_parts).strip()
    try:
        return ast.literal_eval(s_py)
    except Exception:
        return raw

val = parse_gvariant(raw)
print(json.dumps({key: val}, separators=(",", ":")))
PY
}
setting() {
    local payload
    payload=$(_pzr_setting_json "$1" "$2")
    pzctl settings set "$payload" >/dev/null
}
# gsetting KEY VALUE: set a setting via settings.set; accepts JSON or legacy GVariant syntax.
# Prints "true" on success or the error output on failure, returning plasmazonesctl exit status.
gsetting() {
    local payload out rc=0
    payload=$(_pzr_setting_json "$1" "$2")
    out=$(pzctl settings set "$payload" 2>&1) || rc=$?
    if [ "$rc" -eq 0 ]; then
        echo "true"
        return 0
    fi
    echo "$out"
    return "$rc"
}
# gsetting_ok KEY VALUE: gsetting that stage-fails unless settings.set succeeds, so a refused
# key never leaves the probe running on that key's default
gsetting_ok() {
    local r rc=0
    r=$(gsetting "$1" "$2") || rc=$?
    [ "$rc" -eq 0 ] || stage_fail "settings.set $1 $2 was not taken ($r)"
}
# config_rev -> current applied revision of config.json from settings.status
config_rev() { pzctl settings status --field applied.0.revision 2>/dev/null || echo 0; }
# wait_config_reload PREV_REV [SECONDS]: wait for the daemon's file watcher to reload config.json
wait_config_reload() {
    local prev="${1:-0}" limit="${2:-10}" i
    for ((i = 0; i < limit * 5; i++)); do
        [ "$(config_rev)" != "$prev" ] && return 0
        sleep 0.2
    done
    return 1
}
# _pzr_assign SCREEN DESKTOP LAYOUT: apply a saved assignment via assignments.apply
_pzr_assign() {
    local sid payload
    sid=$(screenid "$1")
    [ -n "$sid" ] || sid="$1"
    payload=$(python3 -c '
import json, sys
screen, desktop, layout = sys.argv[1], int(sys.argv[2]), sys.argv[3]
entry = {"screen": screen}
if desktop > 0:
    entry["desktop"] = desktop
if layout == "scrolling:" or layout == "scrolling":
    entry["mode"] = "scrolling"
elif layout.startswith("scrolling:"):
    entry["mode"] = "scrolling"
    tpl = layout[len("scrolling:"):]
    if tpl:
        entry["template"] = tpl
elif layout == "autotile:none":
    entry["mode"] = "tiling"
    entry["layout"] = "none"
elif layout.startswith("autotile:"):
    entry["mode"] = "tiling"
    entry["layout"] = layout
elif layout == "none" or layout == "":
    entry["mode"] = "snapping"
    entry["layout"] = "none"
else:
    entry["mode"] = "snapping"
    entry["layout"] = layout
print(json.dumps([entry], separators=(",", ":")))
' "$sid" "$2" "$3")
    pzctl assignments apply "$payload" >/dev/null
}
assign() { _pzr_assign "$1" 0 "$2"; }
assignd() { _pzr_assign "$1" "$2" "$3"; }
# rule_add JSON -> creates a rule via rules.save (omitting any pre-filled id) and prints its id
rule_add() {
    local clean
    clean=$(python3 -c '
import json, sys
d = json.loads(sys.argv[1])
d.pop("id", None)
print(json.dumps(d, separators=(",", ":")))
' "$1") || return 1
    pzctl rules save "$clean" --field id
}
# rule_update JSON -> updates an existing rule via rules.save (keeping id) and prints its id
rule_update() { pzctl rules save "$1" --field id; }
# rule_remove ID -> deletes rule ID via rules.remove
rule_remove() { pzctl rules remove "$1" >/dev/null; }
# layout_create JSON -> creates a zone layout via layouts.save (omitting any pre-filled id/type)
# and prints the new layout id
layout_create() {
    local clean
    clean=$(python3 -c '
import json, sys
d = json.loads(sys.argv[1])
d.pop("id", None)
d.pop("type", None)
print(json.dumps(d, separators=(",", ":")))
' "$1") || return 1
    pzctl layouts save "$clean" --field id
}
# set_virtual_screens SCREEN PARTS_JSON -> splits SCREEN (accepts IPC parts array or legacy
# {"screens":[{"displayName":...}]} object) via screens.setVirtual
set_virtual_screens() {
    local sid parts
    sid=$(screenid "$1")
    [ -n "$sid" ] || sid="$1"
    parts=$(python3 -c '
import json, sys
d = json.loads(sys.argv[1])
if isinstance(d, dict):
    d = d.get("screens", [])
out = []
for p in d:
    item = dict(p)
    if "displayName" in item and "name" not in item:
        item["name"] = item.pop("displayName")
    out.append(item)
print(json.dumps(out, separators=(",", ":")))
' "$2") || return 1
    pzctl screens setVirtual "$sid" "$parts"
}
# set_col_width_px WINDOW_ID TARGET_PX [SCREEN]: resize a scrolling column to TARGET_PX via
# placement.resizeStep (right edge delta from current strip extent); WINDOW_ID may be "active"
set_col_width_px() {
    local wid="$1" target="$2" screen="${3:-${OUT0:-Virtual-0}}" sid cur dx
    sid=$(screenid "$screen")
    [ -n "$sid" ] || sid="$screen"
    cur=$(pzctl strip get "$sid" --field model 2>/dev/null | python3 -c '
import json, sys
arg = sys.argv[1]
try:
    m = json.load(sys.stdin)
except Exception:
    sys.exit()
cols = m.get("columns", [])
if arg == "active":
    a = m.get("activeColumn", -1)
    if 0 <= a < len(cols):
        print(int(round(cols[a].get("extentPx", 0))))
    sys.exit()
u = arg.split("|")[-1].strip("{}")
for c in cols:
    for t in c.get("tiles", []):
        if t.get("windowId", "").split("|")[-1].strip("{}") == u:
            print(int(round(c.get("extentPx", 0))))
            sys.exit()
' "$wid")
    [ -n "$cur" ] || return 1
    dx=$((target - cur))
    [ "$dx" -eq 0 ] && return 0
    pzctl placement resizeStep "$wid" '["right"]' "$dx" 0 >/dev/null
}
# set_col_width_prop WINDOW_ID PROPORTION [SCREEN]: resize a scrolling column to PROPORTION of
# SCREEN's available width via placement.resizeStep
set_col_width_prop() {
    local wid="$1" prop="$2" screen="${3:-${OUT0:-Virtual-0}}" sid aw target
    sid=$(screenid "$screen")
    [ -n "$sid" ] || sid="$screen"
    aw=$(pzctl screens get "$sid" --field availableGeometry.width 2>/dev/null)
    [ -n "$aw" ] || return 1
    target=$(python3 -c 'import sys; print(int(round(float(sys.argv[1]) * float(sys.argv[2]))))' "$aw" "$prop")
    set_col_width_px "$wid" "$target" "$sid"
}
shortcut() {
    if [ "$PZR_HOST" = phosphor ]; then
        case "$1" in
        toggle_window_float)
            pctl call placement.toggleFloating --arg windowId=active >/dev/null \
                || stage_fail "shortcut toggle_window_float: placement.toggleFloating failed for the active window"
            return 0
            ;;
        *)
            stage_fail "shortcut '$1' requires --host kwin"
            ;;
        esac
    fi
    qdbus6 org.kde.kglobalaccel /component/plasmazonesd org.kde.kglobalaccel.Component.invokeShortcut "$1" \
        >/dev/null 2>&1
}
yesno() { if eval "$1"; then echo yes; else echo no; fi; }
# within GOT WANT [TOL] -> "yes" when the integer GOT is within TOL (default 2) of WANT, else
# "no (GOT vs WANT)"; assert it with check DESC "$(within ...)" = yes
within() {
    # A failed read hands an empty or non-numeric value, which arithmetic
    # would take for 0 and so answer yes beside a want of 0. Each argument
    # must be a whole integer, as check's numeric compares require.
    local t="${3:-2}"
    if ! [[ "$1" =~ ^-?[0-9]+$ && "$2" =~ ^-?[0-9]+$ && "$t" =~ ^[0-9]+$ ]]; then
        echo "no ($1 vs $2)"
        return
    fi
    local d=$(($1 - $2))
    if [ "$d" -ge "-$t" ] && [ "$d" -le "$t" ]; then echo yes; else echo "no ($1 vs $2)"; fi
}
# zoneid LAYOUT N -> the id of zone number N in layout LAYOUT
zoneid() {
    pzctl layouts get "$1" 2>/dev/null | python3 -c '
import json, sys
try:
    d = json.load(sys.stdin)
except Exception:
    sys.exit()
for z in d.get("zones", []):
    if z.get("zoneNumber") == int(sys.argv[1]):
        print(z.get("id"))' "$2"
}
# tiles SCREEN -> "N [id-tails]" from placement.tiles (N = entries not floating)
tiles() {
    local sid
    sid=$(screenid "$1")
    [ -n "$sid" ] || sid="$1"
    pzctl placement tiles "$sid" 2>/dev/null | python3 -c '
import json, sys
try:
    a = json.load(sys.stdin)
except Exception as e:
    print("unparsable:", e); sys.exit()
print(len([e for e in a if not e.get("floating")]), sorted(e.get("windowId", "")[-8:] + ("(float)" if e.get("floating") else "") for e in a))'
}
# tileorder SCREEN -> placement.tiles entries in order as captions ("(float)" marks a floating
# entry), named from the IDWIN lines ids left in the log. The list is the last batch the daemon
# sent for SCREEN, whatever desktop it was for: read it only after a batch you counted.
tileorder() {
    local src="$LOG" sid
    [ "$PZR_HOST" = phosphor ] && src="$NEST/idwin.log"
    sid=$(screenid "$1")
    [ -n "$sid" ] || sid="$1"
    pzctl placement tiles "$sid" 2>/dev/null | python3 -c '
import json, re, sys
try:
    log = open(sys.argv[1], errors="replace").read()
except OSError:
    log = ""
names = dict(re.findall(r"IDWIN \{([^}]+)\} cap=(\S+)", log))
try:
    a = json.load(sys.stdin)
except Exception as e:
    print("unparsable:", e); sys.exit()
out = []
for e in a:
    u = e.get("windowId", "").split("|")[-1].strip("{}")
    out.append(names.get(u, u[-8:]) + ("(float)" if e.get("floating") else ""))
print(" ".join(out) if out else "(none)")' "$src"
}
# striporder SCREEN -> the strip's columns in order as captions ("a | b | f+c" for a two-tile
# column), from strip.get model and the IDWIN lines (run ids first)
striporder() {
    local src="$LOG" sid out
    [ "$PZR_HOST" = phosphor ] && src="$NEST/idwin.log"
    sid=$(screenid "$1")
    [ -n "$sid" ] || sid="$1"
    if ! out=$(pzctl strip get "$sid" --field model 2>/dev/null); then
        echo "(empty)"
        return 0
    fi
    printf '%s\n' "$out" | python3 -c '
import json, re, sys
try:
    log = open(sys.argv[1], errors="replace").read()
except OSError:
    log = ""
names = dict(re.findall(r"IDWIN \{([^}]+)\} cap=(\S+)", log))
try:
    m = json.load(sys.stdin)
except Exception as e:
    print("unparsable:", e); sys.exit()
cols = []
for c in m.get("columns", []):
    ts = []
    for t in c.get("tiles", []):
        u = t.get("windowId", "").split("|")[-1].strip("{}")
        ts.append(names.get(u, u[-8:]))
    cols.append("+".join(ts))
print(" | ".join(cols) if cols else "(empty)")' "$src"
}
# instrip CAPTION [SCREEN] -> "yes" when a column of SCREEN's strip (default OUT0 or Virtual-0) holds
# CAPTION, else "no" (run ids first, so striporder can name it)
instrip() {
    if striporder "${2:-${OUT0:-Virtual-0}}" | tr ' |+' '\n\n\n' | grep -qxF "$1"; then echo yes; else echo no; fi
}

# dpid -> the nested daemon's pid, or nothing (status 1): the kernel-verified peer pid listening
# on the nested placement IPC socket (SO_PEERCRED), gated two more ways so it can never name the
# host daemon: its comm is plasmazonesd (or phosphor), and its environment carries a
# dbus-run-session bus under /tmp/dbus- (the login bus never does).
dpid() {
    local p="" sock
    if [ "$PZR_HOST" = phosphor ]; then
        sock="${PHOSPHOR_SOCKET:-$NEST/phosphor.sock}"
    else
        sock="$XDG_RUNTIME_DIR/plasmazones-$WAYLAND_DISPLAY.sock"
        [ -S "$sock" ] || sock="$XDG_RUNTIME_DIR/phosphor-placement-$WAYLAND_DISPLAY.sock"
    fi
    # An empty answer is retried for about 2 s while a daemon comes up.
    for _ in 1 2 3 4 5; do
        if [ -S "$sock" ]; then
            p=$(python3 -c '
import socket, struct, sys
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.settimeout(2.0)
try:
    s.connect(sys.argv[1])
    pid, _, _ = struct.unpack("3i", s.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
    if pid > 0:
        print(pid)
except OSError:
    sys.exit(1)
finally:
    s.close()
' "$sock" 2>/dev/null) || true
            [ -n "$p" ] && break
        fi
        sleep 0.4
    done
    [ -n "$p" ] || return 1
    local expected_comm="plasmazonesd"
    [ "$PZR_HOST" = phosphor ] && expected_comm="phosphor"
    [ "$(cat "/proc/$p/comm" 2>/dev/null)" = "$expected_comm" ] || return 1
    tr '\0' '\n' < "/proc/$p/environ" 2>/dev/null | grep -qE '^DBUS_SESSION_BUS_ADDRESS=unix:(path|abstract)=/tmp/dbus-' || return 1
    echo "$p"
}
# dlogged: the running daemon is the one this probe started with (or that drestart started), the
# daemon whose log dlog reads. The comparison is against daemon.pid and PZR_DAEMON_PID, the owner
# recorded when lib.sh finished loading and again after each drestart. A pass leaves the pid it
# validated in PZR_DLOGGED_PID.
PZR_DAEMON_PID=""
PZR_DLOGGED_PID=""
dlogged() {
    local p
    PZR_DLOGGED_PID=""
    p=$(dpid) || return 1
    [ "$p" = "$(cat "$NEST/daemon.pid" 2>/dev/null)" ] || return 1
    [ -z "$PZR_DAEMON_PID" ] || [ "$p" = "$PZR_DAEMON_PID" ] || return 1
    PZR_DLOGGED_PID="$p"
}
# dlogged_wait: dlogged, retried for about 5 s, for the checks that run right after a start or a
# restart
dlogged_wait() {
    for _ in $(seq 10); do
        dlogged && return 0
        sleep 0.5
    done
    return 1
}
# downer_note -> "owner pid P, daemon.pid D, started with S" for a failure message ("none" for a missing one)
downer_note() { echo "owner pid $(dpid || echo none), daemon.pid $(cat "$NEST/daemon.pid" 2>/dev/null || echo none), started with ${PZR_DAEMON_PID:-none}"; }
# dstop: freeze the nested daemon (SIGSTOP; incoming IPC connections queue in the kernel backlog),
# status 1 when the gate finds no daemon. dcont lets it run again; every cleanup runs dcont first,
# so a failed staging never leaves the daemon stopped.
dstop() {
    DSTOPPED=$(dpid) || {
        DSTOPPED=""
        echo "  no gated nested daemon pid, the daemon was not stopped"
        return 1
    }
    kill -STOP "$DSTOPPED"
}
dcont() {
    [ -n "$DSTOPPED" ] && kill -CONT "$DSTOPPED"
    DSTOPPED=""
}
# dsend_prepare [COUNT]: restart the nested daemon while pre-connecting COUNT placement IPC
# sockets BEFORE the compositor bridge reconnects. QEventDispatcherGlib dispatches QSocketNotifiers
# in registration order, so a socket accepted ahead of the bridge runs BEFORE bridge windowClosed
# events when both wake together on dcont. One armed helper watches the runtime directory via
# inotify so all COUNT sockets enter the role socket's listen queue before KWin's reconnect thread
# wakes KWin's main loop, then verifies accept order from daemon.log.
PZR_DSEND_QUEUE=()
_pzr_dsend_spawn_batch() {
    local sock_path="$1" armed_f="$2" ready_f="$3" wait_sock="$4"
    shift 4
    python3 - "$sock_path" "$armed_f" "$ready_f" "$wait_sock" "$@" </dev/null >/dev/null 2>&1 <<'PY' &
import ctypes, errno, json, os, select, socket, sys, time

sock_path, armed_f, ready_f, wait_sock = sys.argv[1:5]
wait_mode = wait_sock == "1"
pairs = []
args = sys.argv[5:]
for i in range(0, len(args), 2):
    pairs.append((args[i], args[i + 1]))

def _unlink(p):
    try:
        os.unlink(p)
    except OSError:
        pass

def _cleanup_fifos():
    _unlink(armed_f)
    _unlink(ready_f)
    for in_f, sent_f in pairs:
        _unlink(in_f)
        _unlink(sent_f)

inotify_fd = -1
if wait_mode:
    try:
        libc = ctypes.CDLL("libc.so.6", use_errno=True)
        IN_NONBLOCK = 0o0004000
        IN_CLOEXEC = 0o2000000
        IN_CREATE = 0x00000100
        IN_MOVED_TO = 0x00000080
        fd = libc.inotify_init1(IN_NONBLOCK | IN_CLOEXEC)
        if fd >= 0:
            sock_dir = os.path.dirname(sock_path).encode("utf-8")
            wd = libc.inotify_add_watch(fd, sock_dir, IN_CREATE | IN_MOVED_TO)
            if wd >= 0:
                inotify_fd = fd
            else:
                os.close(fd)
    except Exception:
        inotify_fd = -1

try:
    with open(armed_f, "w", encoding="utf-8") as f:
        f.write("armed\n")
    _unlink(armed_f)
except OSError:
    if inotify_fd >= 0:
        os.close(inotify_fd)
    _cleanup_fifos()
    sys.exit(1)

socks = []
try:
    deadline = time.monotonic() + (15.0 if wait_mode else 5.0)
    for _ in pairs:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.settimeout(5.0)
        while True:
            try:
                s.connect(sock_path)
                break
            except OSError as exc:
                if not wait_mode or time.monotonic() >= deadline:
                    s.close()
                    raise
                if exc.errno == errno.ECONNREFUSED:
                    # bind() already happened; listen() follows microseconds later.
                    time.sleep(0)
                    continue
                if inotify_fd >= 0:
                    r, _, _ = select.select([inotify_fd], [], [], 0.01)
                    if r:
                        try:
                            os.read(inotify_fd, 4096)
                        except OSError:
                            pass
                else:
                    time.sleep(0.0005)
        socks.append(s)
    if inotify_fd >= 0:
        os.close(inotify_fd)
        inotify_fd = -1
    # Complete one round-trip call on each socket so IpcRouter has accepted all of them and
    # daemon.log records their reads lines at the accept point.
    handshake = json.dumps(
        {"id": 1, "type": "call", "target": "screens", "fn": "list", "args": []},
        separators=(",", ":"),
    ).encode("utf-8") + b"\n"
    for s in socks:
        s.sendall(handshake)
    for s in socks:
        buf = bytearray()
        while b"\n" not in buf:
            chunk = s.recv(4096)
            if not chunk:
                raise OSError("EOF during handshake")
            buf.extend(chunk)
except OSError:
    if inotify_fd >= 0:
        os.close(inotify_fd)
    for s in socks:
        s.close()
    try:
        with open(ready_f, "w", encoding="utf-8") as f:
            f.write("err\n")
    except OSError:
        pass
    _cleanup_fifos()
    sys.exit(1)

with open(ready_f, "w", encoding="utf-8") as f:
    f.write("ready\n")
_unlink(ready_f)

try:
    for s, (in_f, sent_f) in zip(socks, pairs):
        with open(in_f, "rb") as f:
            payload = f.read()
        if payload:
            s.sendall(payload)
        with open(sent_f, "w", encoding="utf-8") as f:
            f.write("sent\n")
        s.settimeout(10.0)
        reply = bytearray()
        while b"\n" not in reply:
            chunk = s.recv(4096)
            if not chunk:
                break
            reply.extend(chunk)
        s.close()
except OSError:
    pass
finally:
    for s in socks:
        try:
            s.close()
        except OSError:
            pass
    _cleanup_fifos()
PY
    PZR_DSEND_LAST_PID=$!
    PZR_MONPIDS="$PZR_MONPIDS $PZR_DSEND_LAST_PID"
}

dsend_open() {
    local base="$NEST/dsend-$BASHPID-$RANDOM"
    local armed_f="$base.armed"
    local ready_f="$base.ready"
    local in_f="$base.in"
    local sent_f="$base.sent"
    mkfifo "$armed_f" "$ready_f" "$in_f" "$sent_f" || return 1
    _pzr_dsend_spawn_batch "$PZR_SOCK" "$armed_f" "$ready_f" 0 "$in_f" "$sent_f" || return 1
    local helper_pid="$PZR_DSEND_LAST_PID"
    local line=""
    if ! read -t 5 -r line < "$armed_f" || [ "$line" != "armed" ]; then
        kill "$helper_pid" 2>/dev/null || true
        rm -f "$armed_f" "$ready_f" "$in_f" "$sent_f"
        return 1
    fi
    line=""
    if ! read -t 5 -r line < "$ready_f" || [ "$line" != "ready" ]; then
        kill "$helper_pid" 2>/dev/null || true
        rm -f "$armed_f" "$ready_f" "$in_f" "$sent_f"
        return 1
    fi
    PZR_DSEND_QUEUE+=("$in_f|$sent_f")
}

dsend_prepare() {
    local count="${1:-1}"
    # Connect to the role socket (bound first in DaemonIpcServer, ahead of the app socket) so our
    # connections enter the first QLocalServer's accept backlog ahead of KWin's reconnect.
    local role_sock="$XDG_RUNTIME_DIR/phosphor-placement-$WAYLAND_DISPLAY.sock"
    local attempt i base armed_f ready_f in_f sent_f line helper_pid
    local fifo_args=() pairs=()
    for attempt in 1 2 3 4 5; do
        fifo_args=()
        pairs=()
        base="$NEST/dsend-$BASHPID-$attempt-$RANDOM"
        armed_f="$base.armed"
        ready_f="$base.ready"
        mkfifo "$armed_f" "$ready_f" || return 1
        for i in $(seq 1 "$count"); do
            in_f="$base-$i.in"
            sent_f="$base-$i.sent"
            mkfifo "$in_f" "$sent_f" || return 1
            fifo_args+=("$in_f" "$sent_f")
            pairs+=("$in_f|$sent_f")
        done
        dkill
        rm -f "$role_sock" "$PZR_SOCK"
        _pzr_dsend_spawn_batch "$role_sock" "$armed_f" "$ready_f" 1 "${fifo_args[@]}" || return 1
        helper_pid="$PZR_DSEND_LAST_PID"
        line=""
        if ! read -t 5 -r line < "$armed_f" || [ "$line" != "armed" ]; then
            kill "$helper_pid" 2>/dev/null || true
            rm -f "$armed_f" "$ready_f" "${fifo_args[@]}"
            return 1
        fi
        drestart
        local ok=1
        line=""
        if ! read -t 10 -r line < "$ready_f" || [ "$line" != "ready" ]; then
            ok=0
        fi
        # Wait for the KWin compositor bridge to reconnect and check accept order in daemon.log.
        local bridge_ln="" screens_ln=""
        if [ "$ok" = 1 ]; then
            for _ in $(seq 50); do
                bridge_ln=$(grep -nE 'the compositor is .* with version [0-9]+ of the bridge' "$NEST/daemon.log" 2>/dev/null | head -1 | cut -d: -f1)
                [ -n "$bridge_ln" ] && break
                sleep 0.2
            done
            screens_ln=$(grep -n 'org.phosphor.placementipc.reads: screens' "$NEST/daemon.log" 2>/dev/null | sed -n "${count}p" | cut -d: -f1)
            if [ -n "$bridge_ln" ] && [ -n "$screens_ln" ] && [ "$screens_ln" -lt "$bridge_ln" ]; then
                PZR_DSEND_QUEUE+=("${pairs[@]}")
                sleep 2
                return 0
            fi
        fi
        # Clean up this attempt's helper before retrying.
        kill "$helper_pid" 2>/dev/null || true
        rm -f "$armed_f" "$ready_f" "${fifo_args[@]}"
    done
    return 1
}

# dsend TARGET FN [ARGS_JSON]: queue IPC call(s) behind a frozen daemon. Writes NDJSON requests
# synchronously onto the Unix socket (using a pre-connected dsend_prepare/dsend_open socket when
# queued, otherwise connecting directly) so the kernel queues them in exact call order. The final
# call requests a reply so the helper closes cleanly once the daemon wakes and answers.
# Multiple calls may be separated by "--" so they travel in FIFO order on a single socket stream.
# Example: dsend placement moveToZone '["org.pz.plain|uuid","{zone-id}",""]' -- placement restoreSize '[]'
dsend() {
    local in_f="" sent_f=""
    if [ "${#PZR_DSEND_QUEUE[@]}" -gt 0 ]; then
        IFS='|' read -r in_f sent_f <<< "${PZR_DSEND_QUEUE[0]}"
        PZR_DSEND_QUEUE=("${PZR_DSEND_QUEUE[@]:1}")
    fi
    python3 - "$PZR_SOCK" "$in_f" "$sent_f" "$@" <<'PY'
import json, os, socket, sys

sock_path, in_f, sent_f = sys.argv[1:4]
rest = sys.argv[4:]
calls = []
cur = []
for tok in rest:
    if tok == "--":
        if cur:
            calls.append(cur)
            cur = []
    else:
        cur.append(tok)
if cur:
    calls.append(cur)

if not calls or any(len(c) < 2 for c in calls):
    sys.stderr.write("dsend: expected TARGET FN [ARGS_JSON] [-- ...]\n")
    sys.exit(2)

buf = bytearray()
last_idx = len(calls)
for idx, c in enumerate(calls, 1):
    target, fn = c[0], c[1]
    args = json.loads(c[2]) if len(c) > 2 else []
    req = {
        "id": idx + 1,
        "type": "call",
        "target": target,
        "fn": fn,
        "args": args,
        "noReply": idx != last_idx,
    }
    buf.extend((json.dumps(req, separators=(",", ":")) + "\n").encode("utf-8"))

if in_f:
    with open(in_f, "wb") as f:
        f.write(buf)
    if sent_f:
        with open(sent_f, "r", encoding="utf-8") as f:
            f.readline()
    sys.exit(0)

s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.settimeout(5.0)
s.connect(sock_path)
s.sendall(bytes(buf))
pid = os.fork()
if pid == 0:
    devnull = os.open(os.devnull, os.O_RDWR)
    for fd in (0, 1, 2):
        os.dup2(devnull, fd)
    if devnull > 2:
        os.close(devnull)
    s.settimeout(10.0)
    try:
        reply = bytearray()
        while b"\n" not in reply:
            chunk = s.recv(4096)
            if not chunk:
                break
            reply.extend(chunk)
    except OSError:
        pass
    finally:
        s.close()
    os._exit(0)
s.close()
PY
}
# dkill: stop the nested daemon (SIGTERM through the dpid gate). drestart starts it again with the
# repo's daemon.sh; daemon.sh truncates daemon.log, so drestart first appends the old log to
# daemon.log.earlier (run.sh keeps that file too). dmark again after a restart. finish does not
# count a daemon stopped this way as a crash.
dkill() {
    [ "$PZR_HOST" = kwin ] || stage_fail "dkill requires --host kwin (Phosphor hosts placement in-process)"
    local p
    p=$(dpid) || stage_fail "no gated nested daemon pid, the daemon was not stopped"
    PZR_DAEMON_DOWN=1
    kill "$p"
    for _ in $(seq 50); do
        [ -d "/proc/$p" ] || return 0
        sleep 0.2
    done
    stage_fail "the nested daemon $p did not exit on SIGTERM"
}
drestart() {
    [ "$PZR_HOST" = kwin ] || stage_fail "drestart requires --host kwin (Phosphor hosts placement in-process)"
    cat "$NEST/daemon.log" >> "$NEST/daemon.log.earlier" 2>/dev/null
    # A probe with flag T gets the twinoutputs library in PZR_DAEMON_PRELOAD, so the daemon
    # reads the same output ids as before (run.sh).
    local preload=()
    if [ -n "${PZR_DAEMON_PRELOAD:-}" ]; then
        preload=("LD_PRELOAD=$PZR_DAEMON_PRELOAD" "ASAN_OPTIONS=${ASAN_OPTIONS:+$ASAN_OPTIONS:}verify_asan_link_order=0")
    fi
    env "${preload[@]}" PZ_NESTED_DIR="$NEST" PZ_NESTED_BUILD="${PZ_NESTED_BUILD:-build}" \
        "$PZR_REPO/tools/nested-kwin/daemon.sh" 2>&1 | tail -1
    PZR_SOCK="$XDG_RUNTIME_DIR/plasmazones-$WAYLAND_DISPLAY.sock"
    [ -S "$PZR_SOCK" ] || PZR_SOCK="$XDG_RUNTIME_DIR/phosphor-placement-$WAYLAND_DISPLAY.sock"
    dpid >/dev/null || stage_fail "the nested daemon did not come back"
    # The restarted daemon is a new pid: the snapshot is cleared so dlogged checks it against
    # daemon.pid alone, then retaken from the pid that check validated.
    PZR_DAEMON_PID=""
    dlogged_wait || stage_fail "the daemon owning the placement IPC socket is not the one daemon.sh started ($(downer_note))"
    PZR_DAEMON_PID="$PZR_DLOGGED_PID"
    PZR_DAEMON_DOWN=0
}

# --------------------------------------------------------------------------------------------
# Logs and IPC events
# --------------------------------------------------------------------------------------------

# emark / dmark set a mark in the compositor log / the daemon log; elog / dlog PATTERN print the
# matching text since the mark. Pass bare uuids to them: a full "app|uuid" id is an ERE alternation.
emark() { EMARK=$(($(wc -l < "$LOG") + 1)); }
dmark() { DMARK=$(($(wc -l < "$NEST/daemon.log") + 1)); }
elog() { tail -n +"${EMARK:-1}" "$LOG" | grep -oE "($1).*" | cut -c1-220; }
dlog() { tail -n +"${DMARK:-1}" "$NEST/daemon.log" | grep -oE "($1).*" | cut -c1-220; }
# settlerows UUID: the daemon's reportOutputSettle rows for UUID since dmark; verdictof UUID: the
# last one's verdict (1 Readopt, 2 EvacueeFloat, 3 Reassert, 4 UserMove)
settlerows() { dlog "reportOutputSettle: [^ ]*$1.*" | sed 's/org.pz.plain|//; s/^/    /'; }
verdictof() { dlog "reportOutputSettle: [^ ]*$1.*" | tail -1 | grep -o "verdict [0-9]*" | grep -o "[0-9]*"; }
# dragcancelled UUID: true or false, what the effect told the daemon at the last end of a drag of
# UUID since dmark (a cancel or a drop), or empty without one
dragcancelled() { dlog "endDrag: .*$1.*cancelled= (true|false)" | tail -1 | grep -oE "cancelled= (true|false)" | cut -d' ' -f2; }
# floatsends UUID [true|false]: setWindowFloatingForScreen sends for UUID since dmark with that value
floatsends() { dlog "setWindowFloatingForScreen: windowId= [^ ]*$1" | grep -c "floating= ${2:-true}"; }
# reseated ENGINE UUID: "<ENGINE>Engine::readoptParked: <id> re-seated" lines since dmark
reseated() { dlog "${1}Engine::readoptParked: [^ ]*$2[^ ]* re-seated" | wc -l; }
# handoffs UUID: "SnapEngine::handoffReceive: <id> ..." lines since dmark
handoffs() { dlog "SnapEngine::handoffReceive: [^ ]*$1.*" | sed 's/org.pz.plain|//'; }
# ipc_mon_start FILE EVENT...: subscribe to placement IPC events via plasmazonesctl into FILE,
# stopped by finish. mmark FILE sets MMARK past its end.
ipc_mon_start() {
    local f="$1"
    shift
    [ -f "$PZR_CTL" ] && [ -x "$PZR_CTL" ] || stage_fail "plasmazonesctl not found for ipc_mon_start"
    : > "$f"
    env -u LD_PRELOAD -u PLASMAZONES_SOCKET -u PLASMAZONESD_SOCKET \
        -u PHOSPHOR_PLACEMENT_SOCKET -u PHOSPHOR_SOCKET \
        "$PZR_CTL" --socket "$PZR_SOCK" subscribe --reconnect "$@" >> "$f" 2>&1 &
    PZR_MONPIDS="$PZR_MONPIDS $!"
    sleep 1
}
mmark() { MMARK=$(($(wc -l < "$1") + 1)); }
# ipc_events FILE: raw NDJSON event lines recorded since MMARK
ipc_events() { tail -n +"${MMARK:-1}" "$1" 2>/dev/null; }
# wfc FILE UUID: the floating values ("true false ...") reported for UUID in placement.windowsChanged
# events since MMARK; wfct FILE UUID: count of true; wfclast FILE UUID: last value or empty.
wfc() {
    ipc_events "$1" | python3 -c '
import json, sys
u = sys.argv[1]
out = []
for line in sys.stdin:
    line = line.strip()
    if not line.startswith("{"):
        continue
    try:
        ev = json.loads(line)
    except Exception:
        continue
    if ev.get("target") != "placement" or ev.get("event") != "windowsChanged":
        continue
    args = ev.get("args") or []
    payload = args[0] if args and isinstance(args[0], dict) else {}
    for w in payload.get("changed", []):
        if u in w.get("windowId", ""):
            out.append("true" if w.get("floating") else "false")
if out:
    print(" ".join(out), end=" ")
' "$2"
}
wfct() { wfc "$1" "$2" | tr ' ' '\n' | grep -xc 'true' || true; }
wfclast() { wfc "$1" "$2" | awk '{ print $NF }'; }
# floatlisted ID -> how many entries of placement.windows are floating and name ID (0 or 1)
floatlisted() {
    pzctl placement windows 2>/dev/null | python3 -c '
import json, sys
u = sys.argv[1].split("|")[-1]
try:
    wins = json.load(sys.stdin)
except Exception:
    print(0); sys.exit()
print(sum(1 for w in wins if w.get("floating") and u in w.get("windowId", "")))
' "$1"
}
# kwinpid -> the nested compositor's pid: the kwin_wayland serving this session's socket
kwinpid() { pgrep -u "$(id -u)" -f "^kwin_wayland .*--socket $WAYLAND_DISPLAY( |\$)" | head -1; }
# monocleof UUID -> the monocle flag ("true"/"false") of the last "Autotile tile request" naming
# UUID since emark
monocleof() { elog "Autotile tile request: [^ ]*$1.*" | tail -1 | grep -o "monocle= [a-z]*" | cut -d' ' -f2; }

# --------------------------------------------------------------------------------------------
# Window frames, desktops, strips, rules, session state and animation legs
# --------------------------------------------------------------------------------------------

# frame CAPTION [EXTRA] -> "x,y wxh @OUTPUT max=N" for the window with CAPTION, followed by the
# value of the JS expression EXTRA on w when given (for example '" fs=" + w.fullScreen')
frame() {
    wprop "$1" 'w.frameGeometry.x + "," + w.frameGeometry.y + " " + w.frameGeometry.width + "x" + w.frameGeometry.height + " @" + w.output.name + " max=" + w.maximizeMode'"${2:+ + ($2)}"
}
# frames CAPTION... -> "CAP x,y wxh | ..." for those windows, sorted by caption
frames() {
    if [ "$PZR_HOST" = phosphor ]; then
        pctl call windows.list 2>/dev/null | python3 -c '
import json, sys
want = set(sys.argv[1:])
try:
    wins = json.load(sys.stdin)
except Exception:
    sys.exit()
out = []
for w in wins:
    c = w.get("title", "")
    if c in want:
        out.append("%s %s,%s %sx%s" % (c, w.get("x", 0), w.get("y", 0), w.get("width", 0), w.get("height", 0)))
out.sort()
print(" | ".join(out))' "$@"
        return 0
    fi
    local list="" c
    for c in "$@"; do
        list="$list${list:+, }\"$c\""
    done
    jsread FRAMES "(function () { var want = [$list]; var out = []; const w = workspace.windowList(); for (var i = 0; i < w.length; i++) { var c = w[i].caption; if (want.indexOf(c) >= 0) { out.push(c + \" \" + w[i].frameGeometry.x + \",\" + w[i].frameGeometry.y + \" \" + w[i].frameGeometry.width + \"x\" + w[i].frameGeometry.height); } } out.sort(); return out.join(\" | \"); })()"
}
# wstat CAPTION ID -> "<geo> floating=B zone='ZONE'": KWin's view and the daemon's of one window
wstat() { echo "$(geo "$1") floating=$(floating "$2") zone='$(zoneof "$2")'"; }
# center CAPTION -> "X Y", the center of the window's frame
centre() { geo "$1" | awk '{ print int($1 + $3 / 2), int($2 + $4 / 2) }'; }
# place CAPTION X Y: move the window to (X, Y) at its size, then settle 1 s
place() {
    moveto "$1" "$2" "$3"
    sleep 1
}
# floatkey CAPTION: focus the window and press the float shortcut
floatkey() {
    activate "$1"
    shortcut toggle_window_float
    sleep 2
}
# tilelist SCREEN -> the id tails of placement.tiles (tiles without its count)
tilelist() { tiles "$1" | cut -d' ' -f2-; }
# layoutof SCREEN [DESKTOP] -> the layout assigned to SCREEN (on DESKTOP when given, else current)
layoutof() {
    local sid out
    sid=$(screenid "$1")
    [ -n "$sid" ] || sid="$1"
    if [ -n "${2:-}" ]; then
        out=$(pzctl assignments resolve "$sid" "$2" 2>/dev/null) || return 0
    else
        out=$(pzctl assignments resolve "$sid" 2>/dev/null) || return 0
    fi
    printf '%s\n' "$out" | python3 -c '
import json, sys
try:
    d = json.load(sys.stdin)
except Exception:
    sys.exit()
mode = d.get("mode", "")
if mode == "scrolling":
    tpl = d.get("template", "")
    print("scrolling:" + ("" if tpl in ("", "none") else tpl))
else:
    print(d.get("layout", ""))
'
}

# deskids -> KWin's desktop ids, one per line in desktop order; deskid N -> the id of desktop N
deskids() {
    if [ "$PZR_HOST" = phosphor ]; then
        pctl call workspaces.list 2>/dev/null | python3 -c '
import json, sys
try:
    ws = json.load(sys.stdin)
except Exception:
    sys.exit()
for w in ws:
    if w.get("uuid"):
        print(w["uuid"])'
        return 0
    fi
    qdbus6 --literal org.kde.KWin /VirtualDesktopManager org.freedesktop.DBus.Properties.Get \
        org.kde.KWin.VirtualDesktopManager desktops | grep -o '"[0-9a-f-]\{36\}"' | tr -d '"'
}
deskid() { deskids | sed -n "${1}p"; }

# stripx [SCREEN] -> the strip's columns as "[captions extentPx] ..." ("(no strip)" when empty),
# named from the IDWIN lines ids left in the log; SCREEN defaults to OUT0 (Virtual-0 on KWin).
# extent CAPTION [SCREEN] -> the extent of the column holding CAPTION alone, empty when it is not in the strip.
stripx() {
    local src="$LOG" s="${1:-${OUT0:-Virtual-0}}" sid out
    [ "$PZR_HOST" = phosphor ] && src="$NEST/idwin.log"
    sid=$(screenid "$s")
    [ -n "$sid" ] || sid="$s"
    if ! out=$(pzctl strip get "$sid" --field model 2>/dev/null); then
        echo "(no strip)"
        return 0
    fi
    printf '%s\n' "$out" | python3 -c '
import json, re, sys
try:
    log = open(sys.argv[1], errors="replace").read()
except OSError:
    log = ""
names = dict(re.findall(r"IDWIN \{([^}]+)\} cap=(\S+)", log))
try:
    m = json.load(sys.stdin)
except Exception as e:
    print("unparsable:", e); sys.exit()
out = []
for c in m.get("columns", []):
    caps = []
    for t in c.get("tiles", []):
        u = t.get("windowId", "").split("|")[-1].strip("{}")
        caps.append(names.get(u, u[-8:]))
    out.append("[%s %s]" % ("+".join(caps), c.get("extentPx")))
print(" ".join(out) or "(no strip)")' "$src"
}
extent() { stripx "${2:-${OUT0:-Virtual-0}}" | grep -o "\[$1 [0-9]*\]" | head -1 | tr -d '[]' | awk '{ print $2 }'; }

# The nested rules.json, read straight from disk. rule_rows -> one "name|enabled|desktops|routes"
# line per rule that names a desktop, where desktops are its virtualDesktop match values and routes
# its routeToDesktop targets (both comma-joined); rule_row NAME -> that rule's line without the
# name; rule_desktops -> every virtualDesktop match value of every rule, sorted, comma-joined.
rule_rows() {
    python3 -c '
import json, sys
try:
    d = json.load(open(sys.argv[1]))
except Exception as e:
    print("unreadable|%s||" % e); sys.exit()
rules = d.get("rules", []) if isinstance(d, dict) else d
def leaves(m, out):
    if isinstance(m, dict):
        if m.get("field") == "virtualDesktop":
            out.append(m.get("value"))
        for v in m.values():
            leaves(v, out)
    elif isinstance(m, list):
        for v in m:
            leaves(v, out)
for r in rules:
    vd = []
    leaves(r.get("match", {}), vd)
    route = [a.get("targetDesktop") for a in r.get("actions", []) if a.get("type") == "routeToDesktop"]
    if vd or route:
        print("%s|%s|%s|%s" % (r.get("name", "?"), r.get("enabled"), ",".join(map(str, vd)), ",".join(map(str, route))))
' "$XDG_CONFIG_HOME/phosphor-works/plasmazones/rules.json"
}
rule_row() { rule_rows | grep "^$1|" | cut -d'|' -f2-; }
rule_desktops() {
    python3 -c '
import json, sys
try:
    d = json.load(open(sys.argv[1]))
except Exception as e:
    print("unreadable", e); sys.exit()
out = []
def leaves(m):
    if isinstance(m, dict):
        if m.get("field") == "virtualDesktop":
            out.append(m.get("value"))
        for v in m.values():
            leaves(v)
    elif isinstance(m, list):
        for v in m:
            leaves(v)
for r in (d.get("rules", []) if isinstance(d, dict) else d):
    leaves(r.get("match", {}))
print(",".join(str(x) for x in sorted(out, key=str)))
' "$XDG_CONFIG_HOME/phosphor-works/plasmazones/rules.json"
}
# rule_state ID -> "present enabled=B desktop=[values]" for the rule with ID as rules.list
# reports it, or "absent"
rule_state() {
    pzctl rules list 2>/dev/null | python3 -c '
import json, sys
rid = sys.argv[1]
try:
    d = json.load(sys.stdin)
except Exception as e:
    print("unparsable:", e); sys.exit()
rules = d.get("rules", []) if isinstance(d, dict) else d
for r in rules:
    if r.get("id") == rid:
        vals = []
        def walk(m):
            if isinstance(m, dict):
                if m.get("field") == "virtualDesktop":
                    vals.append(m.get("value"))
                for v in m.values():
                    walk(v)
            elif isinstance(m, list):
                for v in m:
                    walk(v)
        walk(r.get("match"))
        print("present enabled=%s desktop=%s" % (r.get("enabled"), vals)); sys.exit()
print("absent")' "$1"
}

# placements [UID] -> the session.json WindowPlacements as "_version=V (string|object) | <id-tail>
# screen=S freeGeo={OUTPUT: x,y wxh, ...} | ...", limited to records whose windowId holds UID
placements() {
    python3 -c '
import json, sys
path = sys.argv[1]
uid = sys.argv[2] if len(sys.argv) > 2 else ""
try:
    d = json.load(open(path))
except Exception as e:
    print("session.json unreadable:", e); sys.exit()
def find(o):
    if isinstance(o, dict):
        for k, v in o.items():
            if k == "WindowPlacements":
                return v
            r = find(v)
            if r is not None:
                return r
    return None
wp = find(d)
if wp is None:
    print("(no WindowPlacements)"); sys.exit()
form = "string" if isinstance(wp, str) else "object"
if isinstance(wp, str):
    wp = json.loads(wp)
out = []
for app, recs in wp.items():
    if not isinstance(recs, list):
        continue
    for r in recs:
        if uid not in r.get("windowId", ""):
            continue
        fg = r.get("freeGeo", {})
        out.append("%s screen=%s freeGeo={%s}" % (r.get("windowId", "")[-8:], r.get("screenId"), ", ".join("%s: %s,%s %sx%s" % (k, v.get("x"), v.get("y"), v.get("width"), v.get("height")) for k, v in fg.items())))
print("_version=%s (%s) | %s" % (wp.get("_version", "absent"), form, " | ".join(out) or "(no record)"))
' "$XDG_CONFIG_HOME/phosphor-works/plasmazones/session.json" "$@"
}

# Animation legs, from the effect's "Started animation from QRectF(..) to QRectF(..) duration: N"
# lines since emark. legs -> one "x y w h|x y w h|ms" line per leg (from, to, duration);
# legtoward "X Y W H" -> the first leg whose target is within 2 px of that rect; lastlegms -> the
# duration of the last leg. firstleg waits up to 1.5 s for the first leg and prints it raw as
# "QRectF(..)|QRectF(..)|ms", for matching against the effect's other animation lines, and
# qrectf_centre "QRectF(x,y wxh)" -> "cx cy" reads one of those rects.
legs() {
    elog "Started animation from QRectF[(][^)]*[)] to QRectF[(][^)]*[)] duration: [0-9]*" \
        | sed 's/Started animation from QRectF(\([-0-9.]*\),\([-0-9.]*\) \([0-9.]*\)x\([0-9.]*\)) to QRectF(\([-0-9.]*\),\([-0-9.]*\) \([0-9.]*\)x\([0-9.]*\)) duration: \([0-9]*\).*/\1 \2 \3 \4|\5 \6 \7 \8|\9/'
}
legtoward() {
    legs | awk -F'|' -v want="$1" '
        function near(a, b,   i, n, m, x, y) { n = split(a, x, " "); m = split(b, y, " "); if (n < 4 || m < 4) return 0;
            for (i = 1; i <= 4; i++) { if (x[i] - y[i] > 2 || y[i] - x[i] > 2) return 0 } return 1 }
        near($2, want) { print; exit }'
}
lastlegms() { elog "Started animation from .*" | tail -1 | grep -o "duration: [0-9]*" | grep -o "[0-9]*"; }
firstleg() {
    local line=""
    for _ in $(seq 30); do
        line=$(elog "Started animation from " | head -1)
        [ -n "$line" ] && break
        sleep 0.05
    done
    [ -n "$line" ] || return 1
    echo "$line" | sed 's/Started animation from \(QRectF([^)]*)\) to \(QRectF([^)]*)\) duration: \([0-9]*\).*/\1|\2|\3/'
}
qrectf_centre() {
    echo "$1" | sed 's/QRectF(\([-0-9.]*\),\([-0-9.]*\) \([0-9.]*\)x\([0-9.]*\))/\1 \2 \3 \4/' \
        | awk '{ print int($1 + $3 / 2), int($2 + $4 / 2) }'
}

# --------------------------------------------------------------------------------------------
# The last session check, here because it needs dpid: every reader of the daemon log assumes the
# running daemon is the one daemon.sh started.
# --------------------------------------------------------------------------------------------
dlogged_wait || stage_fail "the daemon owning the placement IPC socket is not the one daemon.sh started ($(downer_note)), so daemon.log is not its log"
# The daemon this probe starts with, the one the check above validated. finish counts a different
# owner later as a replacement.
PZR_DAEMON_PID="$PZR_DLOGGED_PID"
