#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# f110-vertical-move-direction: a keyboard move between two stacked zones animates in the
#   direction of the move (PlasmaZones#110). Runner: 1 output, flags NS.
# Staging: inner and outer gap 0, Snap Assist off, animation duration 1500 ms, Rows (2) on
#   Virtual-0. p1 snapped into the bottom zone. The probe captures the output with ScreenShot2
#   as fast as it can while move_window_up runs, then again while move_window_down runs, and
#   reads the top edge of the bright window on each frame.
# Asserts: during the move up the top edge goes up and never below the bottom zone's top
#   edge, and at least one frame shows the window between the zones. The move down is the
#   mirror. Both moves land p1 in the zone that they name.
# A FAIL means: the window-morph leg drew its screen positions mirrored about the output's
#   horizontal center, so a move up animated down and the window jumped into place at the end.
#   That is the texcoord orientation define not matching the running KWin (offscreenorientation.h).
#   This is a regression row: on a KWin whose orientation matches the build value, the build
#   without the run-time decision passes too.
# PZR_F110_FRAMES=DIR keeps the captured frames there, for a recording.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
need_outputs 1
read -r V0X V0Y V0W V0H <<< "$(scr Virtual-0)"
ROWS2="{c6619bf8-7ed7-4bdc-865d-36028fcb7462}"
TOPZONE="{a17d6c7f-911a-4966-8043-6398cacbf763}"
BOTTOMZONE="{ca152543-1095-4d06-9a9d-7be527c8ed2f}"
gsetting innerGap "<0>" >/dev/null
gsetting outerGap "<0>" >/dev/null
setting snapAssistEnabled false
gsetting_ok animationDuration "<1500>"
assign Virtual-0 "$ROWS2"
sleep 2
FRAMES="${PZR_F110_FRAMES:-$NEST/f110-frames}"
mkdir -p "$FRAMES"
open p1 400 300
ids
P1=$(uuid p1)
[ -n "$P1" ] || stage_fail "p1 never mapped"
ID="org.pz.plain|$P1"
PZ org.phosphor_works.Placement.Snap.moveWindowToZone "$ID" "$BOTTOMZONE" >/dev/null
sleep 2.5
[ "$(zoneof "$ID")" = "$BOTTOMZONE" ] || stage_fail "p1 did not snap into the bottom zone ($(geo p1))"
echo "p1 in the bottom zone: $(geo p1)"

# grab NAME SECONDS: capture Virtual-0 into $FRAMES/NAME-NNN.png for SECONDS, and print the top
# edge (logical px) of the bright window on each frame, one line per frame: "index ms top".
grab() {
    python3 -I - "$FRAMES" "$1" "$2" "$V0H" <<'EOF'
import os, sys, time
import dbus
from PIL import Image

out, name, seconds, logical_h = sys.argv[1], sys.argv[2], float(sys.argv[3]), int(sys.argv[4])
bus = dbus.SessionBus()
iface = dbus.Interface(bus.get_object("org.kde.KWin.ScreenShot2", "/org/kde/KWin/ScreenShot2"),
                       "org.kde.KWin.ScreenShot2")
layouts = {4: ("RGB", "BGRX"), 5: ("RGBA", "BGRA"), 6: ("RGBA", "BGRA"),
           16: ("RGB", "RGBX"), 17: ("RGBA", "RGBA"), 18: ("RGBA", "RGBA")}
start = time.monotonic()
i = 0
while time.monotonic() - start < seconds:
    r, w = os.pipe()
    res = iface.CaptureScreen("Virtual-0", dbus.Dictionary({"native-resolution": True}, signature="sv"),
                              dbus.types.UnixFd(w))
    os.close(w)
    data = bytearray()
    while True:
        chunk = os.read(r, 1 << 20)
        if not chunk:
            break
        data += chunk
    os.close(r)
    width, height = int(res["width"]), int(res["height"])
    mode, raw = layouts[int(res.get("format", 6))]
    img = Image.frombytes(mode, (width, height), bytes(data), "raw", raw,
                          int(res.get("stride", width * 4))).convert("L")
    ms = int((time.monotonic() - start) * 1000)
    img.convert("RGB").save(os.path.join(out, f"{name}-{i:03d}.png"))
    # The top edge: the first row whose middle half is mostly bright. The nested output has no
    # wallpaper, so the window is the only bright area.
    px = img.load()
    top = -1
    for y in range(height):
        bright = sum(1 for x in range(width // 4, 3 * width // 4, 4) if px[x, y] > 128)
        if bright * 4 > (width // 2) * 0.6:
            top = y
            break
    print(i, ms, -1 if top < 0 else round(top * logical_h / height))
    i += 1
EOF
}

# judge DIRECTION LINES: the verdict on the top edges of one move. up: from the bottom zone's
# top edge (half the output) to 0. down: the reverse.
judge() {
    awk -v dir="$1" -v half="$((V0H / 2))" -v tol=12 '
        $3 >= 0 { n++; t[n] = $3 }
        END {
            bad = 0; mid = 0; prev = (dir == "up") ? half : 0
            for (i = 1; i <= n; i++) {
                if (t[i] > half + tol) bad++
                if (t[i] > tol && t[i] < half - tol) mid++
                if (dir == "up" && t[i] > prev + tol) bad++
                if (dir == "down" && t[i] < prev - tol) bad++
                prev = t[i]
            }
            print (bad == 0 && mid > 0) ? "ok" : "bad", "frames=" n, "between=" mid, "wrong=" bad
        }' <<< "$2"
}

echo "== move_window_up"
activate p1
sleep 0.5
grab up 2.4 > "$NEST/f110-up.txt" &
GRAB=$!
sleep 0.3
shortcut move_window_up
wait "$GRAB"
sed 's/^/    /' "$NEST/f110-up.txt"
check "move_window_up lands p1 in the top zone" "$(zoneof "$ID")" = "$TOPZONE"
check "the move up animates up ($(judge up "$(cat "$NEST/f110-up.txt")"))" \
    "$(judge up "$(cat "$NEST/f110-up.txt")" | cut -d' ' -f1)" = ok

echo "== move_window_down"
sleep 0.5
grab down 2.4 > "$NEST/f110-down.txt" &
GRAB=$!
sleep 0.3
shortcut move_window_down
wait "$GRAB"
sed 's/^/    /' "$NEST/f110-down.txt"
check "move_window_down lands p1 in the bottom zone" "$(zoneof "$ID")" = "$BOTTOMZONE"
check "the move down animates down ($(judge down "$(cat "$NEST/f110-down.txt")"))" \
    "$(judge down "$(cat "$NEST/f110-down.txt")" | cut -d' ' -f1)" = ok
finish
