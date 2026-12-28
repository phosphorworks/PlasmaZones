<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# PlasmaZones documentation

This directory holds the documentation pages of PlasmaZones that live in the repository. Users read the install,
use and troubleshooting pages. Developers read the other pages. The user documentation and screenshots are at
[phosphor-works.org/plasmazones](https://phosphor-works.org/plasmazones/).

## Pages

| Page | Description |
| --- | --- |
| [Install](INSTALL.md) | How to install PlasmaZones on each distribution, and what the system must have. |
| [Use](USAGE.md) | How to start after the install, the default shortcuts and the settings locations. |
| [Build and install](BUILD.md) | How to build PlasmaZones from source, test it, run it from the build tree, install it and update the translations. |
| [Development reference](DEVELOPMENT.md) | How the conventions checker, pinned sibling repositories and release packaging workflows work. |
| [Troubleshooting](TROUBLESHOOTING.md) | How to fix known problems and attach a support report to a bug. |
| [plasmazonesctl reference](plasmazonesctl.md) | Each command of `plasmazonesctl`, and each function and event of the daemon, for scripts and key binds. |
| [D-Bus API](DBUS.md) | The retirement of `org.phosphor_works.Placement`, the `plasmazonesctl` migration table and the external D-Bus services PlasmaZones uses. |
| [Dynamic per-monitor workspaces](dynamic-workspaces.md) | How dynamic per-monitor workspaces behave and which policy decisions apply. |
| [Kirigami color rules](kirigami-color-map.md) | Which Kirigami theme role to use when you paint QML in the settings app. |
| [ADR-0001: Luau](architecture/adr/0001-luau-shell-scripting-language.md) | The decision to use Luau as the shell scripting and configuration language, and why. |
