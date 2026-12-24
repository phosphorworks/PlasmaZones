// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QLatin1String>

/// The application ID of PlasmaZones' layout editor. The desktop entry,
/// AppStream metadata, and icon share this ID. It belongs to PlasmaZones and
/// not to phosphor-libs, because a library names no app. The settings host has
/// its own ID (settings/host/src/hostidentity.h).
namespace PlasmaZones::AppIdentity {
/// The layout editor (plasmazones-editor).
inline constexpr QLatin1String EditorAppId("org.phosphor_works.PlasmaZones.Editor");
} // namespace PlasmaZones::AppIdentity
