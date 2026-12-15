// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIdentity/WindowId.h>

#include <QSet>
#include <QString>

namespace PlasmaZones {

/**
 * @brief Local floating window state cache for the KWin effect.
 *
 * Tracks which windows are floating across two keyspaces:
 * - Instance floats are keyed by the stable instanceId, so a mid-session
 *   appId rename does not drop a window's floating state.
 * - App-wide floats (bare appId) match every instance of that app via the
 *   fallback check in isFloating().
 *
 * Unfloating a composite windowId removes both its instanceId entry and its
 * bare appId entry to match WindowTrackingService::setFloating.
 */
class FloatingCache
{
public:
    bool isFloating(const QString& windowId) const
    {
        if (m_byInstance.contains(::PhosphorIdentity::WindowId::extractInstanceId(windowId))) {
            return true;
        }
        return m_byAppId.contains(::PhosphorIdentity::WindowId::extractAppId(windowId));
    }

    /// Set @p windowId's floating state. Return true when the stored set changes.
    bool setFloating(const QString& windowId, bool floating)
    {
        const QString appId = ::PhosphorIdentity::WindowId::extractAppId(windowId);
        const bool isComposite = (appId != windowId);
        if (isComposite) {
            const QString instanceId = ::PhosphorIdentity::WindowId::extractInstanceId(windowId);
            if (instanceId.isEmpty()) {
                return false;
            }
            if (floating) {
                if (m_byInstance.contains(instanceId)) {
                    return false;
                }
                m_byInstance.insert(instanceId);
                return true;
            }
            const bool removedInstance = m_byInstance.remove(instanceId);
            const bool removedAppId = m_byAppId.remove(appId);
            return removedInstance || removedAppId;
        }
        if (windowId.isEmpty()) {
            return false;
        }
        if (floating) {
            if (m_byAppId.contains(windowId)) {
                return false;
            }
            m_byAppId.insert(windowId);
            return true;
        }
        return m_byAppId.remove(windowId);
    }

    void clear()
    {
        m_byInstance.clear();
        m_byAppId.clear();
    }

    int size() const
    {
        return m_byInstance.size() + m_byAppId.size();
    }

    bool insert(const QString& windowId)
    {
        return setFloating(windowId, true);
    }

    bool remove(const QString& windowId)
    {
        return setFloating(windowId, false);
    }

private:
    QSet<QString> m_byInstance; ///< Instance floats, keyed by stable instanceId
    QSet<QString> m_byAppId; ///< App-wide floats, keyed by appId
};

} // namespace PlasmaZones
