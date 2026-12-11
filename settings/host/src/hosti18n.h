// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QCoreApplication>

namespace Facet {

/// The translation context of the host's C++ strings. It is "plasmazones",
/// the context that the strings of the host had before they moved here, so
/// the facet catalog (settings/cmake/SettingsCatalogs.cmake) keeps its
/// translations.
class HostI18n
{
    Q_DECLARE_TR_FUNCTIONS(plasmazones)
};

} // namespace Facet
