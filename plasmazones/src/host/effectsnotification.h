// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>

#include <functional>

namespace PlasmaZones {

/**
 * @brief The desktop notification that the KWin effect does not run.
 *
 * It goes to org.freedesktop.Notifications on the session bus. A desktop with
 * no notification server shows nothing, and that is no error.
 */
class EffectsNotification : public QObject
{
    Q_OBJECT

public:
    /// @p openEffects opens the page that turns the effect on, and returns
    /// false when it cannot.
    explicit EffectsNotification(std::function<bool()> openEffects, QObject* parent = nullptr);

    /// Show the notification. An empty @p diagnosis means that the effect is
    /// probably off: the text says so, and a button opens the page. A
    /// diagnosis is the text, and there is no button.
    void show(const QString& diagnosis);

private Q_SLOTS:
    void onActionInvoked(uint id, const QString& action);

private:
    std::function<bool()> m_openEffects;
    /// The id that the server gave, or 0.
    uint m_id = 0;
};

} // namespace PlasmaZones
