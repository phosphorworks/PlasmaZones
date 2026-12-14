// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorCompositor/PlacementDragTracker.h>

#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QString>

namespace KWin {
class EffectWindow;
}

namespace PlasmaZones {

class KWinHost;
class PlasmaZonesEffect;

/**
 * @brief Thin KWin adapter over PhosphorCompositor::PlacementDragTracker.
 *
 * Translates KWin::EffectWindow* events to generational WindowId handles on
 * KWinHost. Delegates drag tracking, throttling, grab-point, and revert logic
 * to PlacementDragTracker, and re-emits Qt signals for effect consumers.
 */
class DragTracker : public QObject, private PhosphorCompositor::IPlacementDragObserver
{
    Q_OBJECT

public:
    explicit DragTracker(PlasmaZonesEffect* effect, KWinHost* host, QObject* parent = nullptr);

    // State queries
    bool isDragging() const
    {
        return m_tracker.isDragging();
    }

    // The COMPOSITOR's interactive move/resize state, not this tracker's
    // shadow of it. Consumers that must not steal input from KWin's move
    // filter (the scroll tab pill interception) gate on this IN ADDITION to
    // isDragging().
    bool compositorMoveResizeActive() const
    {
        return m_tracker.compositorMoveResizeActive();
    }

    KWin::EffectWindow* draggedWindow() const;

    /// True when @p w is the currently dragged window, including during
    /// windowClosed when KWin has already marked the window deleted.
    bool isDraggingWindow(const KWin::EffectWindow* w) const;

    QString draggedWindowId() const
    {
        return m_tracker.draggedStableId();
    }

    QPointF lastCursorPos() const
    {
        return m_tracker.lastCursorPos();
    }

    /// True when the drag began with a pointer button held. KWin's keyboard
    /// move (Window Move) holds none, and neither does a touch drag (F1010).
    bool pointerDrag() const
    {
        return m_tracker.pointerDrag();
    }

    /// Effective drag point: pointer once moved, else carried grab anchor (F774).
    QPointF dragPoint() const
    {
        return m_tracker.dragPoint();
    }

    // Event-driven drag start/end detection via KWin's per-window signals.
    void handleWindowStartMoveResize(KWin::EffectWindow* w);
    void handleWindowFinishMoveResize(KWin::EffectWindow* w);

    // Seed compositor move/resize state for a window already moving at wiring time.
    void noteWiredWindowMoveState(KWin::EffectWindow* w);

    // Event-driven cursor position update during drag (throttled ~30 Hz).
    void updateCursorPosition(const QPointF& cursorPos);

    // Force-end drag immediately when primary mouse button is released.
    void forceEnd(const QPointF& cursorPos);

    // Called when window is closed during drag.
    void handleWindowClosed(KWin::EffectWindow* window);

    // Silent reset (teardown / compositor-loss only).
    void reset();

Q_SIGNALS:
    void dragStarted(KWin::EffectWindow* window, const QString& windowId, const QRectF& geometry);
    void dragMoved(const QString& windowId, const QPointF& cursorPos);
    void dragStopped(KWin::EffectWindow* window, const QString& windowId, bool cancelled);

private:
    void onDragStarted(PhosphorCompositor::WindowId window, const QString& stableId,
                       const QRectF& frameGeometry) override;
    void onDragMoved(const QString& stableId, const QPointF& cursorPos) override;
    void onDragStopped(PhosphorCompositor::WindowId window, const QString& stableId, bool cancelled) override;

    PlasmaZonesEffect* m_effect;
    KWinHost* m_host;
    PhosphorCompositor::PlacementDragTracker m_tracker;
};

} // namespace PlasmaZones
