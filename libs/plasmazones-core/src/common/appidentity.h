// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QLatin1String>

/// The app id of PlasmaZones' single-instance editor. It claims its app id as
/// its D-Bus name and exports a small controller object, so a second launch
/// finds the running instance on the bus.
/// PhosphorDBus::SingleInstanceIds::forAppId() makes the object path and the
/// interface from the app id. The id belongs to PlasmaZones, not to
/// phosphor-libs: a library names no app. The settings host has its own id
/// (settings/host/src/hostidentity.h).
namespace PlasmaZones::AppIdentity {
/// The layout editor (plasmazones-editor).
inline constexpr QLatin1String EditorAppId("org.phosphor_works.PlasmaZones.Editor");
} // namespace PlasmaZones::AppIdentity
