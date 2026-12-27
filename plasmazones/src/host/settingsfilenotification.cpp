// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingsfilenotification.h"

#include "desktopnotification.h"

#include <PhosphorEngineRuntime/EngineRuntime.h>
#include <PhosphorFsLoader/SettingsFile.h>

#include <QDBusConnection>
#include <QDBusPendingCall>

#include <utility>

namespace PlasmaZones {

SettingsFileNotification::SettingsFileNotification(EngineRuntime& runtime, QObject* parent)
    : QObject(parent)
    , m_runtime(runtime)
{
    m_runtime.setFileMessagesHeld(m_isLocked);
    connect(&m_runtime, &EngineRuntime::settingsFileMistake, this, [this](const QString& message) {
        show({message});
    });
}

void SettingsFileNotification::setSessionLocked(bool locked)
{
    m_isLocked = locked;
    m_runtime.setFileMessagesHeld(locked);
    show({});
}

void SettingsFileNotification::show(const QStringList& messages)
{
    m_waiting += messages;
    if (m_isLocked) {
        return;
    }
    for (const QString& message : std::exchange(m_waiting, {})) {
        QDBusConnection::sessionBus().asyncCall(
            desktopNotification(PhosphorFsLoader::settingsFileMessageTitle(), message));
    }
    if (std::exchange(m_hasFailedConversion, false)) {
        QDBusConnection::sessionBus().asyncCall(failedConversionNotification());
    }
}

void SettingsFileNotification::showFailedConversion()
{
    m_hasFailedConversion = true;
    show({});
}

} // namespace PlasmaZones
