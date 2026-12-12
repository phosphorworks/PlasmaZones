// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace PhosphorControl {
class SearchController;
}

namespace PlasmaZones {

/// Adds what the search of the window finds beside the pages of the modules:
/// the commands of the window, which Main.qml runs by their id
/// (`show-shortcut-overlay`).
void addShellSearchEntries(PhosphorControl::SearchController& search);

} // namespace PlasmaZones
