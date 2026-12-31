// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDBusMessage>
#include <QString>
#include <QStringList>

namespace PlasmaZones {

/// The call that shows a desktop notification of PlasmaZones, for the session bus. @p text is plain text. @p actions
/// holds pairs of a key and the text of its button. A desktop with no notification server answers with an error.
[[nodiscard]] QDBusMessage desktopNotification(const QString& title, const QString& text,
                                               const QStringList& actions = {});

/// The notification that the old settings could not be converted, so that the user sees the defaults.
[[nodiscard]] QDBusMessage failedConversionNotification();

/// The notification that the settings app could not start because the facet package is missing.
[[nodiscard]] QDBusMessage missingFacetNotification();

} // namespace PlasmaZones
