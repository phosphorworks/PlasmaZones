<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# D-Bus API

This page tells script authors and integrators where the PlasmaZones D-Bus API is and where its reference is.

## Interfaces

The daemon gives all of its functions on `org.phosphor_works.Placement`, for scripts and integration. The API covers
every placement mode. On `org.phosphor_works.Placement.Scrolling`, scripts can link or unlink columns with
`linkColumn(windowId, delta)` and `unlinkColumn(windowId)`. They can also inspect `link` fields in `stripModelJson`
and `visibleStripJson`, query `scrollColumnGroups` and watch `scrollColumnGroupsChanged`. The interface list, scripting
recipes and signal watching are in the **[D-Bus scripting guide](https://phosphor-works.org/plasmazones/dbus/)**.

## See also

- [Use](USAGE.md)
