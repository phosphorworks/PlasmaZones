<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Use

This page tells users how to start PlasmaZones after the install, which shortcuts it has by default, and where it
keeps its settings. For the full first-run tour, see
**[Getting started](https://phosphor-works.org/plasmazones/getting-started/)**.

## Start

1. Enable the daemon: `systemctl --user enable --now plasmazones.service`
2. Open the settings app: `plasmazones-settings`. On KDE, you can also open **System Settings → Apps → PlasmaZones**.
3. Make sure that **System Settings → Window Management → Desktop Effects → PlasmaZones** is selected.
4. Hold **Alt** and drag a window.
5. Drop the window into a zone.
6. To use the other modes, open **Overview** in the settings app and assign Tiling or Scrolling to a screen.

In step 3, the effect is enabled by default, so usually you only make sure. PlasmaZones runs as a KWin effect and
needs KWin with OpenGL compositing. With QPainter compositing, the effect entry is not available.

In step 4, the zones show. In step 5, the window snaps into the zone.

In step 6, you can also press `Meta+Shift+T`. It cycles the focused screen through the enabled modes.

## Shortcuts

| Action | Default |
|---|---|
| Open editor | `Meta+Shift+E` |
| Open settings | `Meta+Shift+P` |
| Cycle placement mode (snapping / tiling / scrolling) | `Meta+Shift+T` |
| Toggle floating | `Meta+F` |
| Restore window size | `Meta+Alt+Escape` |
| Snapping: snap window to zone 1–9 | `Meta+Ctrl+1` … `Meta+Ctrl+9` |
| Previous / next layout | `Meta+Alt+[` / `Meta+Alt+]` |
| Open or close layout picker | `Meta+Alt+Space` |
| Scrolling: consume / expel window | `Meta+Alt+I` / `Meta+Alt+Shift+I` |
| Scrolling: cycle column width forward / back | `Meta+Alt+PgUp` / `Meta+Alt+PgDown` |
| Scrolling: windowed fullscreen | `Meta+Alt+Shift+F` |
| Open shortcut cheatsheet | `Meta+Alt+/` |

The full reference has the core actions, zone movement, snap, layouts, autotile, scrolling, virtual screens and the
editor. See **[Keyboard shortcuts](https://phosphor-works.org/plasmazones/shortcuts/)**.

In scrolling mode, adjacent columns can link into a group that centers, moves and fits the viewport as one unit. Drop
a window in a column's inner side band to link it. Turn side-drop linking off in **Settings → Scrolling → Window → Link
columns on side drop**. The five linked-column actions ship unbound by default. Bind them in **System Settings →
Shortcuts → PlasmaZones**.

On KDE, you can change all bindings in **System Settings → Shortcuts → PlasmaZones**. The PlasmaZones settings app
changes only the shortcuts of the layout editor.

A layout that you select with a shortcut, the layout picker or the zone selector is saved as the assignment of that
screen. A mode change with the mode toggle is saved too. To keep these changes for the current session only, set
**Settings → General → Layout switches** to **This session only**. At the next login, each screen then uses its saved
assignment or the default layout. A layout that you assign in the settings app is always saved.

## Configuration

PlasmaZones keeps its data in these locations:

| Data | Location |
| --- | --- |
| Settings | `~/.config/phosphor-works/plasmazones/config.json` |
| Layouts | `~/.local/share/phosphor-works/layouts/` |

You change all settings in the settings app:

```bash
plasmazones-settings                                      # overview
plasmazones-settings -p placement:snapping-layouts        # the snapping layout library
plasmazones-settings --page placement:tiling-behavior
plasmazones-settings --page placement:scrolling-templates
plasmazones-settings --page plasmazones:about
plasmazones-settings --page placement:general --setting plasmazones:gpuDevice
```

A page address is `<module>:<page>`. The `placement` module holds the pages of the placement modes. The
`plasmazones` module holds the About page and the sections that only KWin and Plasma have. An anchor of a section
that a module adds to a page of another module also starts with its module, such as `plasmazones:gpuDevice`. The
addresses of earlier versions, such as `snapping-layouts`, `about` or `general#gpuDevice`, open the same pages.

The app has a single instance. If you start it again while it runs, the open window comes to the front and shows
the page that you asked for.

## See also

- [Install](INSTALL.md)
- [Troubleshooting](TROUBLESHOOTING.md)
- [D-Bus API](DBUS.md)
