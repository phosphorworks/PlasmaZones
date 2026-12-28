// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorPaths/Translations.h>

#include <QStringList>

class QCoreApplication;

namespace PlasmaZones {
/// Installs the translation catalogs of a PlasmaZones program on @p app: the
/// plasmazones catalog, then the shared Phosphor.Components catalog. Call it
/// once for each application object, after it is created. It calls
/// PhosphorPaths::loadTranslations(). PlasmaZonesModule::prepare() loads the
/// `control-module-plasmazones` catalog for the control module plugin.
inline void loadTranslations(QCoreApplication* app)
{
    PhosphorPaths::loadTranslations(app, {QStringLiteral("plasmazones")}, {QStringLiteral("phosphor-components")});
}
} // namespace PlasmaZones
