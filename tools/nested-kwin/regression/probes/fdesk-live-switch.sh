#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fdesk-live-switch: while a desktop switch transition plays, the pointer and the windows of both
# desktops keep moving on the screen, and nothing jumps or moves on when it ends.
# Runner: 1 output, flags FS. Needs Pillow, dbus-python and (for the control) kwriteconfig6.
# PZ_FDESK_PACK is the pack on the desktop.switch event (default desktop-slide), or none for
# KWin's own Slide (a control). PZ_FDESK_RETARGET=1 adds a second switch during the first one, to
# the desktop PZ_FDESK_RETARGET_DESK (default 3, or 1 for a switch back). PZ_FDESK_SCROLL=1 makes
# desktop 2 scroll, with the strip-jelly pack and the curve spring:12,0.8, and PZ_FDESK_ACTIVATE=1
# then activates another column of the strip during the switch, as a user who starts to work on
# the new desktop before the switch ends.
# Staging: three desktops, the switch duration at its maximum of 2000 ms (for the control, a KWin
#   animation duration factor of 16, and for the scroll rows the spring's settle time of 605 ms).
#   Two counter_gtk.py clients, each 650x700: "out" (green) at (850, 100) on desktop 1 and "in"
#   (blue) at (100, 100) on desktop 2, so that a slide to the left keeps both on the screen for
#   longer. In the scroll rows, the strip of desktop 2 holds in and two more columns (f2, f3).
#   Each client fills its content with a color whose red is its frame count, so a capture shows
#   which of its frames is on the screen. A fakeinput process stays connected while the probe
#   captures, because KWin hides the cursor while it has no pointer device. The probe first reads
#   the cursor sprite over the out client from two captures at rest, with and without the cursor.
#   It then switches from desktop 1 to desktop 2 through KWin's D-Bus. During the switch, it
#   captures the output (ScreenShot2, cursor included) twice at once, then (except in the scroll
#   rows) moves the pointer with fakeinput to four places and captures after each move. With
#   PZ_FDESK_RETARGET=1 it switches again after the second capture and captures once more at
#   once. The captures after that belong to the second switch. With a pack and no second switch,
#   it also captures without a pause from 300 ms before the end of the switch to 1200 ms after
#   it. A desktop that is not current at the end, a pack that did not compile, or (with
#   PZ_FDESK_ACTIVATE=1) an f3 without the focus is a staging failure. The pack rows use the
#   default curve of the desktop.switch event.
# Asserts: in each capture during the switch, at least 80 % of the cursor sprite is where the
#   pointer is. Between two captures, the frame of each client on the screen changed, for "in" and
#   for "out" (where both captures show it), and at least one such pair exists for each client
#   (for "in" only in the scroll rows, where out goes in about 0.25 s). At the end of the switch,
#   out is gone right before it, in is within 32 px of its settled place right before it, and in
#   does not move from 150 ms after it (or, with PZ_FDESK_ACTIVATE=1, from 150 ms after the
#   strip's own scroll can end). After the switch ends, the cursor is still drawn where
#   the pointer is. With PZ_FDESK_RETARGET=1, the capture right after the second switch still
#   shows "out" (the screen continues from where the first switch was, with no jump and no black
#   outgoing side).
# A FAIL means: the switch drew a picture of the desktops that it took once, so the pointer and
#   the clients stood still on the screen until the switch ended and then jumped to the live
#   desktop, or the strip moved on after the switch, or the second switch started again from a
#   new picture.
set -u
NEST="$1"
LOG="$2"
. "$(dirname "$0")/../lib.sh"
kwjs_ok
PACK="${PZ_FDESK_PACK:-desktop-slide}"
RETARGET="${PZ_FDESK_RETARGET:-0}"
RDESK="${PZ_FDESK_RETARGET_DESK:-3}"
SCROLL="${PZ_FDESK_SCROLL:-0}"
ACTIVATE_F3="${PZ_FDESK_ACTIVATE:-0}"
[ -x "$PZR_FAKEINPUT" ] || stage_fail "no fakeinput binary (the probe needs flag F; run.sh builds it)"
python3 -I -c 'import dbus, PIL' 2>/dev/null || stage_fail "the probe needs dbus-python and Pillow"
read -r OX OY OW OH <<< "$(scr "$OUT0")"
echo "output $OUT0 $OX,$OY ${OW}x$OH, pack $PACK, retarget $RETARGET"

newdesk 1 two
newdesk 2 three
D1=$(deskid 1)
D2=$(deskid 2)
D3=$(deskid 3)
[ -n "$D3" ] || stage_fail "the session does not have three desktops ($(deskids | tr '\n' ' '))"

TREE0=$(PZ org.phosphor_works.Placement.Settings.getSetting shaderProfileTree)
case "$TREE0" in "{"*) ;; *) TREE0='{}' ;; esac
on_exit 'gsetting shaderProfileTree "<'\''$TREE0'\''>" >/dev/null'
TREE=$(printf '%s' "$TREE0" | python3 -I -c '
import json, sys
t = json.load(sys.stdin)
o = [e for e in t.get("overrides", []) if e.get("path") not in ("desktop.switch", "scrolling.view")]
if sys.argv[1] != "none":
    o.append({"path": "desktop.switch", "profile": {"effectId": sys.argv[1]}})
if sys.argv[2] == "1":
    o.append({"path": "scrolling.view", "profile": {"effectId": "strip-jelly"}})
t["overrides"] = o
print(json.dumps(t, separators=(",", ":")))' "$PACK" "$SCROLL")
gsetting_ok shaderProfileTree "<'$TREE'>"
# A pack compiles at its first use, which can be a staging switch, and logs a failure only then.
emark
gsetting_ok animationsEnabled "<true>"
if [ "$SCROLL" = 1 ]; then
    # Desktop 2 scrolls, with the strip settings of the report: the strip-jelly pack and a
    # spring of 12/0.80 on the strip view.
    # The global curve reaches the strip view through the motion cascade. The session is new
    # for each row, so the probe does not restore it.
    gsetting_ok animationEasingCurve "<'spring:12,0.8'>"
    assignd "$OUT0" 2 "scrolling:"
fi
gsetting_ok animationDuration "<2000>"
if [ "$PACK" = none ]; then
    # KWin's Slide is a spring that settles in about 0.4 s. A duration factor of 16 makes it
    # play for longer than the captures take.
    kwriteconfig6 --file "$XDG_CONFIG_HOME/kdeglobals" --group KDE --key AnimationDurationFactor 16 --notify \
        || stage_fail "kwriteconfig6 failed (the control needs it)"
    qdbus6 org.kde.KWin /KWin reconfigure >/dev/null 2>&1
fi
sleep 1

# The script that drives and reads the captures. It keeps the captures in memory and reads them
# after the last one, so that the reads do not slow the captures down.
PY="$NEST/fdesk-live.py"
cat > "$PY" <<'PYEOF'
import atexit
import json
import os
import subprocess
import sys
import time

import dbus
from PIL import Image

OUT = os.environ["FDESK_OUTPUT"]
FAKE = os.environ["PZR_FAKEINPUT"]
SPRITE = os.environ["FDESK_SPRITE"]
# A KWin script that activates a window of desktop 2, run during the switch (scroll rows).
ACTIVATE = os.environ.get("FDESK_ACTIVATE", "")
# The capture is the output alone, so its pixel (0, 0) is the output's top left corner.
OX, OY = (int(v) for v in os.environ["FDESK_ORIGIN"].split(","))
bus = dbus.SessionBus()
shot = dbus.Interface(bus.get_object("org.kde.KWin.ScreenShot2", "/org/kde/KWin/ScreenShot2"),
                      "org.kde.KWin.ScreenShot2")
LITTLE = sys.byteorder == "little"
LAYOUTS = {
    4: ("RGB", "BGRX" if LITTLE else "XRGB"),
    5: ("RGBA", "BGRA" if LITTLE else "ARGB"),
    6: ("RGBA", "BGRA" if LITTLE else "ARGB"),
    16: ("RGB", "RGBX"),
    17: ("RGBA", "RGBA"),
    18: ("RGBA", "RGBA"),
}


def grab(cursor):
    r, w = os.pipe()
    opts = dbus.Dictionary({"native-resolution": dbus.Boolean(True),
                            "include-cursor": dbus.Boolean(cursor)}, signature="sv")
    res = shot.CaptureScreen(OUT, opts, dbus.types.UnixFd(w))
    os.close(w)
    data = bytearray()
    while True:
        chunk = os.read(r, 1 << 20)
        if not chunk:
            break
        data += chunk
    os.close(r)
    width, height = int(res["width"]), int(res["height"])
    fmt = res.get("format")
    layout = LAYOUTS[6] if fmt is None else LAYOUTS[int(fmt)]
    stride = int(res.get("stride", width * 4))
    return Image.frombytes(layout[0], (width, height), bytes(data), "raw", layout[1], stride).convert("RGB")


def pointer(x, y):
    subprocess.run([FAKE, "abs", str(x), str(y)], check=True, timeout=10)


def hold_pointer():
    """Keep a fake pointer device for the whole command. The nested session has no other
    pointer device, and KWin hides the cursor while no pointer device is present, so without
    it the cursor goes away each time a pointer() call exits."""
    # fakeinput ends itself after 20 s. Each command of this script takes less than 10 s.
    holder = subprocess.Popen([FAKE, "wait", "19000"])
    atexit.register(holder.terminate)
    time.sleep(0.5)


hold_pointer()


def sprite_match(img, x, y, sprite):
    px = img.load()
    good = 0
    for dx, dy, c in sprite:
        q = px[x - OX + dx, y - OY + dy]
        if sum(abs(q[i] - c[i]) for i in range(3)) < 60:
            good += 1
    return good / len(sprite)


def client_frames(img):
    """The frame of each client on the screen (the mode of its red channel), and its pixel count.
    The clients do not overlap, so a pixel blends one client with the black desktop at most.
    Red over the client's own channel gives its frame back from such a pixel. A pixel that
    mixes the two clients has both channels and counts for neither."""
    px = img.load()
    hist = {"in": {}, "out": {}}
    box = [img.width, -1]
    for y in range(0, img.height, 3):
        for x in range(0, img.width, 3):
            r, g, b = px[x, y]
            # Own channel 128 or more, so that the frame read back is off by 1 at most.
            if g < 12 and b >= 128:
                side, own = "in", b
            elif b < 12 and g >= 128:
                side, own = "out", g
            else:
                continue
            frame = min(255, round(r * 255 / own))
            if side == "in" and own > 200:
                box[0] = min(box[0], x)
                box[1] = max(box[1], x)
            hist[side][frame] = hist[side].get(frame, 0) + 1
    res = {"box": box}
    for side, h in hist.items():
        n = sum(h.values())
        res[side] = (max(h, key=h.get) if n else -1, n)
    return res


cmd = sys.argv[1]
if cmd == "ref":
    x, y = int(sys.argv[2]), int(sys.argv[3])
    pointer(x, y)
    time.sleep(0.5)
    a = grab(True).load()
    b = grab(False).load()
    sprite = []
    for dy in range(-8, 40):
        for dx in range(-8, 40):
            p, q = a[x - OX + dx, y - OY + dy], b[x - OX + dx, y - OY + dy]
            if sum(abs(p[i] - q[i]) for i in range(3)) > 150:
                sprite.append((dx, dy, p))
    with open(SPRITE, "w", encoding="utf-8") as f:
        json.dump(sprite, f)
    print(f"sprite {len(sprite)}")
elif cmd == "switch":
    # switch POINTS RETARGET D2 D3 ENDMS PAUSE: switch to D2, wait PAUSE s, then capture after each pointer move.
    # With ENDMS > 0, also capture without a pause from ENDMS - 300 to ENDMS + 1200 ms.
    points = [tuple(int(v) for v in p.split(",")) for p in sys.argv[2].split()]
    retarget = sys.argv[3] == "1"
    d2, d3 = sys.argv[4], sys.argv[5]
    end_ms = int(sys.argv[6])
    pre_pause = float(sys.argv[7])
    with open(SPRITE, encoding="utf-8") as f:
        sprite = json.load(f)
    vdm = dbus.Interface(bus.get_object("org.kde.KWin", "/VirtualDesktopManager"),
                         "org.freedesktop.DBus.Properties")
    shots = []
    t0 = time.monotonic()
    vdm.Set("org.kde.KWin.VirtualDesktopManager", "current", d2)
    time.sleep(pre_pause)
    for i, (x, y) in enumerate(points):
        # The pointer is at the first point already (the reference), so the first captures
        # come early in the switch. A point that repeats the one before it is not a move.
        if i > 0 and (x, y) != points[i - 1]:
            pointer(x, y)
            time.sleep(0.06)
        else:
            time.sleep(0.1)
        shots.append(("during", x, y, time.monotonic() - t0, grab(True)))
        if ACTIVATE and i == 1:
            # Use the new desktop before the switch ends: the strip scrolls to another column.
            scripting = dbus.Interface(bus.get_object("org.kde.KWin", "/Scripting"),
                                       "org.kde.kwin.Scripting")
            if int(scripting.loadScript(ACTIVATE)) < 0:
                sys.exit("the activation script did not load")
            scripting.start()
            print(f"activated ms={int((time.monotonic() - t0) * 1000)}")
            atexit.register(scripting.unloadScript, ACTIVATE)
        if retarget and i == 1:
            # The capture right before the second switch, then the one right after it.
            vdm.Set("org.kde.KWin.VirtualDesktopManager", "current", d3)
            shots.append(("retarget", x, y, time.monotonic() - t0, grab(True)))
    if end_ms > 0:
        x, y = points[-1]
        time.sleep(max(0.0, (end_ms - 300) / 1000 - (time.monotonic() - t0)))
        while time.monotonic() - t0 < (end_ms + 1200) / 1000:
            shots.append(("end", x, y, time.monotonic() - t0, grab(True)))
            time.sleep(0.03)
    time.sleep(max(0.0, 2.6 - (time.monotonic() - t0)) + (2.0 if retarget else 0.0))
    x, y = points[0]
    pointer(x, y)
    time.sleep(0.3)
    shots.append(("after", x, y, time.monotonic() - t0, grab(True)))
    for kind, x, y, at, img in shots:
        frames = client_frames(img)
        box = frames["box"]
        inbox = "none" if box[1] < 0 else f"{box[0]}-{box[1]}"
        print(f"{kind} ms={int(at * 1000)} pointer={x},{y} cursor={sprite_match(img, x, y, sprite):.2f} "
              f"in={frames['in'][0]}/{frames['in'][1]} out={frames['out'][0]}/{frames['out'][1]} "
              f"inbox={inbox}")
PYEOF
pyrun() {
    FDESK_ACTIVATE="$ACTIVATE" FDESK_OUTPUT="$OUT0" FDESK_ORIGIN="$OX,$OY" FDESK_SPRITE="$NEST/fdesk-sprite.json" PZR_FAKEINPUT="$PZR_FAKEINPUT" \
        WAYLAND_DISPLAY="$WAYLAND_DISPLAY" python3 -I "$PY" "$@"
}

client counter_gtk.py out 255 0 650 700
todesk out 1
desk 2
client counter_gtk.py in 0 255 650 700
todesk in 2
ACTIVATE=""
if [ "$SCROLL" = 1 ]; then
    # Two more columns, so that the strip is wider than the output. The strip then shows in, and
    # the switch activates f3, which the strip scrolls to.
    open f2 900 700
    open f3 900 700
    js 'for (const w of workspace.windowList()) if (w.caption === "in") workspace.activeWindow = w;'
    sleep 1.5
    ids
    echo "strip $(striporder "$OUT0"); in $(geo in); f3 $(geo f3)"
    [ "$(instrip in)" = yes ] && [ "$(instrip f3)" = yes ] || stage_fail "the strip on desktop 2 did not take in and f3"
    [ "$ACTIVATE_F3" = 1 ] && ACTIVATE="$NEST/fdesk-activate.js"
    printf '%s\n' 'for (const w of workspace.windowList()) if (w.caption === "f3") workspace.activeWindow = w;' > "$NEST/fdesk-activate.js"
fi
# In the strip, the strip places in.
[ "$SCROLL" = 1 ] || moveto in $((OX + 100)) $((OY + 100))
desk 1
moveto out $((OX + 850)) $((OY + 100))
sleep 2
echo "out: $(geo out)"
echo "in: $(geo in)"
case "$(geo out)" in *"d=[1]"*) ;; *) stage_fail "out is not on desktop 1 ($(geo out))" ;; esac
case "$(geo in)" in *"d=[2]"*) ;; *) stage_fail "in is not on desktop 2 ($(geo in))" ;; esac
case "$(curdesk)" in "1 of 3") ;; *) stage_fail "desktop 1 is not current ($(curdesk))" ;; esac

# The cursor sprite, read at rest over the out client, where the first capture of the switch is.
# The pointer is over a client in most captures, and the client sets the cursor shape there. The
# client is stopped for the two captures, so that its color is the same in both.
cstop out
REF=$(pyrun ref $((OX + 1300)) $((OY + 740)))
ccont "$CPID"
[ -n "$REF" ] || stage_fail "the reference captures failed"
echo "$REF"
[ "${REF#sprite }" -ge 40 ] 2>/dev/null || stage_fail "no cursor sprite in the reference captures ($REF)"

POINTS="$((OX + 1300)),$((OY + 740)) $((OX + 1300)),$((OY + 740)) $((OX + 300)),$((OY + 300)) $((OX + 700)),$((OY + 500)) $((OX + 1100)),$((OY + 300)) $((OX + 500)),$((OY + 600))"
RD=$(deskid "$RDESK")
ENDMS=0
[ "$RETARGET" = 0 ] && [ "$PACK" != none ] && ENDMS=2000
NDURING=6
PAUSE=0.15
if [ "$SCROLL" = 1 ]; then
    # The spring of 12/0.80 ends the switch after about 0.6 s, so the probe does not move the
    # pointer: it captures twice at once, then without a pause around the end of the switch.
    POINTS="$((OX + 1300)),$((OY + 740)) $((OX + 1300)),$((OY + 740))"
    NDURING=2
    PAUSE=0.05
    # The switch lasts the spring's settle time: (5.298 + 0.511) / (0.80 * 12) s.
    ENDMS=605
fi
RES=$(pyrun switch "$POINTS" "$RETARGET" "$D2" "$RD" "$ENDMS" "$PAUSE") || stage_fail "the captures during the switch failed"
echo "$RES"
WANT="2 of 3"
[ "$RETARGET" = 1 ] && WANT="$RDESK of 3"
case "$(curdesk)" in "$WANT") ;; *) stage_fail "desktop ${WANT%% *} is not current after the switch ($(curdesk))" ;; esac
if [ -n "$ACTIVATE" ]; then
    [ "$(activecap)" = f3 ] || stage_fail "f3 did not get the focus during the switch ($(activecap))"
fi
if [ "$PACK" != none ]; then
    BAD=$(elog 'Unknown desktop transition effect id|Failed to (open|expand|compile) desktop|Desktop shader file is empty')
    [ -z "$BAD" ] || stage_fail "the pack $PACK did not run: $BAD"
fi

# field LINE NAME -> the value of NAME= in LINE
field() { echo "$1" | grep -o "$2=[^ ]*" | cut -d= -f2; }
DURING=$(echo "$RES" | grep -c '^during ')
[ "$DURING" = "$NDURING" ] || stage_fail "the probe read $DURING captures during the switch, not $NDURING"
FIRST=$(echo "$RES" | grep '^during ' | head -1)
[ "$(field "$FIRST" out | cut -d/ -f2)" -gt 50 ] \
    || stage_fail "the first capture does not show desktop 1, so no transition played ($FIRST)"

PREV=""
n=0
NIN=0
NOUT=0
while read -r line; do
    n=$((n + 1))
    cur=$(field "$line" cursor)
    check "capture $n during the switch: the cursor is at the pointer (hundredths of the sprite)" \
        "${cur/./}" -ge 80
    if [ -n "$PREV" ]; then
        for side in in out; do
            a=$(field "$PREV" "$side")
            b=$(field "$line" "$side")
            if [ "${a#*/}" -gt 50 ] && [ "${b#*/}" -gt 50 ]; then
                # Frames apart, modulo 256. A blend rounds the frame by 1 at most, and about 6
                # frames (the first two captures) or 15 frames pass between two captures.
                d=$(((${b%/*} - ${a%/*} + 256) % 256))
                [ "$d" -gt 128 ] && d=$((256 - d))
                check "capture $n: the frame of $side on the screen changed since the capture before (${a%/*} -> ${b%/*})" \
                    "$d" -ge 4
                if [ "$side" = in ]; then NIN=$((NIN + 1)); else NOUT=$((NOUT + 1)); fi
            fi
        done
    fi
    PREV="$line"
done <<< "$(echo "$RES" | grep '^during ')"
check "two captures in a row show the in client during the switch" "$NIN" -ge 1
# With the spring of the scroll rows, the switch hides out after about 0.25 s, before the
# second capture.
[ "$SCROLL" = 1 ] || check "two captures in a row show the out client during the switch" "$NOUT" -ge 1

if [ "$ENDMS" -gt 0 ]; then
    # The end of the switch, from the captures that the probe takes without a pause around it.
    # box LINE -> the left edge of in, or nothing when the line does not show in
    box() { case "$1" in *" inbox=none"*) ;; *) field "$1" inbox | cut -d- -f1 ;; esac; }
    ENDS=$(echo "$RES" | grep '^end ')
    FINAL=$(echo "$ENDS" | tail -1)
    PRE=$(echo "$ENDS" | awk -v t=$((ENDMS - 50)) '{ split($2, m, "="); if (m[2] <= t) l = $0 } END { print l }')
    [ -n "$PRE" ] || stage_fail "no capture came before the end of the switch"
    echo "before the end: $PRE"
    echo "settled: $FINAL"
    check "right before the end of the switch, out is gone from the screen ($(field "$PRE" out))" \
        "$(field "$PRE" out | cut -d/ -f2)" -le 50
    if [ -n "$(box "$FINAL")" ]; then
        a=$(box "$PRE")
        b=$(box "$FINAL")
        d=$((${a:-9999} - b))
        check "right before the end of the switch, in is within 32 px of where it settles (left edge ${a:-none} -> $b)" \
            "${d#-}" -le 32
    fi
    # A column activated during the switch scrolls the strip for up to the spring's settle time
    # after the activation, which can end after the switch.
    STILL=$ENDMS
    ACT=$(echo "$RES" | grep '^activated ' | grep -o '[0-9]*')
    [ -n "$ACT" ] && [ $((ACT + 605)) -gt "$STILL" ] && STILL=$((ACT + 605))
    MOVED=$(echo "$ENDS" | awk -v t=$((STILL + 150)) -v f="$(field "$FINAL" inbox)" \
        '{ split($2, m, "="); split($0, b, "inbox="); if (m[2] >= t && b[2] != f) n++ } END { print n + 0 }')
    check "from $((STILL + 150)) ms, in does not move any more (captures off its settled place)" "$MOVED" -eq 0
fi

if [ "$RETARGET" = 1 ]; then
    BEFORE=$(echo "$RES" | grep '^during ' | sed -n 2p)
    AFTER2=$(echo "$RES" | grep '^retarget ')
    nb=$(field "$BEFORE" out | cut -d/ -f2)
    na=$(field "$AFTER2" out | cut -d/ -f2)
    echo "out pixels right before the second switch $nb, right after it $na"
    [ "$nb" -gt 200 ] || stage_fail "desktop 1 was not on the screen before the second switch ($BEFORE)"
    check "right after the second switch, out is still on the screen ($na of $nb pixels)" \
        "$(yesno "[ $((na * 10)) -ge $((nb * 3)) ]")" = yes
fi

LAST=$(echo "$RES" | grep '^after ')
cur=$(field "$LAST" cursor)
check "after the switch: the cursor is at the pointer (hundredths of the sprite)" "${cur/./}" -ge 80
finish
