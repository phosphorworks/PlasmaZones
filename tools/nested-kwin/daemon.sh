#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Start the BUILD-TREE plasmazonesd inside the nested session. run-nested.sh
# shadows the D-Bus service file, so activation on the nested bus already
# starts a build-tree daemon in-session; this evicts whatever holds the name
# so the run has one daemon with a known pid and log, and reaps daemons left
# behind by earlier sessions whose bus is gone. Never touches the host
# session's own daemon.
#
# ONE run at a time per nested session. Two concurrent runs against the same
# PZ_NESTED_DIR each evict the other's daemon through the bus-owner kill and
# each overwrite the other's daemon.pid, so both end up reporting a pid that
# is either dead or not theirs. That is not guarded here because the harness
# is already documented as one-session-per-directory (run-nested.sh pairs a
# distinct PZ_NESTED_SOCKET with a distinct PZ_NESTED_DIR); two sessions
# sharing a directory are broken well before this script runs.
set -euo pipefail
# Resolved by the same file run-nested.sh sources — a divergence here points
# this script at a different state dir than the session it is meant to join.
. "$(dirname "$0")/nest-dir.sh"
if [ ! -r "$NEST/env.sh" ]; then
    echo "no nested session state at $NEST/env.sh; start run-nested.sh first" >&2
    exit 1
fi
# Clear any host IPC socket overrides before sourcing env.sh so plasmazonesctl
# can never reach the user's real desktop daemon.
unset PLASMAZONES_SOCKET PLASMAZONESD_SOCKET PHOSPHOR_PLACEMENT_SOCKET PHOSPHOR_SOCKET
. "$NEST/env.sh"

# env.sh is written just before kwin_wayland starts, so on a fast follow-up
# the compositor may not be listening yet. Wait for the socket, bounded. It is
# in the session's own runtime directory, which env.sh names.
SOCK="$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY"
for _ in $(seq 1 50); do
    [ -S "$SOCK" ] && break
    sleep 0.2
done
if [ ! -S "$SOCK" ]; then
    echo "nested compositor socket $SOCK never appeared; is run-nested.sh up?" >&2
    exit 1
fi

BUILD="${PZ_NESTED_BUILD:-build}"

resolve_plasmazonesctl() {
    if [ -n "${PLASMAZONESCTL:-}" ]; then
        if [ -f "$PLASMAZONESCTL" ] && [ -x "$PLASMAZONESCTL" ]; then
            printf '%s\n' "$PLASMAZONESCTL"
            return 0
        fi
        echo "PLASMAZONESCTL points to '$PLASMAZONESCTL', which is not an executable file." >&2
        return 1
    fi
    local build_ctl="$PZ_NESTED_REPO/$BUILD/bin/plasmazonesctl"
    if [ -f "$build_ctl" ] && [ -x "$build_ctl" ]; then
        printf '%s\n' "$build_ctl"
        return 0
    fi
    local sibling_ctl
    sibling_ctl="$(cd -- "$(dirname -- "$0")" && pwd)/plasmazonesctl"
    if [ -f "$sibling_ctl" ] && [ -x "$sibling_ctl" ]; then
        printf '%s\n' "$sibling_ctl"
        return 0
    fi
    if command -v plasmazonesctl >/dev/null 2>&1; then
        command -v plasmazonesctl
        return 0
    fi
    echo "plasmazonesctl was not found at $build_ctl or on PATH. Build plasmazonesctl or set PLASMAZONESCTL." >&2
    return 1
}

PLASMAZONESCTL_BIN=$(resolve_plasmazonesctl)
PZ_SOCK="$XDG_RUNTIME_DIR/plasmazones-$WAYLAND_DISPLAY.sock"
ROLE_SOCK="$XDG_RUNTIME_DIR/phosphor-placement-$WAYLAND_DISPLAY.sock"

# Strip LD_PRELOAD (for example regression twinoutputs, which links QtGui) and
# socket override variables whenever invoking plasmazonesctl.
run_ctl() {
    env -u LD_PRELOAD -u PLASMAZONES_SOCKET -u PLASMAZONESD_SOCKET \
        -u PHOSPHOR_PLACEMENT_SOCKET -u PHOSPHOR_SOCKET "$PLASMAZONESCTL_BIN" "$@"
}

# Identity-gated check: only ever signal a plasmazonesd bound to a nested
# dbus-run-session bus under /tmp/dbus-, never the user's real desktop daemon.
is_nested_daemon_pid() {
    local pid="$1"
    case "$pid" in
        ''|*[!0-9]*) return 1 ;;
    esac
    [ -d "/proc/$pid" ] \
        && [ "$(cat "/proc/$pid/comm" 2>/dev/null)" = "plasmazonesd" ] \
        && grep -qszE '^DBUS_SESSION_BUS_ADDRESS=unix:(path|abstract)=/tmp/dbus-' "/proc/$pid/environ" 2>/dev/null
}

is_this_session_daemon_pid() {
    local pid="$1" peer_bus
    is_nested_daemon_pid "$pid" || return 1
    peer_bus=$(tr '\0' '\n' < "/proc/$pid/environ" 2>/dev/null \
        | sed -n 's/^DBUS_SESSION_BUS_ADDRESS=//p' | head -n1) || true
    [ -n "$peer_bus" ] && [ "$peer_bus" = "${DBUS_SESSION_BUS_ADDRESS:-}" ]
}

stop_nested_pid() {
    local pid="$1"
    is_nested_daemon_pid "$pid" || return 0
    kill "$pid" 2>/dev/null || true
    for _ in $(seq 1 25); do
        [ -d "/proc/$pid" ] || return 0
        sleep 0.2
    done
    if is_nested_daemon_pid "$pid"; then
        kill -9 "$pid" 2>/dev/null || true
        for _ in $(seq 1 10); do
            [ -d "/proc/$pid" ] || break
            sleep 0.2
        done
    fi
}

# Hold D-Bus activation off from here until this script's daemon is up.
# Between evicting the incumbent and the new daemon's registration, any effect
# call would activate the session's activation shim, whose daemon can take the
# session first; this one would then exit "Already running" while daemon.pid
# and daemon.log describe it. The shim refuses while this exists.
touch "$NEST/activation-blocked"
trap 'rm -f "$NEST/activation-blocked"' EXIT

OLDPID=""
if [ -f "$NEST/daemon.pid" ]; then
    OLDPID=$(cat "$NEST/daemon.pid" 2>/dev/null || true)
    rm -f "$NEST/daemon.pid"
fi

SESSION_PIDS=()
if [ -n "$OLDPID" ] && is_nested_daemon_pid "$OLDPID"; then
    SESSION_PIDS+=("$OLDPID")
fi
for pid in $(pgrep -x plasmazonesd 2>/dev/null || true); do
    if is_this_session_daemon_pid "$pid" && [ "$pid" != "$OLDPID" ]; then
        SESSION_PIDS+=("$pid")
    fi
done

session_daemons_alive() {
    local p
    for p in "${SESSION_PIDS[@]}"; do
        if is_nested_daemon_pid "$p"; then
            return 0
        fi
    done
    for p in $(pgrep -x plasmazonesd 2>/dev/null || true); do
        if is_this_session_daemon_pid "$p"; then
            return 0
        fi
    done
    return 1
}

# Ask any live daemon in this nested session to quit cleanly over its IPC
# socket first. Gate the wait on a successful quit call so stale sockets fail
# fast, and wait until both sockets and daemon processes finish exiting.
for existing_sock in "$PZ_SOCK" "$ROLE_SOCK"; do
    if [ -S "$existing_sock" ] && run_ctl --socket "$existing_sock" daemon quit >/dev/null 2>&1; then
        for _ in $(seq 1 25); do
            if [ ! -S "$PZ_SOCK" ] && [ ! -S "$ROLE_SOCK" ] && ! session_daemons_alive; then
                break
            fi
            sleep 0.2
        done
        break
    fi
done

# A leftover or wedged daemon from this or an earlier nested run may still be alive.
# For example, its bus may have died or it may have hung before binding IPC.
# Stop it by identity-gated pid.
if [ -n "$OLDPID" ]; then
    stop_nested_pid "$OLDPID"
fi

# Stop any remaining plasmazonesd attached to THIS nested session's bus (for
# example an activation-shim daemon that raced daemon.pid).
for pid in $(pgrep -x plasmazonesd 2>/dev/null || true); do
    if is_this_session_daemon_pid "$pid"; then
        stop_nested_pid "$pid"
    fi
done

# Reap daemons stranded on a DEAD nested bus. run-nested.sh now shadows the
# D-Bus service file so activation starts the build-tree daemon in-session
# rather than the installed one on the host, but a session started before that
# fix — or killed hard enough to orphan its activation — leaves one behind.
# They are invisible to the session check above (their own bus is gone), they
# accumulate across runs, and once several are competing the eviction here
# starts losing the race and a run silently answers with the HOST's screens.
#
# Matched on the bus address in the process environment. The pattern is any
# dbus-run-session bus under /tmp/dbus-, not specifically a pz-nested one, so
# a daemon stranded on some other private bus is fair game too — which is the
# intent, since the kill fires only once that bus socket is already gone and
# the daemon is genuinely orphaned. Narrowing this to pz-nested buses would
# miss exactly the daemons it exists to collect, because a session killed hard
# enough to orphan its activation leaves no pz marker on the bus path. The
# user's real session daemon carries the login bus address and is never
# matched.
for pid in $(pgrep -x plasmazonesd 2>/dev/null || true); do
    peer_bus=$(tr '\0' '\n' < "/proc/$pid/environ" 2>/dev/null \
        | sed -n 's/^DBUS_SESSION_BUS_ADDRESS=//p') || true
    case "$peer_bus" in
        "unix:path=/tmp/dbus-"*)
            # A pz-nested bus socket that no longer exists means the session it
            # belonged to is gone and this daemon is stranded.
            #
            # unix:path= specifically, not any address mentioning /tmp/dbus-:
            # a dbus built for ABSTRACT sockets reads unix:abstract=/tmp/dbus-…,
            # which the strip below cannot turn into a filesystem path, so the
            # -S test would answer false for a perfectly LIVE bus and kill its
            # daemon. An address whose liveness cannot be checked is left alone.
            sock=${peer_bus#unix:path=}
            sock=${sock%%,*}
            [ -S "$sock" ] || kill "$pid" 2>/dev/null || true
            ;;
    esac
done
# Truncated first, then appended to, the way the activation shim writes it. A
# daemon the bus activated just before the block above can still hold this
# file open, and with one writer in append mode and one writing from offset 0
# the second overwrites the head of the first one's log.
: > "$NEST/daemon.log"
# The private environment of the session, as a daemon that the nested bus
# starts gets it (run-nested.sh): the daemon starts the settings app and the
# editor, which must not reach the user's home or terminal. env.sh set the
# session's bus, display and runtime dir above. The bus address and the display
# go with the rest of the session variables, so they are set again.
. "$(dirname "$0")/private-env.sh"
SESSION_BUS="$DBUS_SESSION_BUS_ADDRESS"
SESSION_DISPLAY="$WAYLAND_DISPLAY"
use_private_environment "$NEST/home"
export DBUS_SESSION_BUS_ADDRESS="$SESSION_BUS" WAYLAND_DISPLAY="$SESSION_DISPLAY"
nohup "$PZ_NESTED_REPO/$BUILD/bin/plasmazonesd" >> "$NEST/daemon.log" 2>&1 &
DAEMON_PID=$!
echo "$DAEMON_PID" > "$NEST/daemon.pid"

# "Up" means placement IPC is bound and answers placement.status with running=true.
# Checking the pid alone is not enough. A daemon that failed to initialize or became
# a zombie would still print success while later plasmazonesctl calls fail.
up=""
for _ in $(seq 1 30); do
    if [ -S "$PZ_SOCK" ] \
        && run_ctl --socket "$PZ_SOCK" placement status --field running 2>/dev/null | grep -qx 'true'; then
        up=1
        break
    fi
    kill -0 "$DAEMON_PID" 2>/dev/null || break
    sleep 0.2
done
if [ -n "$up" ]; then
    echo "daemon up (pid $(cat "$NEST/daemon.pid"), socket $PZ_SOCK); screens:"
    # Compact single-line JSON so callers piping `daemon.sh | tail -1` receive
    # the full screens array rather than a trailing closing bracket.
    run_ctl --socket "$PZ_SOCK" screens list --compact || true
else
    echo "daemon FAILED to open placement IPC socket $PZ_SOCK. See $NEST/daemon.log." >&2
    exit 1
fi
