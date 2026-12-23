#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of tools/ts-update.py: only real message changes reach a catalog."""
import os
import subprocess
import sys
import tempfile
import unittest

TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ts-update.py")

HEAD = '<?xml version="1.0" encoding="utf-8"?>\n<!DOCTYPE TS>\n<TS version="2.1" language="de">\n'

COMMITTED = HEAD + """<context>
    <name>plasmazones</name>
    <message>
        <location filename="../../../settings/qml/Old.qml.cpp" line="3"/>
        <source>Kept</source>
        <extracomment>old note</extracomment>
        <translation>Behalten</translation>
    </message>
    <message>
        <location filename="../../../settings/qml/Old.qml.cpp" line="9"/>
        <source>Gone</source>
        <translation>Weg</translation>
    </message>
</context>
<context>
    <name>Empty</name>
    <message>
        <location filename="../../../x.cpp" line="1"/>
        <source>Only</source>
        <translation>Nur</translation>
    </message>
</context>
</TS>
"""


def work_copy(engine, build):
    return HEAD + """<context>
    <name>plasmazones</name>
    <message>
        <location filename="%(engine)s/libs/a.cpp" line="77"/>
        <source>Kept</source>
        <extracomment>new note</extracomment>
        <translation>Behalten</translation>
    </message>
    <message>
        <location filename="%(engine)s/libs/runtime/b.cpp" line="5"/>
        <location filename="%(build)s/settings/strings.cpp" line="6"/>
        <source>Added</source>
        <translation type="unfinished"></translation>
    </message>
</context>
<context>
    <name>NewContext</name>
    <message>
        <location filename="%(build)s/gen.cpp" line="2"/>
        <source>Fresh</source>
        <translation type="unfinished"></translation>
    </message>
</context>
</TS>
""" % {"engine": engine, "build": build}


class TsUpdateTest(unittest.TestCase):
    def test_merge_keeps_locations_and_adds_only_real_changes(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = os.path.join(tmp, "src")
            catalogs = os.path.join(source, "plasmazones", "data", "translations")
            engine = os.path.join(tmp, "cache", "engine")
            build = os.path.join(tmp, "elsewhere", "build-x")
            work = os.path.join(build, "ts-work")
            for d in (catalogs, engine, work):
                os.makedirs(d)
            catalog = os.path.join(catalogs, "plasmazones_de.ts")
            with open(catalog, "w", encoding="utf-8") as f:
                f.write(COMMITTED)

            subprocess.run([sys.executable, TOOL, "prepare", "--work-dir", work, catalog], check=True)
            self.assertTrue(os.path.exists(os.path.join(work, "plasmazones_de.ts")))
            # What lupdate would write into the work copy: paths relative to it.
            with open(os.path.join(work, "plasmazones_de.ts"), "w", encoding="utf-8") as f:
                f.write(work_copy(os.path.relpath(engine, work), os.path.relpath(build, work)))
            subprocess.run(
                [sys.executable, TOOL, "merge", "--work-dir", work, "--source-dir", source, "--build-dir", build,
                 "--root", "phosphor-engine-libs=" + engine, catalog],
                check=True, stdout=subprocess.DEVNULL)
            with open(catalog, encoding="utf-8") as f:
                merged = f.read()

        # A kept message keeps its committed location and takes the new note.
        self.assertIn('<location filename="../../../settings/qml/Old.qml.cpp" line="3"/>', merged)
        self.assertIn("<extracomment>new note</extracomment>", merged)
        self.assertNotIn("old note", merged)
        self.assertNotIn("a.cpp", merged)
        # A dropped message goes, and its context when nothing is left.
        self.assertNotIn("<source>Gone</source>", merged)
        self.assertNotIn("<name>Empty</name>", merged)
        # Added messages get fixed locations: a root by name, the build
        # directory as if it were <source>/build.
        self.assertIn('<location filename="phosphor-engine-libs/libs/runtime/b.cpp" line="5"/>', merged)
        self.assertIn('<location filename="../../../build/settings/strings.cpp" line="6"/>', merged)
        self.assertIn("<name>NewContext</name>", merged)
        self.assertIn('<location filename="../../../build/gen.cpp" line="2"/>', merged)
        self.assertTrue(merged.startswith(HEAD))
        self.assertTrue(merged.endswith("</TS>\n"))

    def test_merge_of_an_unchanged_catalog_changes_nothing(self):
        with tempfile.TemporaryDirectory() as tmp:
            catalogs = os.path.join(tmp, "src", "t")
            work = os.path.join(tmp, "build", "ts-work")
            os.makedirs(catalogs)
            catalog = os.path.join(catalogs, "c_de.ts")
            with open(catalog, "w", encoding="utf-8") as f:
                f.write(COMMITTED)
            subprocess.run([sys.executable, TOOL, "prepare", "--work-dir", work, catalog], check=True)
            # lupdate moved every location, and changed nothing else.
            with open(os.path.join(work, "c_de.ts"), "w", encoding="utf-8") as f:
                f.write(COMMITTED.replace("../../../", "../../../../moved/"))
            subprocess.run(
                [sys.executable, TOOL, "merge", "--work-dir", work, "--source-dir", os.path.join(tmp, "src"),
                 "--build-dir", os.path.join(tmp, "build"), catalog],
                check=True, stdout=subprocess.DEVNULL)
            with open(catalog, encoding="utf-8") as f:
                self.assertEqual(f.read(), COMMITTED)

    def test_moved_string_keeps_its_finished_translation(self):
        old_a = HEAD + """<context>
    <name>Old</name>
    <message>
        <location filename="a.cpp" line="1"/>
        <source>Moved</source>
        <translation>Verschoben</translation>
    </message>
</context>
</TS>
"""
        old_b = HEAD + """<context>
    <name>New</name>
    <message>
        <location filename="b.cpp" line="1"/>
        <source>Stays</source>
        <translation>Bleibt</translation>
    </message>
</context>
</TS>
"""
        new_a = HEAD + "</TS>\n"
        # lupdate copied the old text as unfinished into the other catalog.
        new_b = old_b.replace("</context>", """    <message>
        <location filename="b.cpp" line="9"/>
        <source>Moved</source>
        <translation type="unfinished">Verschoben</translation>
    </message>
</context>""")
        with tempfile.TemporaryDirectory() as tmp:
            catalogs = os.path.join(tmp, "src", "t")
            work = os.path.join(tmp, "build", "ts-work")
            os.makedirs(catalogs)
            os.makedirs(work)
            paths = []
            for name, committed, updated in (("a_de.ts", old_a, new_a), ("b_de.ts", old_b, new_b)):
                path = os.path.join(catalogs, name)
                with open(path, "w", encoding="utf-8") as f:
                    f.write(committed)
                with open(os.path.join(work, name), "w", encoding="utf-8") as f:
                    f.write(updated)
                paths.append(path)
            subprocess.run(
                [sys.executable, TOOL, "merge", "--work-dir", work, "--source-dir", os.path.join(tmp, "src"),
                 "--build-dir", os.path.join(tmp, "build")] + paths,
                check=True, stdout=subprocess.DEVNULL)
            with open(paths[0], encoding="utf-8") as f:
                self.assertNotIn("Moved", f.read())
            with open(paths[1], encoding="utf-8") as f:
                merged_b = f.read()
        self.assertIn("<source>Moved</source>\n        <translation>Verschoben</translation>", merged_b)
        self.assertNotIn("unfinished", merged_b)

    def test_moved_string_takes_the_translation_of_its_own_language(self):
        # The engine catalogs name the language of the sources too.
        def catalog(language, context, translation):
            return """<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="%s" sourcelanguage="en">
<context>
    <name>%s</name>
    <message>
        <location filename="a.cpp" line="1"/>
        <source>No matches</source>
        %s
    </message>
</context>
</TS>
""" % (language, context, translation)

        empty = '<translation type="unfinished"></translation>'
        finished = {
            "de": "<translation>Keine Treffer</translation>",
            "en": empty,
            "nl": "<translation>Geen overeenkomsten</translation>",
        }
        with tempfile.TemporaryDirectory() as tmp:
            catalogs = os.path.join(tmp, "src", "t")
            work = os.path.join(tmp, "build", "ts-work")
            os.makedirs(catalogs)
            os.makedirs(work)
            paths = {}
            for language, translation in finished.items():
                name = "c_%s.ts" % language
                paths[language] = os.path.join(catalogs, name)
                with open(paths[language], "w", encoding="utf-8") as f:
                    f.write(catalog(language, "Old", translation))
                with open(os.path.join(work, name), "w", encoding="utf-8") as f:
                    f.write(catalog(language, "New", empty))
            subprocess.run(
                [sys.executable, TOOL, "merge", "--work-dir", work, "--source-dir", os.path.join(tmp, "src"),
                 "--build-dir", os.path.join(tmp, "build")] + list(paths.values()),
                check=True, stdout=subprocess.DEVNULL)
            for language, translation in finished.items():
                with open(paths[language], encoding="utf-8") as f:
                    merged = f.read()
                self.assertIn("<name>New</name>", merged)
                self.assertIn("<source>No matches</source>\n        %s\n" % translation, merged)


if __name__ == "__main__":
    unittest.main()
