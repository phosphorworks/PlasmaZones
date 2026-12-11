// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QLatin1String>

/// The identity of Facet, the settings host. The host claims its app id as
/// its D-Bus name and exports the deep-link adaptor there
/// (PhosphorDBus::SingleInstanceIds::forAppId() makes the object path and the
/// interface from it). The desktop entry and the icon have the same name.
namespace Facet::HostIdentity {
inline constexpr QLatin1String AppId("org.phosphor_works.Facet");
} // namespace Facet::HostIdentity
