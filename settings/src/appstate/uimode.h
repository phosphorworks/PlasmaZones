// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace PhosphorControl {
class PageRegistry;
}

namespace PlasmaZones::UiMode {

/// The simple or advanced mode of the settings app, as the app's QSettings
/// keep it between runs. A first run is simple.
bool storedAdvanced();

/// Sets the mode of @p registry to the stored one, then stores each change of
/// it: the footer switch, and a search result of the other mode. Call it
/// before the first navigation, so that a deep link of the command line
/// opens in the stored mode.
void keep(PhosphorControl::PageRegistry& registry);

} // namespace PlasmaZones::UiMode
