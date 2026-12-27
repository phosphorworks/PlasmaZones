// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/engineruntimenamespace.h"

#include <QObject>
#include <QStringList>

namespace PhosphorEngineRuntime {
class EngineRuntime;
}

namespace PlasmaZones {

/**
 * @brief The desktop notification about a mistake in a settings file.
 *
 * It shows each EngineRuntime::settingsFileMistake() and the messages of the start. While the session is locked, it
 * shows none. The engine then checks its files again after the unlock, so that a corrected file gives no message.
 */
class SettingsFileNotification : public QObject
{
    Q_OBJECT

public:
    /// @p runtime lives longer than this object. The session counts as locked until setSessionLocked().
    explicit SettingsFileNotification(EngineRuntime& runtime, QObject* parent = nullptr);

    void setSessionLocked(bool locked);

    /// Show the ready @p messages, or keep them until the unlock.
    void show(const QStringList& messages);

    /// Tell now or after the unlock that the old settings could not be converted.
    void showFailedConversion();

private:
    EngineRuntime& m_runtime;
    QStringList m_waiting;
    bool m_hasFailedConversion = false;
    bool m_isLocked = true;
};

} // namespace PlasmaZones
