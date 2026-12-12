// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "uimode.h"

#include <PhosphorControl/PageRegistry.h>

#include <QObject>
#include <QSettings>
#include <QString>

namespace PlasmaZones::UiMode {

namespace {

QString advancedKey()
{
    return QStringLiteral("UiMode/advancedMode");
}

} // namespace

bool storedAdvanced()
{
    return QSettings().value(advancedKey(), false).toBool();
}

void keep(PhosphorControl::PageRegistry& registry)
{
    registry.setShowAdvanced(storedAdvanced());
    QObject::connect(&registry, &PhosphorControl::PageRegistry::showAdvancedChanged, &registry, [&registry] {
        QSettings().setValue(advancedKey(), registry.showAdvanced());
    });
}

} // namespace PlasmaZones::UiMode
