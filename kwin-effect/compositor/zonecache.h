// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIdentity/WindowId.h>

#include <QHash>
#include <QString>

namespace PlasmaZones {

/**
 * @brief Local snap-zone state cache for the KWin effect.
 *
 * Maps a window to the snap-zone UUID it occupies, keyed by the stable
 * instanceId so a mid-session appId rename keeps the zone entry resolvable.
 */
class ZoneCache
{
public:
    /// Return the snap-zone UUID for @p windowId, or empty when unsnapped.
    QString zoneForWindow(const QString& windowId) const
    {
        return m_byInstance.value(::PhosphorIdentity::WindowId::extractInstanceId(windowId));
    }

    /// Return true when @p windowId has a non-empty snap-zone entry.
    bool isSnapped(const QString& windowId) const
    {
        return !zoneForWindow(windowId).isEmpty();
    }

    /// Record @p windowId's snap zone. An empty @p zoneId removes the entry.
    /// Return true when the stored zone changes.
    bool setZone(const QString& windowId, const QString& zoneId)
    {
        const QString instanceId = ::PhosphorIdentity::WindowId::extractInstanceId(windowId);
        if (instanceId.isEmpty()) {
            return false;
        }
        if (zoneId.isEmpty()) {
            return m_byInstance.remove(instanceId) > 0;
        }
        const auto it = m_byInstance.constFind(instanceId);
        if (it != m_byInstance.constEnd() && it.value() == zoneId) {
            return false;
        }
        m_byInstance.insert(instanceId, zoneId);
        return true;
    }

    /// Remove @p windowId's entry. Return true when an entry was removed.
    bool remove(const QString& windowId)
    {
        return m_byInstance.remove(::PhosphorIdentity::WindowId::extractInstanceId(windowId)) > 0;
    }

    void clear()
    {
        m_byInstance.clear();
    }

    int size() const
    {
        return m_byInstance.size();
    }

private:
    QHash<QString, QString> m_byInstance; ///< Stable instanceId to snap-zone UUID
};

} // namespace PlasmaZones
