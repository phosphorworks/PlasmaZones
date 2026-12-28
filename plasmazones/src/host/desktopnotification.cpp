// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktopnotification.h"

#include "phosphor_i18n.h"

#include <QVariantMap>

namespace PlasmaZones {

QDBusMessage desktopNotification(const QString& title, const QString& text, const QStringList& actions)
{
    // A message and not a QDBusInterface, whose constructor waits for an answer of the server.
    QDBusMessage notify = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    notify << QStringLiteral("PlasmaZones") // app_name
           << 0u // replaces_id
           << QStringLiteral("org.phosphor_works.PlasmaZones") // app_icon
           << title // summary
           << text.toHtmlEscaped() // body, which is markup
           << actions // actions
           << QVariantMap() // hints
           << -1; // timeout (server default)
    return notify;
}

QDBusMessage failedConversionNotification()
{
    return desktopNotification(
        PhosphorI18n::tr("Your old settings could not be converted"),
        PhosphorI18n::tr("You see the defaults, and changes are not saved. Your old settings are safe. Log out and log "
                         "in again to try again."));
}

QDBusMessage missingFacetNotification()
{
    return desktopNotification(PhosphorI18n::tr("Cannot open settings"),
                               PhosphorI18n::tr("Install the facet package to open PlasmaZones settings."));
}

} // namespace PlasmaZones
