// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dragtracker.h"

#include "compositor/effectlogging.h"
#include "compositor/kwinhost.h"
#include "plasmazoneseffect/plasmazoneseffect.h"

#include <effect/effectwindow.h>
#include <window.h>

#include <QLoggingCategory>

namespace PlasmaZones {

using PhosphorCompositor::MoveResizeEdge;
using PhosphorCompositor::WindowId;
using PhosphorCompositor::WindowSnapshot;

DragTracker::DragTracker(PlasmaZonesEffect* effect, KWinHost* host, QObject* parent)
    : QObject(parent)
    , m_effect(effect)
    , m_host(host)
    , m_tracker(host, this)
{
    m_tracker.setWindowFilter([this](const WindowSnapshot& snap) {
        if (!m_effect || !m_host) {
            return false;
        }
        KWin::EffectWindow* ew = m_host->effectWindowFor(snap.id);
        return ew != nullptr && m_effect->shouldHandleWindow(ew);
    });

    m_tracker.setAnchorResolver([this](WindowId id) -> std::optional<QPointF> {
        if (!m_host) {
            return std::nullopt;
        }
        KWin::EffectWindow* ew = m_host->effectWindowFor(id);
        const KWin::Window* kw = ew ? ew->window() : nullptr;
        if (!kw) {
            return std::nullopt;
        }
        return QPointF(kw->interactiveMoveResizeAnchor());
    });
}

KWin::EffectWindow* DragTracker::draggedWindow() const
{
    if (!m_host) {
        return nullptr;
    }
    return m_host->effectWindowFor(m_tracker.draggedWindow());
}

bool DragTracker::isDraggingWindow(const KWin::EffectWindow* w) const
{
    if (!w || !m_host || !m_tracker.isDragging()) {
        return false;
    }
    const WindowId id = m_host->existingWindowIdFor(w);
    return id.isValid() && id == m_tracker.draggedWindow();
}

void DragTracker::handleWindowStartMoveResize(KWin::EffectWindow* w)
{
    if (!w || !m_host) {
        return;
    }
    const WindowId id = m_host->windowIdFor(w);
    if (!id.isValid()) {
        return;
    }
    m_tracker.setPointerButtonsHeld(m_effect && m_effect->m_currentMouseButtons != Qt::NoButton);
    // Stamp compositor move/resize state for every interactive gesture, but
    // only track pure user moves (not resizes or non-move gestures).
    const bool isResizeOrNonMove = w->isUserResize() || !w->isUserMove();
    m_tracker.onWindowMoveResizeStarted(id, isResizeOrNonMove, MoveResizeEdge::None);
}

void DragTracker::noteWiredWindowMoveState(KWin::EffectWindow* w)
{
    if (!w || !m_host || m_tracker.compositorMoveResizeActive()) {
        return;
    }
    if (w->isUserMove() || w->isUserResize()) {
        const WindowId id = m_host->windowIdFor(w);
        if (id.isValid()) {
            m_tracker.noteExistingMoveResize(id);
            qCInfo(lcEffect) << "Adopting in-flight interactive move at wiring time -" << w->windowClass();
        }
    }
}

void DragTracker::handleWindowFinishMoveResize(KWin::EffectWindow* w)
{
    if (!w || !m_host) {
        return;
    }
    const WindowId id = m_host->existingWindowIdFor(w);
    if (!id.isValid()) {
        return;
    }
    m_tracker.onWindowMoveResizeEnded(id, /*isResize=*/false);
}

void DragTracker::updateCursorPosition(const QPointF& cursorPos)
{
    m_tracker.updateCursorPosition(cursorPos);
}

void DragTracker::forceEnd(const QPointF& cursorPos)
{
    if (!m_tracker.isDragging()) {
        return;
    }
    qCInfo(lcEffect) << "Force-ending drag (button released)";
    m_tracker.forceEnd(cursorPos);
}

void DragTracker::handleWindowClosed(KWin::EffectWindow* window)
{
    if (!window || !m_host) {
        return;
    }
    const WindowId id = m_host->existingWindowIdFor(window);
    if (!id.isValid()) {
        return;
    }
    if (m_tracker.draggedWindow() == id) {
        qCInfo(lcEffect) << "Drag: window closed, canceled";
    }
    m_tracker.onWindowClosed(id);
}

void DragTracker::reset()
{
    m_tracker.reset();
}

void DragTracker::onDragStarted(WindowId window, const QString& stableId, const QRectF& frameGeometry)
{
    KWin::EffectWindow* ew = m_host ? m_host->effectWindowFor(window) : nullptr;
    if (ew) {
        qCInfo(lcEffect) << "Window move started -" << ew->windowClass();
    }
    Q_EMIT dragStarted(ew, stableId, frameGeometry);
}

void DragTracker::onDragMoved(const QString& stableId, const QPointF& cursorPos)
{
    Q_EMIT dragMoved(stableId, cursorPos);
}

void DragTracker::onDragStopped(WindowId window, const QString& stableId, bool cancelled)
{
    KWin::EffectWindow* ew = (window.isValid() && m_host) ? m_host->effectWindowFor(window) : nullptr;
    Q_EMIT dragStopped(ew, stableId, cancelled);
}

} // namespace PlasmaZones
