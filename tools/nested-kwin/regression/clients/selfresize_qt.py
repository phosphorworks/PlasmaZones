#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# selfresize_qt.py TITLE W H DELAY_MS: a PySide6 test window (app id org.pz.selfresize) that takes
# every size the compositor gives it, except once. DELAY_MS after it shows, it resizes itself to
# W x H with no configure, the way Zen Browser goes back to its saved size after it takes its
# first tile (#1333). With DELAY_MS "usr1", it resizes itself when it gets SIGUSR1 instead, so a probe
# picks the moment. It declares no minimum size. Run it without the nested session's QT_PLUGIN_PATH.
import signal
import sys

from PySide6.QtCore import QTimer
from PySide6.QtGui import QGuiApplication
from PySide6.QtWidgets import QApplication, QWidget

TITLE = sys.argv[1] if len(sys.argv) > 1 else "selfresize"
WIDTH = int(sys.argv[2]) if len(sys.argv) > 2 else 400
HEIGHT = int(sys.argv[3]) if len(sys.argv) > 3 else 300
DELAY = sys.argv[4] if len(sys.argv) > 4 else "2500"

app = QApplication([sys.argv[0]])
QGuiApplication.setDesktopFileName("org.pz.selfresize")
win = QWidget()
win.setWindowTitle(TITLE)
win.resize(WIDTH, HEIGHT)
if DELAY == "usr1":
    signal.signal(signal.SIGUSR1, lambda *_: QTimer.singleShot(0, lambda: win.resize(WIDTH, HEIGHT)))
    # Python runs a signal handler only between bytecodes, so the event loop must give it turns.
    tick = QTimer()
    tick.timeout.connect(lambda: None)
    tick.start(100)
else:
    QTimer.singleShot(int(DELAY), lambda: win.resize(WIDTH, HEIGHT))
win.show()
app.exec()
