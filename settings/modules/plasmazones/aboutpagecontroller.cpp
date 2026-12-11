// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "aboutpagecontroller.h"

#include "version.h"

namespace PlasmaZones {

AboutPageController::AboutPageController(const QString& id, QObject* parent)
    : PageController(id, parent)
{
}

QString AboutPageController::version() const
{
    return VERSION_STRING;
}

bool AboutPageController::isDirty() const
{
    return false;
}

void AboutPageController::apply()
{
    Q_EMIT applyResult(true, QString());
}

void AboutPageController::discard()
{
    Q_EMIT discardResult(true, QString());
}

} // namespace PlasmaZones
