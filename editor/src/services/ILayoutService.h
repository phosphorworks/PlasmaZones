// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>

#include <functional>

namespace PlasmaZones {

/**
 * @brief Asynchronous interface for layout persistence operations
 *
 * Abstracts layout loading and saving to support different backends
 * (placement IPC, test stubs, etc.) without blocking the GUI thread.
 */
class ILayoutService : public QObject
{
    Q_OBJECT

public:
    using LoadCallback = std::function<void(const QString& jsonLayout)>;
    using CreateCallback = std::function<void(const QString& layoutId)>;
    using UpdateCallback = std::function<void(bool success)>;
    using ScreenLayoutCallback = std::function<void(const QString& layoutId)>;

    explicit ILayoutService(QObject* parent = nullptr)
        : QObject(parent)
    {
    }
    ~ILayoutService() override = default;

    /**
     * @brief Loads a layout by ID asynchronously
     * @param layoutId The unique identifier of the layout
     * @param context Optional receiver context; callback is skipped if destroyed
     * @param callback Invoked with the layout JSON string, or empty on failure
     */
    virtual void loadLayout(const QString& layoutId, const QObject* context, LoadCallback callback) = 0;

    /**
     * @brief Creates a new layout from JSON asynchronously
     * @param jsonLayout JSON string representation of the layout
     * @param context Optional receiver context; callback is skipped if destroyed
     * @param callback Invoked with the created layout ID, or empty on failure
     */
    virtual void createLayout(const QString& jsonLayout, const QObject* context, CreateCallback callback) = 0;

    /**
     * @brief Updates an existing layout with JSON asynchronously
     * @param jsonLayout JSON string representation of the layout
     * @param context Optional receiver context; callback is skipped if destroyed
     * @param callback Invoked with true on success, false on failure
     */
    virtual void updateLayout(const QString& jsonLayout, const QObject* context, UpdateCallback callback) = 0;

    /**
     * @brief Gets the layout ID explicitly assigned to a screen asynchronously
     * @param screenName The screen/monitor identifier
     * @param context Optional receiver context; callback is skipped if destroyed
     * @param callback Invoked with the layout ID, or empty if no snapping layout is assigned
     */
    virtual void getLayoutIdForScreen(const QString& screenName, const QObject* context,
                                      ScreenLayoutCallback callback) = 0;

    /**
     * @brief Assigns a layout to a screen asynchronously
     * @param screenName The screen/monitor identifier
     * @param layoutId The layout ID to assign
     */
    virtual void assignLayoutToScreen(const QString& screenName, const QString& layoutId) = 0;

Q_SIGNALS:
    /**
     * @brief Emitted when a layout operation fails
     * @param error Error message describing what went wrong
     */
    void errorOccurred(const QString& error);
};

} // namespace PlasmaZones
