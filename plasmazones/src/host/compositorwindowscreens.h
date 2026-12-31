// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIpc/IpcAccess.h>

#include <QHash>
#include <QJsonObject>
#include <QLatin1StringView>
#include <QList>
#include <QObject>
#include <QString>
#include <QtCore/qtclasshelpermacros.h>

namespace PlasmaZones {

/**
 * @brief Compositor-private IPC target storing authoritative per-window host screens.
 *
 * The KWin effect reports scroll-tracked and post-disconnect retained window
 * screens here before pruneStaleWindows() and whenever scroll tracking changes.
 * DaemonIpcServer wires screenForWindow() into WindowTracker::setWindowScreenResolver()
 * so WindowTracker resolves a scrolled column's true host monitor even when its
 * frame center lies over a neighboring output.
 *
 * Keyed by window instance ID so class mutations keep the same mapping.
 */
class CompositorWindowScreens : public QObject
{
    Q_OBJECT

public:
    static constexpr QLatin1StringView TargetName{"windowScreens"};

    explicit CompositorWindowScreens(QObject* parent = nullptr);
    ~CompositorWindowScreens() override = default;
    Q_DISABLE_COPY_MOVE(CompositorWindowScreens)

    /// Replace the entire map from a JSON object mapping windowId or instanceId to screenId.
    Q_INVOKABLE bool sync(const QJsonObject& screens);
    /// Set or clear (when @p screenId is empty) the authoritative screen for @p windowId.
    Q_INVOKABLE bool set(const QString& windowId, const QString& screenId);
    /// Remove any authoritative screen entry for @p windowId.
    Q_INVOKABLE bool remove(const QString& windowId);
    /// Clear all stored entries.
    Q_INVOKABLE bool clear();

    /// Look up the compositor-reported authoritative screen for @p windowId, or empty.
    [[nodiscard]] QString screenForWindow(const QString& windowId) const;
    [[nodiscard]] qsizetype size() const
    {
        return m_screensByInstance.size();
    }

    /// Remove a dead window instance (connected to WindowRegistry::windowDisappeared).
    void removeInstance(const QString& instanceId);
    /// Drop all entries (called when the compositor disconnects).
    void clearAll();

    [[nodiscard]] static QList<PhosphorIpc::IpcFunctionInfo> functionInfo();
    [[nodiscard]] static QList<PhosphorIpc::IpcEventInfo> eventInfo();

private:
    QHash<QString, QString> m_screensByInstance;
};

} // namespace PlasmaZones
