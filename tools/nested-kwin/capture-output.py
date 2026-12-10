#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
"""Capture ONE output of the nested session as a PNG via ScreenShot2.

Usage: capture-output.py <OutputName> <out.png>   (source env.sh first)

Dependencies: python-dbus (dbus-python) and Pillow.

CaptureScreen includes compositor effects on KWin 6.7 (verified with a
shader-only border). CaptureWindow uses a different, direct item-rendering
path. Keep using dump-windows.sh for committed geometry; screenshot pixels
can include effect transforms."""
import os
import sys

import dbus
from PIL import Image

if len(sys.argv) != 3:
    sys.exit(__doc__)
name, out = sys.argv[1], sys.argv[2]

# Guard against silently capturing the HOST session: env.sh pins the nested
# bus address, and running without it would connect to the host bus, where
# ScreenShot2 also exists and answers with a plausible but meaningless PNG.
# PZ_NESTED_DIR is required, not merely preferred: it is how the bus address is
# checked, and a shell carrying only some of env.sh's variables (PZ_NESTED_REPO
# without PZ_NESTED_DIR) would otherwise skip the check entirely.
nest = os.environ.get("PZ_NESTED_DIR")
if not nest:
    sys.exit("source the nested session's env.sh first (PZ_NESTED_DIR is unset)")
try:
    with open(os.path.join(nest, "env.sh"), encoding="utf-8") as f:
        env_sh = f.read()
except OSError:
    sys.exit(f"cannot read {nest}/env.sh; is the nested session up?")
addr = os.environ.get("DBUS_SESSION_BUS_ADDRESS", "")
if not addr or f"'{addr}'" not in env_sh:
    sys.exit(
        "DBUS_SESSION_BUS_ADDRESS does not match the nested session's "
        f"env.sh; source {nest}/env.sh first or the capture hits the HOST"
    )

bus = dbus.SessionBus()
ss = bus.get_object("org.kde.KWin.ScreenShot2", "/org/kde/KWin/ScreenShot2")
iface = dbus.Interface(ss, "org.kde.KWin.ScreenShot2")
r, w = os.pipe()
opts = dbus.Dictionary({"native-resolution": dbus.Boolean(True)}, signature="sv")
res = iface.CaptureScreen(name, opts, dbus.types.UnixFd(w))
os.close(w)
width, height = int(res["width"]), int(res["height"])
fmt = res.get("format")
stride = int(res.get("stride", width * 4))
# QImage format -> (Pillow mode, Pillow raw byte order). The formats KWin
# returns changed between releases: 6.7 reads the frame back as
# Format_ARGB32_Premultiplied, 6.8 as Format_RGBX8888 for a screen or area
# and Format_RGBA8888_Premultiplied for a window. The ARGB32 family is a
# native-endian 32-bit word, so its byte order follows the host (BGRA in
# memory on little-endian). The 8888 family is a fixed byte order, R first,
# on every host. Premultiplied alpha needs no undoing: the PNG is written
# without alpha, and a premultiplied pixel's color over an opaque output is
# the color itself.
LITTLE = sys.byteorder == "little"
LAYOUTS = {
    4: ("RGB", "BGRX" if LITTLE else "XRGB"),  # Format_RGB32
    5: ("RGBA", "BGRA" if LITTLE else "ARGB"),  # Format_ARGB32
    6: ("RGBA", "BGRA" if LITTLE else "ARGB"),  # Format_ARGB32_Premultiplied
    16: ("RGB", "RGBX"),  # Format_RGBX8888
    17: ("RGBA", "RGBA"),  # Format_RGBA8888
    18: ("RGBA", "RGBA"),  # Format_RGBA8888_Premultiplied
}
# An ABSENT key is tolerated (older replies predate it, and those were
# ARGB32). Anything else, including an explicit Format_Invalid (0) or a
# 10-bit or 16-bit-per-channel layout, would decode into a color-swapped or
# sheared image, so bail loudly instead.
layout = LAYOUTS[6] if fmt is None else LAYOUTS.get(int(fmt))
if layout is None:
    sys.exit(
        f"unsupported image format {int(fmt)} from ScreenShot2 (expected one of the 32-bit "
        f"QImage formats {sorted(LAYOUTS)})"
    )
# A bytearray grows in place; appending to bytes copies the whole buffer on
# every pipe read, which is quadratic in the image size.
data = bytearray()
while True:
    chunk = os.read(r, 1 << 20)
    if not chunk:
        break
    data += chunk
os.close(r)
if len(data) < stride * height:
    sys.exit(f"short read from ScreenShot2: {len(data)} bytes for {height} rows of {stride}")
img = Image.frombytes(layout[0], (width, height), bytes(data), "raw", layout[1], stride)
# PNG explicitly, as the usage says: inferring the format from the extension
# fails only after the capture, on any name without ".png".
img.convert("RGB").save(out, format="PNG")
# With native-resolution the image is in DEVICE pixels; at a fractional output
# scale it does not match dump-windows.sh's logical geometry without the scale.
scale = res.get("scale")
print(f"saved {out} {width}x{height} device px" + (f" at scale {float(scale)}" if scale is not None else ""))
