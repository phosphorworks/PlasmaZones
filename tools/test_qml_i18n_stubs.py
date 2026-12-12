#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of tools/qml-i18n-stubs.py: the C++ stub of each i18n call of a QML file."""
import os
import subprocess
import sys
import tempfile
import unittest

TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "qml-i18n-stubs.py")

QML = """import QtQuick
QtObject {
    property string a: i18n("Plain")
    property string b: i18nc("@title", "Titled")
    property string c: i18np("One window", "%1 windows", 3)
    property string d: i18ncp("@info", "One zone", "%1 zones", 2)
}
"""


def run_tool(directory, *extra):
    source = os.path.join(directory, "src")
    out = os.path.join(directory, "out")
    os.makedirs(source)
    qml = os.path.join(source, "Page.qml")
    with open(qml, "w", encoding="utf-8") as f:
        f.write(QML)
    result = subprocess.run([sys.executable, "-I", TOOL, "--source-root", source, "--out-dir", out, *extra, qml],
                            capture_output=True, text=True, timeout=60)
    stub = os.path.join(out, "Page.qml.cpp")
    text = ""
    if os.path.exists(stub):
        with open(stub, encoding="utf-8") as f:
            text = f.read()
    return result, text


class StubTest(unittest.TestCase):
    def test_default_context_uses_phosphor_i18n(self):
        with tempfile.TemporaryDirectory() as d:
            result, text = run_tool(d)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn('#include "phosphor_i18n.h"', text)
            self.assertIn('PhosphorI18n::tr("Plain");', text)
            self.assertNotIn("QCoreApplication::translate", text)

    def test_context_renders_each_variant(self):
        with tempfile.TemporaryDirectory() as d:
            result, text = run_tool(d, "--context", "PhosphorPlacementSettings")
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("#include <QCoreApplication>", text)
            self.assertIn('QCoreApplication::translate("PhosphorPlacementSettings", "Plain", nullptr);', text)
            self.assertIn('QCoreApplication::translate("PhosphorPlacementSettings", "Titled", "@title");', text)
            self.assertIn('QCoreApplication::translate("PhosphorPlacementSettings", "One window", nullptr, 2);', text)
            self.assertIn('QCoreApplication::translate("PhosphorPlacementSettings", "One zone", "@info", 2);', text)
            self.assertNotIn("PhosphorI18n", text)

    def test_context_that_is_no_identifier_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            result, _ = run_tool(d, "--context", 'Bad"Context')
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("--context", result.stderr)


if __name__ == "__main__":
    unittest.main()
