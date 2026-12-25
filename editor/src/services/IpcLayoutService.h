// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ILayoutService.h"

#include <QPointer>

namespace PlasmaZones {

class EditorIpcClient;

/**
 * @brief Asynchronous placement-IPC implementation of ILayoutService
 *
 * Communicates with the placement host over PhosphorPlacementIpc (`layouts.*`
 * and `assignments.*`) through a borrowed EditorIpcClient. Never blocks the
 * GUI thread.
 */
class IpcLayoutService : public ILayoutService
{
    Q_OBJECT

public:
    explicit IpcLayoutService(EditorIpcClient* client, QObject* parent = nullptr);
    ~IpcLayoutService() override = default;

    void loadLayout(const QString& layoutId, const QObject* context, LoadCallback callback) override;
    void createLayout(const QString& jsonLayout, const QObject* context, CreateCallback callback) override;
    void updateLayout(const QString& jsonLayout, const QObject* context, UpdateCallback callback) override;
    void getLayoutIdForScreen(const QString& screenName, const QObject* context,
                              ScreenLayoutCallback callback) override;
    void assignLayoutToScreen(const QString& screenName, const QString& layoutId) override;

private:
    QPointer<EditorIpcClient> m_client;
};

} // namespace PlasmaZones
