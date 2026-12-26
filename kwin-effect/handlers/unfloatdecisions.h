// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIdentity/WindowId.h>

#include <QHash>
#include <QRectF>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <optional>

/// What the daemon did with the unfloat that ends a minimize, header-only so
/// that the rule is unit-testable without a compositor (same pattern as
/// instantrestoredecisions.h). PlasmaZonesEffect::queryUnfloatResult asks the
/// daemon.
namespace PlasmaZones::UnfloatDecisions {

enum class Result {
    Ended, ///< The window does not float.
    Kept, ///< The window floats, and not for the minimize: the user floats it here, or tiling has no room. No retry
          ///< helps, and tiling takes the window back by itself when it has room.
    Refused, ///< The float of the minimize is still there, or the daemon gave no answer. A retry can end it.
};

/// @p isFloating is the answer about the window, and @p otherFloats the list of
/// the floats that no minimize made. Each is empty when no answer came. The
/// daemon keeps the first class of a window, so only the instance counts.
inline Result resultOf(const QString& windowId, std::optional<bool> isFloating,
                       const std::optional<QStringList>& otherFloats)
{
    if (!isFloating) {
        return Result::Refused;
    }
    if (!*isFloating) {
        return Result::Ended;
    }
    const bool isListed = otherFloats && std::ranges::any_of(*otherFloats, [&windowId](const QString& other) {
                              return PhosphorIdentity::WindowId::sameWindowInstance(other, windowId);
                          });
    return isListed ? Result::Kept : Result::Refused;
}

/// The frame that a tile or a zone gave a window before its minimize. The window
/// can float when it is restored and still stand there. That frame is never its
/// free position. A place that gives a minimized window its free size ends the note.
class ManagedFrames
{
public:
    void note(const QString& windowId, const QRectF& frame)
    {
        m_frames.insert(windowId, frame.toRect());
    }
    /// The window is restored. KWin can have moved it to another output.
    void follow(const QString& windowId, const QRectF& frame)
    {
        if (const auto it = m_frames.find(windowId); it != m_frames.end()) {
            *it = frame.toRect();
        }
    }
    /// The user moved the window, or minimizes it again.
    void forgetIfLeft(const QString& windowId, const QRectF& frame)
    {
        if (!holds(windowId, frame)) {
            m_frames.remove(windowId);
        }
    }
    void forget(const QString& windowId)
    {
        m_frames.remove(windowId);
    }
    bool holds(const QString& windowId, const QRectF& frame) const
    {
        const auto it = m_frames.constFind(windowId);
        return it != m_frames.cend() && *it == frame.toRect();
    }

private:
    QHash<QString, QRect> m_frames;
};

} // namespace PlasmaZones::UnfloatDecisions
