// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "IpcLayoutService.h"

#include "EditorIpcClient.h"
#include "common/engineruntimenamespace.h"
#include "common/plasmazoneslogging.h"
#include "phosphor_i18n.h"

#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorIdentity/VirtualScreenId.h>
#include <PhosphorIpc/IpcProtocol.h>
#include <PhosphorLayoutApi/LayoutId.h>
#include <PhosphorPlacementIpc/Names.h>
#include <PhosphorPlacementIpc/PlacementTypes.h>
#include <PhosphorScreens/ScreenIdentity.h>
#include <PhosphorZones/AssignmentEntry.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPointer>

#include <utility>

namespace PlasmaZones {

namespace {

namespace Target = PhosphorPlacementIpc::Target;
namespace Error = PhosphorPlacementIpc::Error;
namespace Mode = PhosphorPlacementIpc::Mode;
namespace AssignmentSource = PhosphorPlacementIpc::AssignmentSource;

QString replyErrorText(const PhosphorIpc::IpcReply& reply)
{
    return reply.errorMessage.isEmpty() ? reply.errorCode : reply.errorMessage;
}

/// Normalize a physical connector name (e.g. "DP-1") to its canonical EDID
/// screen ID when known; virtual screen IDs and already-canonical IDs pass
/// through unchanged.
QString normalizeScreenId(const QString& screenName)
{
    if (PhosphorIdentity::VirtualScreenId::isVirtual(screenName)
        || !PhosphorScreens::ScreenIdentity::isConnectorName(screenName)) {
        return screenName;
    }
    const QString resolved = PhosphorScreens::ScreenIdentity::idForName(screenName);
    return resolved.isEmpty() ? screenName : resolved;
}

template<typename Callback, typename Value>
void invokeGuarded(QObject* dispatcher, const QObject* context, Callback callback, Value value)
{
    if (!callback) {
        return;
    }
    const bool hasContext = (context != nullptr);
    QPointer<const QObject> guard(context);
    QMetaObject::invokeMethod(
        dispatcher,
        [hasContext, guard, cb = std::move(callback), val = std::move(value)]() mutable {
            if (hasContext && guard.isNull()) {
                return;
            }
            cb(std::move(val));
        },
        Qt::QueuedConnection);
}

} // namespace

IpcLayoutService::IpcLayoutService(EditorIpcClient* client, QObject* parent)
    : ILayoutService(parent)
    , m_client(client)
{
}

void IpcLayoutService::loadLayout(const QString& layoutId, const QObject* context, LoadCallback callback)
{
    if (layoutId.isEmpty()) {
        Q_EMIT errorOccurred(
            PhosphorI18n::tr("Failed to load layout: %1").arg(PhosphorI18n::tr("Layout ID cannot be empty")));
        invokeGuarded(this, context, std::move(callback), QString());
        return;
    }

    if (!m_client) {
        Q_EMIT errorOccurred(PhosphorI18n::tr("Failed to load layout: %1").arg(QStringLiteral("not connected")));
        invokeGuarded(this, context, std::move(callback), QString());
        return;
    }

    QPointer<IpcLayoutService> self(this);
    const bool hasContext = (context != nullptr);
    QPointer<const QObject> guard(context);
    m_client->call(Target::Layouts, QLatin1StringView("get"), QJsonArray{layoutId}, this,
                   [self, hasContext, guard, layoutId, cb = std::move(callback)](const PhosphorIpc::IpcReply& reply) {
                       if (!self) {
                           return;
                       }
                       const auto deliver = [&](const QString& value) {
                           if (cb && (!hasContext || !guard.isNull())) {
                               cb(value);
                           }
                       };
                       if (reply.isError()) {
                           if (!reply.fromClient
                               && reply.errorCode == QLatin1StringView(PhosphorIpc::ErrorCode::NoLayout)) {
                               qCWarning(lcEditor) << "loadLayout: daemon holds no layout with id" << layoutId;
                               Q_EMIT self->errorOccurred(PhosphorI18n::tr("That layout is no longer available."));
                           } else {
                               const QString err = replyErrorText(reply);
                               qCWarning(lcEditor) << "loadLayout: failed for" << layoutId << err;
                               Q_EMIT self->errorOccurred(PhosphorI18n::tr("Failed to load layout: %1").arg(err));
                           }
                           deliver(QString());
                           return;
                       }
                       const QJsonObject obj = reply.result.toObject();
                       if (!reply.result.isObject() || obj.isEmpty()) {
                           qCWarning(lcEditor) << "loadLayout: daemon returned empty layout for id" << layoutId;
                           Q_EMIT self->errorOccurred(PhosphorI18n::tr("That layout is no longer available."));
                           deliver(QString());
                           return;
                       }
                       deliver(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
                   });
}

void IpcLayoutService::createLayout(const QString& jsonLayout, const QObject* context, CreateCallback callback)
{
    if (jsonLayout.isEmpty()) {
        Q_EMIT errorOccurred(
            PhosphorI18n::tr("Failed to create layout: %1").arg(PhosphorI18n::tr("Layout JSON cannot be empty")));
        invokeGuarded(this, context, std::move(callback), QString());
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(jsonLayout.toUtf8());
    if (!doc.isObject()) {
        Q_EMIT errorOccurred(
            PhosphorI18n::tr("Failed to create layout: %1").arg(PhosphorI18n::tr("Invalid layout data format")));
        invokeGuarded(this, context, std::move(callback), QString());
        return;
    }

    if (!m_client) {
        Q_EMIT errorOccurred(PhosphorI18n::tr("Failed to create layout: %1").arg(QStringLiteral("not connected")));
        invokeGuarded(this, context, std::move(callback), QString());
        return;
    }

    // layouts.save() creates a new layout only when `id` is omitted.
    QJsonObject payload = doc.object();
    payload.remove(QLatin1String("id"));

    QPointer<IpcLayoutService> self(this);
    const bool hasContext = (context != nullptr);
    QPointer<const QObject> guard(context);
    m_client->call(Target::Layouts, QLatin1StringView("save"), QJsonArray{payload}, this,
                   [self, hasContext, guard, cb = std::move(callback)](const PhosphorIpc::IpcReply& reply) {
                       if (!self) {
                           return;
                       }
                       const auto deliver = [&](const QString& value) {
                           if (cb && (!hasContext || !guard.isNull())) {
                               cb(value);
                           }
                       };
                       if (reply.isError()) {
                           const QString err = replyErrorText(reply);
                           qCWarning(lcEditor) << "createLayout: failed:" << err;
                           Q_EMIT self->errorOccurred(PhosphorI18n::tr("Failed to create layout: %1").arg(err));
                           deliver(QString());
                           return;
                       }
                       const QString layoutId = reply.result.toObject().value(QLatin1String("id")).toString();
                       if (layoutId.isEmpty()) {
                           const QString error = PhosphorI18n::tr("Created layout but received empty ID");
                           qCWarning(lcEditor) << error;
                           Q_EMIT self->errorOccurred(error);
                           deliver(QString());
                           return;
                       }
                       deliver(layoutId);
                   });
}

void IpcLayoutService::updateLayout(const QString& jsonLayout, const QObject* context, UpdateCallback callback)
{
    if (jsonLayout.isEmpty()) {
        Q_EMIT errorOccurred(
            PhosphorI18n::tr("Failed to update layout: %1").arg(PhosphorI18n::tr("Layout JSON cannot be empty")));
        invokeGuarded(this, context, std::move(callback), false);
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(jsonLayout.toUtf8());
    if (!doc.isObject()) {
        Q_EMIT errorOccurred(
            PhosphorI18n::tr("Failed to update layout: %1").arg(PhosphorI18n::tr("Invalid layout data format")));
        invokeGuarded(this, context, std::move(callback), false);
        return;
    }

    if (!m_client) {
        Q_EMIT errorOccurred(PhosphorI18n::tr("Failed to update layout: %1").arg(QStringLiteral("not connected")));
        invokeGuarded(this, context, std::move(callback), false);
        return;
    }

    QPointer<IpcLayoutService> self(this);
    const bool hasContext = (context != nullptr);
    QPointer<const QObject> guard(context);
    m_client->call(Target::Layouts, QLatin1StringView("save"), QJsonArray{doc.object()}, this,
                   [self, hasContext, guard, cb = std::move(callback)](const PhosphorIpc::IpcReply& reply) {
                       if (!self) {
                           return;
                       }
                       const auto deliver = [&](bool ok) {
                           if (cb && (!hasContext || !guard.isNull())) {
                               cb(ok);
                           }
                       };
                       if (reply.isError()) {
                           const bool daemonRefused = !reply.fromClient
                               && (reply.errorCode == QLatin1StringView(PhosphorIpc::ErrorCode::InvalidArg)
                                   || reply.errorCode == QLatin1StringView(PhosphorIpc::ErrorCode::NoLayout)
                                   || reply.errorCode == QLatin1StringView(PhosphorIpc::ErrorCode::WriteFailed)
                                   || reply.errorCode == Error::ReadOnly || reply.errorCode == Error::Refused);
                           if (daemonRefused) {
                               qCWarning(lcEditor) << "updateLayout: daemon rejected the layout:" << reply.errorCode
                                                   << reply.errorMessage;
                               Q_EMIT self->errorOccurred(PhosphorI18n::tr("The layout could not be saved."));
                           } else {
                               const QString err = replyErrorText(reply);
                               qCWarning(lcEditor) << "updateLayout: failed:" << err;
                               Q_EMIT self->errorOccurred(PhosphorI18n::tr("Failed to update layout: %1").arg(err));
                           }
                           deliver(false);
                           return;
                       }
                       const QString savedId = reply.result.toObject().value(QLatin1String("id")).toString();
                       if (!reply.result.isObject() || savedId.isEmpty()) {
                           qCWarning(lcEditor) << "updateLayout: daemon returned empty layout object";
                           Q_EMIT self->errorOccurred(PhosphorI18n::tr("The layout could not be saved."));
                           deliver(false);
                           return;
                       }
                       deliver(true);
                   });
}

void IpcLayoutService::getLayoutIdForScreen(const QString& screenName, const QObject* context,
                                            ScreenLayoutCallback callback)
{
    if (screenName.isEmpty()) {
        qCWarning(lcEditor) << "getLayoutIdForScreen: empty screenName";
        invokeGuarded(this, context, std::move(callback), QString());
        return;
    }

    if (!m_client) {
        invokeGuarded(this, context, std::move(callback), QString());
        return;
    }

    // First ask assignments.resolve(screen, 0, "") for the screen's current
    // desktop/activity so we can filter out cascade defaults ("default") and
    // non-snapping modes in one call. When source is "saved" or "session" in
    // snapping mode, cross-check assignments.states() to verify that
    // snappingLayoutId is non-empty: a mode-only Snapping pin reports source
    // "saved"/"session" with the registry-wide default layout in resolve(),
    // while states() carries an empty snappingLayoutId (discussion #858).
    const QString resolvedScreen = normalizeScreenId(screenName);
    const QStringList screenVariants = PhosphorIdentity::VirtualScreenId::isVirtual(resolvedScreen)
        ? QStringList{resolvedScreen}
        : PhosphorScreens::ScreenIdentity::variantsFor(resolvedScreen);
    QPointer<IpcLayoutService> self(this);
    const bool hasContext = (context != nullptr);
    QPointer<const QObject> guard(context);
    m_client->call(
        Target::Assignments, QLatin1StringView("resolve"), QJsonArray{resolvedScreen, 0, QString()}, this,
        [self, hasContext, guard, screenName, resolvedScreen, screenVariants,
         cb = std::move(callback)](const PhosphorIpc::IpcReply& reply) mutable {
            if (!self || !cb || (hasContext && guard.isNull())) {
                return;
            }
            if (reply.isError()) {
                qCWarning(lcEditor) << "assignments.resolve failed for screen" << screenName << replyErrorText(reply);
                cb(QString());
                return;
            }
            const auto info = PhosphorPlacementIpc::AssignmentInfo::fromJson(reply.result.toObject());
            if (!info || info->source == AssignmentSource::Default || info->mode != Mode::Snapping) {
                cb(QString());
                return;
            }
            if (info->layout.isEmpty() || info->layout == PhosphorZones::NoSnappingLayout
                || PhosphorLayout::LayoutId::isAutotile(info->layout)) {
                cb(QString());
                return;
            }
            const QString candidateLayout = info->layout;
            if (!self->m_client) {
                cb(QString());
                return;
            }
            self->m_client->call(Target::Assignments, QLatin1StringView("states"), QJsonArray{}, self.data(),
                                 [hasContext, guard, screenName, screenVariants, candidateLayout,
                                  cb = std::move(cb)](const PhosphorIpc::IpcReply& statesReply) {
                                     if (!cb || (hasContext && guard.isNull())) {
                                         return;
                                     }
                                     if (statesReply.isError() || !statesReply.result.isArray()) {
                                         qCWarning(lcEditor) << "assignments.states failed for screen" << screenName
                                                             << replyErrorText(statesReply);
                                         cb(QString());
                                         return;
                                     }
                                     const QList<PhosphorPlacementIpc::ScreenStateInfo> states =
                                         PhosphorPlacementIpc::listFromJson<PhosphorPlacementIpc::ScreenStateInfo>(
                                             statesReply.result.toArray());
                                     for (const PhosphorPlacementIpc::ScreenStateInfo& state : states) {
                                         if (!screenVariants.contains(state.screen)) {
                                             continue;
                                         }
                                         // The mode is "off" where the user turned the placement off. The
                                         // assignment stays, and its layout is the one to edit.
                                         if (state.assignedMode != Mode::Snapping || state.snappingLayoutId.isEmpty()
                                             || state.snappingLayoutId == PhosphorZones::NoSnappingLayout
                                             || PhosphorLayout::LayoutId::isAutotile(state.snappingLayoutId)) {
                                             cb(QString());
                                             return;
                                         }
                                         cb(state.snappingLayoutId);
                                         return;
                                     }
                                     cb(candidateLayout);
                                 });
        });
}

void IpcLayoutService::assignLayoutToScreen(const QString& screenName, const QString& layoutId)
{
    if (screenName.isEmpty() || layoutId.isEmpty()) {
        qCWarning(lcEditor) << "assignLayoutToScreen: empty parameters, screen=" << screenName
                            << "layoutId=" << layoutId;
        return;
    }

    if (!m_client) {
        Q_EMIT errorOccurred(
            PhosphorI18n::tr("Failed to assign layout to screen: %1").arg(QStringLiteral("not connected")));
        return;
    }

    // Screen-wide assignments omit "desktop" and "activity": assignments.apply
    // rejects desktop < 1 and empty activity strings with INVALID_ARG.
    const QString resolvedScreen = normalizeScreenId(screenName);
    const QJsonObject change{
        {QStringLiteral("screen"), resolvedScreen},
        {QStringLiteral("mode"), QString(Mode::Snapping)},
        {QStringLiteral("layout"), layoutId},
    };
    QPointer<IpcLayoutService> self(this);
    m_client->call(Target::Assignments, QLatin1StringView("apply"), QJsonArray{QJsonArray{change}, false}, this,
                   [self, resolvedScreen, layoutId](const PhosphorIpc::IpcReply& reply) {
                       if (!self || !reply.isError()) {
                           return;
                       }
                       const QString err = replyErrorText(reply);
                       qCWarning(lcEditor) << "assignLayoutToScreen: failed for layout" << layoutId << "to screen"
                                           << resolvedScreen << err;
                       Q_EMIT self->errorOccurred(PhosphorI18n::tr("Failed to assign layout to screen: %1").arg(err));
                   });
}

} // namespace PlasmaZones
