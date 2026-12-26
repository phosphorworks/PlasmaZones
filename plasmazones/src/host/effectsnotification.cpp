// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "effectsnotification.h"

#include "common/engineruntimenamespace.h"
#include "desktopnotification.h"
#include "phosphor_i18n.h"

#include <PhosphorEngineRuntime/Logging.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QStringList>

#include <utility>

namespace PlasmaZones {

namespace {
const QString kService = QStringLiteral("org.freedesktop.Notifications");
const QString kPath = QStringLiteral("/org/freedesktop/Notifications");
const QString kOpenEffectsAction = QStringLiteral("open-effects");
} // namespace

EffectsNotification::EffectsNotification(std::function<bool()> openEffects, QObject* parent)
    : QObject(parent)
    , m_openEffects(std::move(openEffects))
{
}

void EffectsNotification::show(const QString& diagnosis)
{
    // Without a diagnosis the plugin is there, so the usual cause is that the
    // user turned the effect off. The button then opens the page that turns it on.
    const bool canEnable = diagnosis.isEmpty();
    const QString body = canEnable
        ? PhosphorI18n::tr("The PlasmaZones effect does not run. Make sure that it is on in Desktop Effects.")
        : diagnosis;
    QStringList actions;
    if (canEnable) {
        actions = {kOpenEffectsAction, PhosphorI18n::tr("Open Desktop Effects")};
        QDBusConnection::sessionBus().connect(kService, kPath, kService, QStringLiteral("ActionInvoked"), this,
                                              SLOT(onActionInvoked(uint, QString)));
    }

    // Asynchronous, so that the main thread does not wait for the server.
    const QDBusMessage notify = desktopNotification(PhosphorI18n::tr("PlasmaZones cannot move windows"), body, actions);
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(notify), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        const QDBusPendingReply<uint> reply = *call;
        m_id = reply.isError() ? 0 : reply.value();
    });
}

void EffectsNotification::onActionInvoked(uint id, const QString& action)
{
    // The signal reports the buttons of all applications.
    if (id == 0 || id != m_id || action != kOpenEffectsAction) {
        return;
    }
    if (!m_openEffects || !m_openEffects()) {
        qCWarning(lcDaemon) << "Could not open the Desktop Effects settings";
    }
}

} // namespace PlasmaZones
