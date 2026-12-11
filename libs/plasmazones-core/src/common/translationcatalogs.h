// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorPaths/Translations.h>

#include <QStringList>

class QCoreApplication;

namespace PlasmaZones {
/// Installs the translation catalogs of a PlasmaZones program on @p app. They
/// are the plasmazones catalog, then @p partCatalogs (the settings app has one
/// for its shell and one for each of its modules), then the shared
/// Phosphor.Components catalog. Call it once for each application object,
/// after it is created. It calls PhosphorPaths::loadTranslations().
inline void loadTranslations(QCoreApplication* app, QStringList partCatalogs = {})
{
    partCatalogs.prepend(QStringLiteral("plasmazones"));
    PhosphorPaths::loadTranslations(app, partCatalogs, {QStringLiteral("phosphor-components")});
}
} // namespace PlasmaZones
