#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for tools/plasmazones-report.sh.

Exercises plasmazonesctl lookup (PLASMAZONESCTL override, sibling binary, symlink
target lookup, missing or directory overrides), daemon-stopped, timeout, and
session-locked error handling, archive creation, and home-path redaction using
an isolated temporary directory and stub plasmazonesctl binaries.
"""
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
REPORT_SCRIPT = HERE / "plasmazones-report.sh"

REQUIRED_TOOLS = (
    "awk",
    "basename",
    "bash",
    "cat",
    "date",
    "dirname",
    "find",
    "grep",
    "gzip",
    "head",
    "mkdir",
    "mktemp",
    "mv",
    "readlink",
    "rm",
    "sed",
    "tail",
    "tar",
)


def write_executable(path: Path, content: str) -> None:
    path.write_text(content, encoding="utf-8")
    path.chmod(path.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)


@unittest.skipUnless(
    all(shutil.which(tool) for tool in REQUIRED_TOOLS),
    "needs " + ", ".join(REQUIRED_TOOLS),
)
class PlasmaZonesReportScriptTest(unittest.TestCase):
    def setUp(self):
        self.tmpdir = tempfile.TemporaryDirectory(prefix="pz-report-test-")
        self.addCleanup(self.tmpdir.cleanup)
        self.root = Path(self.tmpdir.name)
        self.home = self.root / "home-secret-user"
        self.config_dir = self.home / ".config" / "phosphor-works" / "plasmazones"
        self.config_dir.mkdir(parents=True)
        self.out_dir = self.root / "out"
        self.out_dir.mkdir()
        self.tmp_dir = self.root / "tmp"
        self.tmp_dir.mkdir()

        # Seed a config file containing the fake home path to verify redaction.
        (self.config_dir / "config.json").write_text(
            f'{{"shaderPath": "{self.home}/shaders/custom.frag"}}\n',
            encoding="utf-8",
        )

        # Restrict PATH to standard tools (no ambient plasmazonesctl or journalctl).
        self.bin_dir = self.root / "bin"
        self.bin_dir.mkdir()
        for tool in REQUIRED_TOOLS:
            found = shutil.which(tool)
            self.assertIsNotNone(found, f"missing required tool {tool}")
            (self.bin_dir / tool).symlink_to(found)
        (self.bin_dir / "python3").symlink_to(sys.executable)

        self.base_env = {
            "PATH": str(self.bin_dir),
            "HOME": str(self.home),
            "XDG_CONFIG_HOME": str(self.home / ".config"),
            "XDG_DATA_HOME": str(self.home / ".local" / "share"),
            "TMPDIR": str(self.tmp_dir),
            "LANG": os.environ.get("LANG", "C.UTF-8"),
        }

    def run_report(self, args, env_extra=None, script=REPORT_SCRIPT):
        env = dict(self.base_env)
        if env_extra:
            env.update(env_extra)
        return subprocess.run(
            ["bash", str(script), *args],
            env=env,
            capture_output=True,
            text=True,
            timeout=30,
        )

    def extract_member_text(self, archive: tarfile.TarFile, name: str) -> str:
        member = next((m for m in archive.getmembers() if m.name.removeprefix("./") == name), None)
        self.assertIsNotNone(member, f"archive missing member {name}")
        stream = archive.extractfile(member)
        self.assertIsNotNone(stream, f"cannot extract member {name}")
        with stream:
            return stream.read().decode("utf-8")

    def test_override_creates_redacted_archive_and_passes_since_minutes(self):
        stub = self.root / "stub-ctl"
        args_log = self.root / "ctl.args"
        write_executable(
            stub,
            "#!/bin/sh\n"
            f'printf "%s\\n" "$@" > "{args_log}"\n'
            'printf "## Version\\n**PlasmaZones:** test\\n"\n',
        )

        proc = self.run_report(["--since", "45", "--output", str(self.out_dir)], {"PLASMAZONESCTL": str(stub)})
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(
            args_log.read_text(encoding="utf-8").splitlines(),
            ["daemon", "report", "45", "--timeout", "120"],
        )

        archives = list(self.out_dir.glob("plasmazones-report-*.tar.gz"))
        self.assertEqual(len(archives), 1, archives)
        with tarfile.open(archives[0], "r:gz") as tf:
            report_md = self.extract_member_text(tf, "report.md")
            self.assertIn("## Version", report_md)
            self.assertIn("## Archive Contents", report_md)
            config_json = self.extract_member_text(tf, "config.json")
            self.assertNotIn(str(self.home), config_json)
            self.assertIn("~/shaders/custom.frag", config_json)

        # No temporary staging or stderr files left behind in TMPDIR.
        self.assertEqual(list(self.tmp_dir.iterdir()), [])

    def test_sibling_plasmazonesctl_used_when_override_unset(self):
        bundle_dir = self.root / "bundle"
        bundle_dir.mkdir()
        copied_script = bundle_dir / "plasmazones-report"
        shutil.copy2(REPORT_SCRIPT, copied_script)
        write_executable(
            bundle_dir / "plasmazonesctl",
            '#!/bin/sh\nprintf "## Version\\nfrom-sibling\\n"\n',
        )

        proc = self.run_report(["--output", str(self.out_dir)], script=copied_script)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        archives = list(self.out_dir.glob("plasmazones-report-*.tar.gz"))
        self.assertEqual(len(archives), 1)
        with tarfile.open(archives[0], "r:gz") as tf:
            report_md = self.extract_member_text(tf, "report.md")
            self.assertIn("from-sibling", report_md)

    def test_symlinked_script_finds_plasmazonesctl_next_to_target(self):
        real_dir = self.root / "real-bin"
        link_dir = self.root / "link-bin"
        real_dir.mkdir()
        link_dir.mkdir()
        real_script = real_dir / "plasmazones-report"
        shutil.copy2(REPORT_SCRIPT, real_script)
        write_executable(
            real_dir / "plasmazonesctl",
            '#!/bin/sh\nprintf "## Version\\nfrom-real-target\\n"\n',
        )
        link_script = link_dir / "plasmazones-report"
        link_script.symlink_to(real_script)

        proc = self.run_report(["--output", str(self.out_dir)], script=link_script)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        archives = list(self.out_dir.glob("plasmazones-report-*.tar.gz"))
        self.assertEqual(len(archives), 1)
        with tarfile.open(archives[0], "r:gz") as tf:
            report_md = self.extract_member_text(tf, "report.md")
            self.assertIn("from-real-target", report_md)

    def test_stopped_daemon_reports_clear_error_and_leaves_no_temp_files(self):
        stub = self.root / "stub-stopped"
        write_executable(
            stub,
            '#!/bin/sh\necho "plasmazonesctl: cannot connect to socket" >&2\nexit 3\n',
        )

        proc = self.run_report(["--output", str(self.out_dir)], {"PLASMAZONESCTL": str(stub)})
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("Could not connect to PlasmaZones daemon.", proc.stderr)
        self.assertIn("Make sure plasmazonesd is running.", proc.stderr)
        self.assertEqual(list(self.out_dir.iterdir()), [])
        self.assertEqual(list(self.tmp_dir.iterdir()), [])

    def test_timeout_exit_code_four_reports_timeout_clearly(self):
        stub = self.root / "stub-timeout"
        write_executable(
            stub,
            '#!/bin/sh\necho "plasmazonesctl: timed out waiting for reply" >&2\nexit 4\n',
        )

        proc = self.run_report(["--output", str(self.out_dir)], {"PLASMAZONESCTL": str(stub)})
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("Timed out waiting for PlasmaZones daemon", proc.stderr)
        self.assertNotIn("Could not connect to PlasmaZones daemon.", proc.stderr)
        self.assertEqual(list(self.out_dir.iterdir()), [])
        self.assertEqual(list(self.tmp_dir.iterdir()), [])

    def test_locked_session_surfaces_daemon_error(self):
        stub = self.root / "stub-locked"
        write_executable(
            stub,
            '#!/bin/sh\necho "plasmazonesctl: SESSION_LOCKED: the session is locked" >&2\nexit 1\n',
        )

        proc = self.run_report(["--output", str(self.out_dir)], {"PLASMAZONESCTL": str(stub)})
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("SESSION_LOCKED", proc.stderr)
        self.assertNotIn("Could not connect to PlasmaZones daemon.", proc.stderr)
        self.assertEqual(list(self.out_dir.iterdir()), [])
        self.assertEqual(list(self.tmp_dir.iterdir()), [])

    def test_missing_directory_or_invalid_plasmazonesctl_fails_clearly(self):
        proc = self.run_report(["--output", str(self.out_dir)])
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("plasmazonesctl was not found", proc.stderr)

        proc_bad = self.run_report(
            ["--output", str(self.out_dir)],
            {"PLASMAZONESCTL": str(self.root / "does-not-exist")},
        )
        self.assertNotEqual(proc_bad.returncode, 0)
        self.assertIn("not an executable file", proc_bad.stderr)

        # A directory has the +x bit set, so -x alone would wrongly accept it.
        proc_dir = self.run_report(
            ["--output", str(self.out_dir)],
            {"PLASMAZONESCTL": str(self.out_dir)},
        )
        self.assertNotEqual(proc_dir.returncode, 0)
        self.assertIn("not an executable file", proc_dir.stderr)


if __name__ == "__main__":
    unittest.main()
