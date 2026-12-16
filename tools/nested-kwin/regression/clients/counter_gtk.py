#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# counter_gtk.py TITLE G B [W H]: a GTK4 test window (app id org.pz.counter) whose caption is
# TITLE. It counts the frames that its frame clock gives it and fills its content with one color
# for each frame: red is the frame count modulo 256, green is G and blue is B (0 to 255). A
# capture of the output thus shows which frame of the client is on the screen, and G and B tell
# two clients apart. The client draws a frame only when the compositor asks for one, as a real
# client does.
import sys

import gi

gi.require_version("Gtk", "4.0")
from gi.repository import Gio, Gtk  # noqa: E402

try:
    TITLE = sys.argv[1] if len(sys.argv) > 1 else "counter"
    GREEN = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    BLUE = int(sys.argv[3]) if len(sys.argv) > 3 else 255
    WIDTH = int(sys.argv[4]) if len(sys.argv) > 4 else 500
    HEIGHT = int(sys.argv[5]) if len(sys.argv) > 5 else 400
except ValueError:
    sys.exit("usage: counter_gtk.py TITLE G B [W H], with integers for G, B, W and H")
if not (0 <= GREEN <= 255 and 0 <= BLUE <= 255):
    sys.exit("counter_gtk.py: G and B are from 0 to 255")

frames = 0


def draw(area, cr, width, height):
    cr.set_source_rgb((frames % 256) / 255.0, GREEN / 255.0, BLUE / 255.0)
    cr.paint()


def tick(area, clock):
    global frames
    frames += 1
    area.queue_draw()
    return True


def on_activate(app):
    win = Gtk.ApplicationWindow(application=app, title=TITLE)
    win.set_default_size(WIDTH, HEIGHT)
    area = Gtk.DrawingArea()
    area.set_draw_func(draw)
    area.add_tick_callback(tick)
    win.set_child(area)
    win.present()


app = Gtk.Application(application_id="org.pz.counter", flags=Gio.ApplicationFlags.NON_UNIQUE)
app.connect("activate", on_activate)
app.run([])
