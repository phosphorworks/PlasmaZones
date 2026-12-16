// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QPointF>
#include <QRect>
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

/// The view travel that the relayout after an interactive resize still has
/// to show, for a strip batch whose view travel is @p viewDelta (the strip's
/// signed travel along its axis: each frame of the strip moves by minus that
/// much). The resized window is where the drag left it (@p resizedSeen), and
/// the batch places it at @p resizedTarget.
///
/// The drag can already show the travel. The symmetric resize of a column
/// that the strip centers (centered_resize.cpp) moves both edges, so the
/// window is at its centered place at the release, and the follow paints the
/// other columns where the relayout puts them. The batch still carries the
/// centering as view travel. A view leg for it would add an offset that the
/// residual legs of the columns then take back. The paint stays still, but
/// a strip shader pack on the view leg draws the strip as if it moved.
///
/// So the view moves only as far as the resized window still has to go: the
/// leg of the resized window is then empty, and every column moves on from
/// where it is painted. A one-edge resize that the strip centers after the
/// release keeps its whole travel. A batch with no view travel keeps none.
/// A travel within the rounding tolerance is none: on a fractional scale the
/// frame of the drag and the target can differ by a pixel, and a view leg for
/// that pixel would still arm a strip shader pack.
inline int unshownViewTravel(int viewDelta, const QRectF& resizedSeen, const QRect& resizedTarget, bool vertical)
{
    if (viewDelta == 0) {
        return 0;
    }
    const int travel =
        vertical ? qRound(resizedSeen.y()) - resizedTarget.y() : qRound(resizedSeen.x()) - resizedTarget.x();
    return qAbs(travel) <= kEdgeTolerancePx ? 0 : travel;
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
