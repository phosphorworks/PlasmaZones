# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Sourced, never run: the private environment of a nested session, in one place
# for run-nested.sh, which gives it to the session bus and so to every service
# that the bus starts, and for daemon.sh, which gives it to the daemon that it
# starts. Two copies of the list drift.

# drop_home_dirs LIST: the colon-separated LIST without the entries in the
# user's home (a flatpak export, ~/.config/kdedefaults, a Nix profile),
# compared on canonical paths. Call it while HOME is still the user's.
drop_home_dirs() {
    local home kept="" dir real dirs
    home=$(realpath -m -- "${HOME:-/nonexistent}")
    IFS=: read -r -a dirs <<< "$1"
    for dir in "${dirs[@]}"; do
        [ -n "$dir" ] || continue
        real=$(realpath -m -- "$dir")
        case "$real/" in
            "$home"/*) continue ;;
        esac
        kept="${kept:+$kept:}$dir"
    done
    printf '%s' "$kept"
}

# use_private_environment HOME_DIR: HOME is HOME_DIR, and no variable names the
# host display, session bus, terminal, editor or agents. XDG_RUNTIME_DIR and
# the XDG homes are the caller's to set. PATH stays: the build tree and the
# tools of the session are on it.
use_private_environment() {
    local name
    export HOME="$1"
    unset WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY XAUTHORITY ICEAUTHORITY SESSION_MANAGER NOTIFY_SOCKET \
        DBUS_SESSION_BUS_ADDRESS DBUS_SYSTEM_BUS_ADDRESS DBUS_STARTER_ADDRESS DBUS_STARTER_BUS_TYPE \
        AT_SPI_BUS_ADDRESS SSH_AUTH_SOCK SSH_AGENT_PID GPG_AGENT_INFO GNUPGHOME TMUX TMUX_PANE NVIM \
        PULSE_SERVER PIPEWIRE_REMOTE PIPEWIRE_RUNTIME_DIR
    # The variables of a terminal pane or an editor: they name its control
    # socket, its session and its agents.
    while IFS= read -r name; do
        case "$name" in
            AFTERGLOW_* | KITTY_* | KONSOLE_* | WEZTERM_* | ALACRITTY_* | VSCODE_*) unset "$name" ;;
        esac
    done < <(compgen -e)
}
