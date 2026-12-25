#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests the environment that run-nested.sh gives its nested session bus, and with it every service that the bus
activates. It runs run-nested.sh from a copy of the harness in a temporary repository, with a stand-in build tree,
stand-in data trees and a kwin_wayland stand-in on PATH. The stand-in compositor makes the bus start a stub service,
which writes its environment. The caller's environment is that of a user in a terminal pane: a home, a runtime
directory, a display, a session bus and an Afterglow socket, all in the temporary directory. No real compositor,
service or file of the user is reached. Skips without dbus-run-session, dbus-update-activation-environment, gdbus,
flock or realpath."""
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]

# The kwin_wayland stand-in. It writes its own environment, then calls the stub service, which the bus starts,
# and waits for the stub to write its environment.
KWIN = """#!/bin/sh
env -0 > "$PZ_TEST_OUT/kwin.env"
gdbus call --session --timeout 5 --dest org.phosphor_works.EnvProbe --object-path / \\
    --method org.freedesktop.DBus.Peer.Ping > /dev/null 2>&1 || true
for _ in $(seq 50); do
    [ -s "$PZ_TEST_OUT/stub.env" ] && exit 0
    sleep 0.1
done
exit 0
"""

# The stub service: writes its environment, and exits without a name of its own.
STUB = """#!/bin/sh
env -0 > "$1.tmp" && mv "$1.tmp" "$1"
"""


def read_env(path):
    return dict(entry.split("=", 1) for entry in path.read_text().split("\0") if "=" in entry)


TOOLS = ("dbus-run-session", "dbus-update-activation-environment", "gdbus", "flock", "realpath", "bash")


@unittest.skipUnless(all(shutil.which(tool) for tool in TOOLS), "needs " + ", ".join(TOOLS))
class NestedBusEnvironment(unittest.TestCase):
    def setUp(self):
        # Under /tmp, so that the paths of the sockets stay short.
        self.directory = tempfile.TemporaryDirectory(prefix="pz-nested-test-", dir="/tmp")
        self.addCleanup(self.directory.cleanup)
        tmp = Path(self.directory.name)
        self.out = tmp / "out"
        self.out.mkdir()

        # The repository: the harness and the scripts that it runs, and a build tree with the files it checks.
        repo = tmp / "repo"
        (repo / "tools/nested-kwin").mkdir(parents=True)
        for name in ("run-nested.sh", "nest-dir.sh", "private-env.sh"):
            shutil.copy2(HERE / name, repo / "tools/nested-kwin" / name)
        for name in ("pinned_phosphor_libs.py", "pinned_shader_packs.py"):
            shutil.copy2(REPO / "tools" / name, repo / "tools" / name)
        plugins = repo / "build/bin/kwin/effects/plugins"
        plugins.mkdir(parents=True)
        (plugins / "kwin_effect_plasmazones.so").touch()
        daemon = repo / "build/bin/plasmazonesd"
        daemon.write_text("#!/bin/sh\nexit 0\n")
        daemon.chmod(0o755)

        # The data trees that the session serves.
        engine = tmp / "engine"
        (engine / "cmake").mkdir(parents=True)
        (engine / "cmake/PhosphorEngineLibsDependencies.cmake").touch()
        packs = tmp / "packs"
        for family in ("surface", "animation", "overlay", "pointer"):
            (packs / "packs" / family / "shared").mkdir(parents=True)
        (packs / "curves").mkdir()

        # The stand-in compositor, and a system data directory with the stub service.
        bin_dir = tmp / "bin"
        bin_dir.mkdir()
        (bin_dir / "kwin_wayland").write_text(KWIN)
        (bin_dir / "kwin_wayland").chmod(0o755)
        stub = tmp / "stub.sh"
        stub.write_text(STUB)
        stub.chmod(0o755)
        system = tmp / "system"
        (system / "dbus-1/services").mkdir(parents=True)
        (system / "dbus-1/services/org.phosphor_works.EnvProbe.service").write_text(
            f"[D-BUS Service]\nName=org.phosphor_works.EnvProbe\nExec={stub} {self.out / 'stub.env'}\n")

        # The user: a home with a data directory in XDG_DATA_DIRS, a runtime directory, and a terminal pane of a
        # desktop session.
        self.home = tmp / "home"
        (self.home / ".local/share/flatpak/exports/share").mkdir(parents=True)
        # A Nix profile: a link out of the home, whose entries still name the home.
        (tmp / "nix-profile/share").mkdir(parents=True)
        (self.home / ".nix-profile").symlink_to(tmp / "nix-profile")
        self.runtime = tmp / "user-run"
        self.runtime.mkdir(mode=0o700)
        self.nest = self.runtime / "pz-nested"
        self.env = {
            "PATH": f"{bin_dir}:{os.environ.get('PATH', '/usr/bin:/bin')}",
            "LANG": os.environ.get("LANG", "C.UTF-8"),
            "HOME": str(self.home),
            "XDG_RUNTIME_DIR": str(self.runtime),
            "XDG_CONFIG_HOME": str(self.home / ".config"),
            "XDG_DATA_HOME": str(self.home / ".local/share"),
            "XDG_DATA_DIRS": f"{self.home}/.local/share/flatpak/exports/share:{self.home}/.nix-profile/share:{system}:"
                             "/usr/share",
            "XDG_CONFIG_DIRS": f"{self.home}/.config/kdedefaults:/etc/xdg",
            "AT_SPI_BUS_ADDRESS": f"unix:path={self.runtime}/at-spi/bus",
            "KITTY_LISTEN_ON": f"unix:{self.runtime}/kitty",
            "WAYLAND_DISPLAY": "wayland-user",
            "DISPLAY": ":42",
            "XAUTHORITY": str(self.home / ".Xauthority"),
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={self.runtime}/bus",
            "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={self.runtime}/system_bus_socket",
            "AFTERGLOW_SOCKET": str(self.runtime / "afterglow-wayland-user.sock"),
            "PLASMAZONES_SOCKET": str(self.runtime / "plasmazones-wayland-user.sock"),
            "PLASMAZONESD_SOCKET": str(self.runtime / "plasmazonesd-wayland-user.sock"),
            "PHOSPHOR_PLACEMENT_SOCKET": str(self.runtime / "phosphor-placement-wayland-user.sock"),
            "PHOSPHOR_SOCKET": str(self.runtime / "phosphor-wayland-user.sock"),
            "AFTERGLOW_PANE_ID": "7",
            "AFTERGLOW_SESSION": "work",
            "SSH_AUTH_SOCK": str(self.runtime / "ssh-agent.socket"),
            "PZ_NESTED_DIR": str(self.nest),
            "PHOSPHOR_ENGINE_LIBS_DIR": str(engine),
            "PHOSPHOR_SHADER_PACKS_DIR": str(packs),
            "PZ_TEST_OUT": str(self.out),
        }
        self.script = repo / "tools/nested-kwin/run-nested.sh"

    def run_session(self, env=None):
        (self.out / "stub.env").unlink(missing_ok=True)
        with (self.out / "session.log").open("w") as log:
            # A group of its own, so that a run that hangs ends with its bus and its compositor.
            process = subprocess.Popen(["bash", self.script, "1"], env=env or self.env, stdin=subprocess.DEVNULL,
                                       stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
            try:
                status = process.wait(timeout=60)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                process.wait()
                status = None
        log = (self.out / "session.log").read_text()
        self.assertEqual(status, 0, log)
        self.assertTrue((self.out / "stub.env").exists(), "the nested bus started no service:\n" + log)
        return read_env(self.out / "stub.env"), read_env(self.out / "kwin.env")

    def assert_private(self, env, what):
        nest = str(self.nest)
        with self.subTest(what=what):
            self.assertEqual(env.get("HOME"), f"{nest}/home")
            self.assertEqual(env.get("XDG_RUNTIME_DIR"), f"{nest}/run")
            for name in ("XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME"):
                self.assertTrue(env.get(name, "").startswith(f"{nest}/home/"), (name, env.get(name)))
            for name in ("XDG_DATA_DIRS", "XDG_CONFIG_DIRS"):
                self.assertNotIn(str(self.home), env.get(name, ""), name)
            for name in ("DISPLAY", "XAUTHORITY", "DBUS_SYSTEM_BUS_ADDRESS", "AFTERGLOW_SOCKET", "AFTERGLOW_PANE_ID",
                         "AFTERGLOW_SESSION", "SSH_AUTH_SOCK", "AT_SPI_BUS_ADDRESS", "KITTY_LISTEN_ON",
                         "PLASMAZONES_SOCKET", "PLASMAZONESD_SOCKET", "PHOSPHOR_PLACEMENT_SOCKET", "PHOSPHOR_SOCKET"):
                self.assertFalse(env.get(name), (name, env.get(name)))
            self.assertNotEqual(env.get("DBUS_SESSION_BUS_ADDRESS"), self.env["DBUS_SESSION_BUS_ADDRESS"])
            for name, value in env.items():
                self.assertFalse(value == str(self.home) or value.startswith(f"{self.home}/"), (name, value))

    def test_a_service_of_the_nested_bus_gets_the_private_environment(self):
        stub, kwin = self.run_session()
        self.assert_private(stub, "service")
        # The nested compositor, not the host one.
        self.assertEqual(stub.get("WAYLAND_DISPLAY"), "pznested")
        self.assertTrue(stub.get("DBUS_STARTER_ADDRESS"))
        self.assert_private(kwin, "compositor")
        # The headless backend has no host display.
        self.assertFalse(kwin.get("WAYLAND_DISPLAY"), kwin.get("WAYLAND_DISPLAY"))

    def test_the_visible_backend_reaches_the_host_display_in_the_compositor_only(self):
        self.env["PZ_NESTED_VISIBLE"] = "1"
        stub, kwin = self.run_session()
        self.assert_private(stub, "service")
        self.assertEqual(stub.get("WAYLAND_DISPLAY"), "pznested")
        self.assertEqual(kwin.get("WAYLAND_DISPLAY"), f"{self.runtime}/wayland-user")
        self.assertEqual(kwin.get("HOME"), f"{self.nest}/home")

    def test_env_sh_names_the_private_runtime_directory(self):
        self.run_session()
        env_sh = (self.nest / "env.sh").read_text()
        self.assertIn(f"export XDG_RUNTIME_DIR='{self.nest}/run'", env_sh)
        self.assertIn(f"export PZ_NESTED_HOST_RUNTIME_DIR='{self.runtime}'", env_sh)
        self.assertIn("export WAYLAND_DISPLAY='pznested'", env_sh)
        self.assertIn(
            "unset QT_WAYLAND_RECONNECT PLASMAZONES_SOCKET PLASMAZONESD_SOCKET PHOSPHOR_PLACEMENT_SOCKET PHOSPHOR_SOCKET",
            env_sh,
        )

    def test_a_shell_that_sourced_env_sh_starts_the_session_again(self):
        self.run_session()
        sourced = subprocess.run(["bash", "-c", '. "$1/env.sh" && env -0', "bash", str(self.nest)], env=self.env,
                                 capture_output=True, text=True, check=True, timeout=30).stdout
        env = dict(entry.split("=", 1) for entry in sourced.split("\0") if "=" in entry)
        self.assertEqual(env["XDG_RUNTIME_DIR"], f"{self.nest}/run")
        stub, _ = self.run_session(env)
        self.assert_private(stub, "service")
        self.assertEqual(stub.get("WAYLAND_DISPLAY"), "pznested")


class PrivateEnvironmentHelper(unittest.TestCase):
    """The functions of private-env.sh. daemon.sh gives use_private_environment to the daemon that it starts."""

    def test_the_helper_keeps_no_session_variable(self):
        env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": "/home/user", "WAYLAND_DISPLAY": "wayland-0",
               "DISPLAY": ":0", "DBUS_SESSION_BUS_ADDRESS": "unix:path=/run/user/1000/bus",
               "PLASMAZONES_SOCKET": "/run/user/1000/plasmazones-wayland-0.sock",
               "PLASMAZONESD_SOCKET": "/run/user/1000/plasmazonesd-wayland-0.sock",
               "PHOSPHOR_PLACEMENT_SOCKET": "/run/user/1000/phosphor-placement-wayland-0.sock",
               "PHOSPHOR_SOCKET": "/run/user/1000/phosphor-wayland-0.sock",
               "AFTERGLOW_SOCKET": "/run/user/1000/a.sock", "KITTY_PID": "1", "KONSOLE_DBUS_SESSION": "/S",
               "VSCODE_IPC_HOOK_CLI": "/run/v", "SSH_AUTH_SOCK": "/run/ssh", "LANG": "C.UTF-8"}
        # Without compgen, as in a bash built without completion (Nix's). Such a bash has no compgen to turn off.
        script = 'enable -n compgen 2>/dev/null; . "$1" && use_private_environment /nest/home && env -0'
        out = subprocess.run(["bash", "-c", script, "bash", str(HERE / "private-env.sh")], env=env,
                             capture_output=True, text=True, check=True, timeout=30).stdout
        result = dict(entry.split("=", 1) for entry in out.split("\0") if "=" in entry)
        self.assertEqual(result["HOME"], "/nest/home")
        self.assertEqual((result["PATH"], result["LANG"]), (env["PATH"], "C.UTF-8"))
        for name in ("WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS", "AFTERGLOW_SOCKET", "KITTY_PID",
                     "KONSOLE_DBUS_SESSION", "VSCODE_IPC_HOOK_CLI", "SSH_AUTH_SOCK", "PLASMAZONES_SOCKET",
                     "PLASMAZONESD_SOCKET", "PHOSPHOR_PLACEMENT_SOCKET", "PHOSPHOR_SOCKET"):
            self.assertNotIn(name, result)

    def test_search_paths_in_the_home_go(self):
        out = subprocess.run(["bash", "-c", '. "$1" && drop_home_dirs "$2"', "bash", str(HERE / "private-env.sh"),
                              "/home/user/.config/kdedefaults:/etc/xdg:/home/user/:/home/user2/x"],
                             env={"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": "/home/user/"},
                             capture_output=True, text=True, check=True, timeout=30).stdout
        self.assertEqual(out, "/etc/xdg:/home/user2/x")

    def test_a_link_out_of_the_home_goes(self):
        with tempfile.TemporaryDirectory() as tmp:
            home = Path(tmp) / "home"
            home.mkdir()
            (Path(tmp) / "profile/share").mkdir(parents=True)
            (home / ".nix-profile").symlink_to(Path(tmp) / "profile")
            out = subprocess.run(["bash", "-c", '. "$1" && drop_home_dirs "$2"', "bash", str(HERE / "private-env.sh"),
                                  f"{home}/.nix-profile/share:/usr/share"],
                                 env={"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": str(home)},
                                 capture_output=True, text=True, check=True, timeout=30).stdout
        self.assertEqual(out, "/usr/share")


if __name__ == "__main__":
    unittest.main()
