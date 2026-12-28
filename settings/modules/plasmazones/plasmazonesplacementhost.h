// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorEngineRuntime/PlacementSettingsHost.h>

namespace PlasmaZones {

/// What PlasmaZones gives the placement settings module:
///  - The wobble lattice of the move preview, which the KWin effect runs too.
///  - Dynamic workspaces where KDE Frameworks are built in. Their
///    prerequisite is KWin's per-output desktops or the consent of the user.
///  - The layout import from KZones.
PhosphorEngineRuntime::PlacementSettingsHost plasmaZonesPlacementSettingsHost();

/// Install plasmaZonesPlacementSettingsHost() in this process.
/// PlasmaZonesModule::prepare() and module tests call it after
/// initPlasmaZonesEngineEnvironment() and before the placement module loads.
void installPlasmaZonesPlacementSettingsHost();

} // namespace PlasmaZones
