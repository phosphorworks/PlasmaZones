// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/compositorwindowscreens.h"

#include <PhosphorIdentity/WindowId.h>
#include <PhosphorIpc/IpcProtocol.h>

#include <QJsonValue>

#include <utility>

namespace PlasmaZones {

CompositorWindowScreens::CompositorWindowScreens(QObject* parent)
    : QObject(parent)
{
}

bool CompositorWindowScreens::sync(const QJsonObject& screens)
{
    QHash<QString, QString> next;
    next.reserve(screens.size());
    for (auto it = screens.constBegin(); it != screens.constEnd(); ++it) {
        if (!it.value().isString()) {
            continue;
        }
        const QString instanceId = PhosphorIdentity::WindowId::extractInstanceId(it.key());
        const QString screenId = it.value().toString();
        if (!instanceId.isEmpty() && !screenId.isEmpty()) {
            next.insert(instanceId, screenId);
        }
    }
    m_screensByInstance = std::move(next);
    return true;
}

bool CompositorWindowScreens::set(const QString& windowId, const QString& screenId)
{
    const QString instanceId = PhosphorIdentity::WindowId::extractInstanceId(windowId);
    if (instanceId.isEmpty()) {
        return false;
    }
    if (screenId.isEmpty()) {
        m_screensByInstance.remove(instanceId);
    } else {
        m_screensByInstance.insert(instanceId, screenId);
    }
    return true;
}

bool CompositorWindowScreens::remove(const QString& windowId)
{
    const QString instanceId = PhosphorIdentity::WindowId::extractInstanceId(windowId);
    if (instanceId.isEmpty()) {
        return false;
    }
    m_screensByInstance.remove(instanceId);
    return true;
}

bool CompositorWindowScreens::clear()
{
    m_screensByInstance.clear();
    return true;
}

QString CompositorWindowScreens::screenForWindow(const QString& windowId) const
{
    if (windowId.isEmpty() || m_screensByInstance.isEmpty()) {
        return {};
    }
    const QString instanceId = PhosphorIdentity::WindowId::extractInstanceId(windowId);
    if (instanceId.isEmpty()) {
        return {};
    }
    return m_screensByInstance.value(instanceId);
}

void CompositorWindowScreens::removeInstance(const QString& instanceId)
{
    if (!instanceId.isEmpty()) {
        m_screensByInstance.remove(instanceId);
    }
}

void CompositorWindowScreens::clearAll()
{
    m_screensByInstance.clear();
}

QList<PhosphorIpc::IpcFunctionInfo> CompositorWindowScreens::functionInfo()
{
    using PhosphorIpc::IpcArgumentInfo;
    using PhosphorIpc::IpcErrorInfo;
    using PhosphorIpc::IpcFunctionInfo;
    using PhosphorIpc::IpcLockClass;
    using PhosphorIpc::IpcResultInfo;

    const IpcErrorInfo denied{QString::fromLatin1(PhosphorIpc::ErrorCode::AccessDenied),
                              QStringLiteral("The caller is not the compositor.")};

    return {
        IpcFunctionInfo{.name = QStringLiteral("sync"),
                        .lockClass = IpcLockClass::Allowed,
                        .description = QStringLiteral("Replaces all compositor-reported window screen entries."),
                        .arguments = {IpcArgumentInfo{
                            .name = QStringLiteral("screens"),
                            .description = QStringLiteral("Map of window IDs or instance IDs to effective screen IDs."),
                            .type = QStringLiteral("object")}},
                        .result = IpcResultInfo{.description = QStringLiteral("True when the map is updated."),
                                                .type = QStringLiteral("boolean")},
                        .errors = {denied}},
        IpcFunctionInfo{
            .name = QStringLiteral("set"),
            .lockClass = IpcLockClass::Allowed,
            .description = QStringLiteral("Sets or clears the compositor-reported screen for one window."),
            .arguments = {IpcArgumentInfo{.name = QStringLiteral("windowId"),
                                          .description = QStringLiteral("Window ID or instance ID."),
                                          .type = QStringLiteral("string")},
                          IpcArgumentInfo{.name = QStringLiteral("screenId"),
                                          .description = QStringLiteral("Effective screen ID, or empty to remove."),
                                          .type = QStringLiteral("string")}},
            .result = IpcResultInfo{.description = QStringLiteral("True when the window ID is valid."),
                                    .type = QStringLiteral("boolean")},
            .errors = {denied}},
        IpcFunctionInfo{.name = QStringLiteral("remove"),
                        .lockClass = IpcLockClass::Allowed,
                        .description = QStringLiteral("Removes the compositor-reported screen for one window."),
                        .arguments = {IpcArgumentInfo{.name = QStringLiteral("windowId"),
                                                      .description = QStringLiteral("Window ID or instance ID."),
                                                      .type = QStringLiteral("string")}},
                        .result = IpcResultInfo{.description = QStringLiteral("True when the window ID is valid."),
                                                .type = QStringLiteral("boolean")},
                        .errors = {denied}},
        IpcFunctionInfo{.name = QStringLiteral("clear"),
                        .lockClass = IpcLockClass::Allowed,
                        .description = QStringLiteral("Removes all compositor-reported window screen entries."),
                        .result = IpcResultInfo{.description = QStringLiteral("True when cleared."),
                                                .type = QStringLiteral("boolean")},
                        .errors = {denied}},
    };
}

QList<PhosphorIpc::IpcEventInfo> CompositorWindowScreens::eventInfo()
{
    return {};
}

} // namespace PlasmaZones
