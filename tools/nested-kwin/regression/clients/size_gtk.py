#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# size_gtk.py TITLE LOG [W H]: a GTK4 test window (app id org.pz.size) whose caption is TITLE.
# It draws its own size, in logical pixels, with a ruler along the top and bottom edges. It
# appends that size to LOG as "W H" each time it changes. The size is the size of the window's content, which is the
# size of the last configure that the client took. The nested-KWin probes read LOG to see what
# the client got during a resize.
import sys

import gi

gi.require_version("Gtk", "4.0")
from gi.repository import Gio, Gtk  # noqa: E402

TITLE = sys.argv[1] if len(sys.argv) > 1 else "size"
LOG = sys.argv[2] if len(sys.argv) > 2 else ""
WIDTH = int(sys.argv[3]) if len(sys.argv) > 3 else 500
HEIGHT = int(sys.argv[4]) if len(sys.argv) > 4 else 400

last = None


def note_size(width, height):
    global last
    if (width, height) == last:
        return
    last = (width, height)
    if LOG:
        with open(LOG, "a", encoding="utf-8") as f:
            f.write(f"{width} {height}\n")


def draw(area, cr, width, height):
    note_size(width, height)
    cr.set_source_rgb(0.10, 0.12, 0.16)
    cr.paint()
    # A tick every 50 px along the top and bottom edges, a longer one every 100 px.
    cr.set_source_rgb(0.55, 0.75, 1.0)
    cr.set_line_width(2)
    for x in range(0, width + 1, 50):
        tick = 24 if x % 100 == 0 else 12
        cr.move_to(x + 1, 0)
        cr.line_to(x + 1, tick)
        cr.move_to(x + 1, height)
        cr.line_to(x + 1, height - tick)
    cr.stroke()
    # The edges of the content, so a cut-off edge shows.
    cr.set_source_rgb(1.0, 0.55, 0.25)
    cr.set_line_width(6)
    cr.rectangle(3, 3, width - 6, height - 6)
    cr.stroke()
    # The size, centered.
    text = f"{width} x {height}"
    cr.set_source_rgb(1.0, 1.0, 1.0)
    cr.select_font_face("Sans")
    cr.set_font_size(max(18, min(72, width / 8)))
    ext = cr.text_extents(text)
    cr.move_to((width - ext.width) / 2 - ext.x_bearing, (height - ext.height) / 2 - ext.y_bearing)
    cr.show_text(text)


def on_activate(app):
    win = Gtk.ApplicationWindow(application=app, title=TITLE)
    win.set_default_size(WIDTH, HEIGHT)
    area = Gtk.DrawingArea()
    area.set_draw_func(draw)
    area.connect("resize", lambda a, w, h: note_size(w, h))
    win.set_child(area)
    win.present()


app = Gtk.Application(application_id="org.pz.size", flags=Gio.ApplicationFlags.NON_UNIQUE)
app.connect("activate", on_activate)
app.run([])
