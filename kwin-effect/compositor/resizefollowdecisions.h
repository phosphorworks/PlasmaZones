// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QPointF>
#include <QRectF>
#include <QtGlobal>

/// The rules of the resize follow (resizefollow.h): which side of a resized
/// strip column each other column is on, and how far it moves so that it stays
/// beside the edge it faces. Header-only, so the rules are unit-testable
/// without a compositor (test_resize_follow).
namespace PlasmaZones::ResizeFollowDecisions {

/// How far an edge can be from another and still count as touching it, in
/// logical pixels. On a fractional scale the frames are rounded edge by edge,
/// so two columns with no gap between them can overlap by a pixel.
constexpr qreal kEdgeTolerancePx = 1.0;

/// An extent along the strip: the left and right edges of a frame on a
/// horizontal strip, the top and bottom edges on a vertical one.
struct Extent
{
    qreal low = 0.0;
    qreal high = 0.0;
};

inline Extent extentAlong(const QRectF& rect, bool vertical)
{
    return vertical ? Extent{rect.top(), rect.bottom()} : Extent{rect.left(), rect.right()};
}

/// A distance along the strip as a paint translation.
inline QPointF pointAlong(qreal along, bool vertical)
{
    return vertical ? QPointF(0.0, along) : QPointF(along, 0.0);
}

/// The side of the resized column that a strip window is on.
enum class Side : quint8 {
    None, ///< it overlaps the column: a tile stacked in the same column
    Low, ///< before the column: it faces the column's low edge
    High, ///< after the column: it faces the column's high edge
};

/// Which side of the resized window @p window is on, from both extents where
/// the resize started. A window that overlaps the column by more than the
/// rounding tolerance is a tile of the same column. Its size changes at the
/// release, which a paint offset cannot show, so it has no side.
inline Side sideOf(const Extent& window, const Extent& resizedStart)
{
    if (window.high <= resizedStart.low + kEdgeTolerancePx) {
        return Side::Low;
    }
    if (window.low >= resizedStart.high - kEdgeTolerancePx) {
        return Side::High;
    }
    return Side::None;
}

/// How far a window on @p side moves along the strip. It moves as far as the
/// edge it faces moved, from the start of the resize to the frame that the
/// client committed last. Thus the gap between them stays as configured. A one-edge
/// drag moves one edge, so only the columns past it move. The symmetric resize
/// of a centered column moves both edges, so the columns on both sides move
/// apart, or together when it shrinks.
inline qreal offsetAlong(Side side, const Extent& resizedStart, const Extent& resizedNow)
{
    switch (side) {
    case Side::Low:
        return resizedNow.low - resizedStart.low;
    case Side::High:
        return resizedNow.high - resizedStart.high;
    case Side::None:
        break;
    }
    return 0.0;
}

/// Whether KWin's request at the end of a resize is the frame where the resize
/// started, within the rounding tolerance on each edge. Escape ends a resize
/// that way, because KWin restores the start frame.
inline bool endsWhereItBegan(const QRectF& requested, const QRectF& start)
{
    if (!requested.isValid() || !start.isValid()) {
        return false;
    }
    return qAbs(requested.left() - start.left()) <= kEdgeTolerancePx
        && qAbs(requested.right() - start.right()) <= kEdgeTolerancePx
        && qAbs(requested.top() - start.top()) <= kEdgeTolerancePx
        && qAbs(requested.bottom() - start.bottom()) <= kEdgeTolerancePx;
}

} // namespace PlasmaZones::ResizeFollowDecisions
