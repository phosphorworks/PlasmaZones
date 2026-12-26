#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# dropproxy_owner.py [--socket PATH] SCREEN JSON — register a placement drop proxy for SCREEN over
# the placement IPC socket, print "registered <screen>" once the call succeeds, then hold the socket
# connection open until killed. The daemon scopes the proxy to this connection, so killing the
# process retires the proxy when the connection closes.
import json
import os
import select
import signal
import socket
import sys


def resolve_socket(explicit):
    if explicit:
        return explicit
    for var in ("PLASMAZONES_SOCKET", "PHOSPHOR_PLACEMENT_SOCKET"):
        val = os.environ.get(var, "").strip()
        if val:
            return val
    runtime = os.environ.get("XDG_RUNTIME_DIR", "").strip()
    display = os.environ.get("WAYLAND_DISPLAY", "").strip()
    if not runtime or not display:
        return ""
    pz_sock = os.path.join(runtime, f"plasmazones-{display}.sock")
    role_sock = os.path.join(runtime, f"phosphor-placement-{display}.sock")
    if os.path.exists(pz_sock):
        return pz_sock
    if os.path.exists(role_sock):
        return role_sock
    return pz_sock


def main():
    args = sys.argv[1:]
    explicit_sock = None
    if len(args) >= 2 and args[0] == "--socket":
        explicit_sock = args[1]
        args = args[2:]
    if len(args) != 2:
        print("usage: dropproxy_owner.py [--socket PATH] SCREEN JSON", file=sys.stderr)
        sys.exit(2)

    screen, proxy_raw = args[0], args[1]
    try:
        proxy_obj = json.loads(proxy_raw)
    except json.JSONDecodeError as exc:
        print(f"invalid proxy JSON: {exc}", file=sys.stderr)
        sys.exit(2)
    if not isinstance(proxy_obj, dict):
        print("proxy JSON must be an object", file=sys.stderr)
        sys.exit(2)

    sock_path = resolve_socket(explicit_sock)
    if not sock_path:
        print("cannot resolve placement IPC socket (XDG_RUNTIME_DIR / WAYLAND_DISPLAY unset)", file=sys.stderr)
        sys.exit(1)

    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
        sock.settimeout(5.0)
        try:
            sock.connect(sock_path)
            req = {
                "id": 1,
                "type": "call",
                "target": "placement",
                "fn": "setDropProxy",
                "args": [screen, proxy_obj],
            }
            sock.sendall((json.dumps(req, separators=(",", ":")) + "\n").encode("utf-8"))

            buf = b""
            while b"\n" not in buf:
                chunk = sock.recv(4096)
                if not chunk:
                    print("socket closed before reply", file=sys.stderr)
                    sys.exit(1)
                buf += chunk
        except OSError as exc:
            print(f"IPC error on {sock_path}: {exc}", file=sys.stderr)
            sys.exit(1)

        line = buf.split(b"\n", 1)[0]
        try:
            reply = json.loads(line.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            print(f"invalid reply: {exc}", file=sys.stderr)
            sys.exit(1)

        if reply.get("type") != "reply":
            print(f"setDropProxy failed: {json.dumps(reply)}", file=sys.stderr)
            sys.exit(1)

        res = reply.get("result")
        reg_screen = res.get("screen", screen) if isinstance(res, dict) else screen
        print("registered", reg_screen, flush=True)

        stop = False

        def handle_signal(_signum, _frame):
            nonlocal stop
            stop = True

        signal.signal(signal.SIGTERM, handle_signal)
        signal.signal(signal.SIGINT, handle_signal)

        sock.settimeout(None)
        while not stop:
            try:
                readable, _, _ = select.select([sock], [], [], 0.5)
            except InterruptedError:
                break
            if readable:
                try:
                    data = sock.recv(4096)
                except OSError:
                    break
                if not data:
                    break


if __name__ == "__main__":
    main()
