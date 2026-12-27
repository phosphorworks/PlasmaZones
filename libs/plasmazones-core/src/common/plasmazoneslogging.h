// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "plasmazones_export.h"

#include <QLoggingCategory>

// PlasmaZones' own logging categories: the settings app's daemon control.
// The engine runtime's categories live in core/platform/logging.h.

namespace PlasmaZones {

// clang-format off
// Starting, stopping and enabling plasmazonesd from the settings app
PLASMAZONES_EXPORT Q_DECLARE_LOGGING_CATEGORY(lcKcm)
// clang-format on

} // namespace PlasmaZones
