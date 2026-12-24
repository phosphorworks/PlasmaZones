// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QLatin1String>

/// The identity of Facet, the settings host. The desktop entry, AppStream
/// metadata, and icon share this application ID.
namespace Facet::HostIdentity {
inline constexpr QLatin1String AppId("org.phosphor_works.Facet");
} // namespace Facet::HostIdentity
