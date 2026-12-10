// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The symmetric resize of a strip column that the strip centers after a
// resize. When the user drags one edge, the other edge moves by the same
// distance in the other direction during the drag, so the client gets its
// true size in each configure, and the window is already where the relayout
// puts it when the button is released. The engine decides which columns
// (ScrollEngine::centeredResizeSpan), and PhosphorEngine::CenteredResize
// does the math. This file is the KWin side.
//
// KWin's interactive resize computes each step from the start frame and the
// cursor, and keeps the edge that the user does not drag
// (Window::nextInteractiveResizeGeometry). The start frame is KWin's request
// when the resize starts, kept in the resize hold. The step handler moves the
// frame with Window::moveResize. KWin sends one configure for the step, with
// the last size (the configure is scheduled for when the event loop is idle),
// and the next step starts from the start frame again, so the mirror is
// applied on each step. The release keeps moveResizeGeometry(), so the
// symmetric frame is what the resize hold drains. Escape restores the start
// frame. KWin 6.7 and 6.8 behave the same in each of these steps.
//
// Limit: KWin places each commit of a client during a resize by the gravity
// of the dragged edge (XdgSurfaceWindow's configure gravity), which an effect
// cannot set. A client that commits a size other than the one it was sent (a
// terminal that sizes to whole character cells) keeps the edge that the user
// did not drag, so it is off center during the drag by half the difference,
// and the relayout moves it by that much at the release.

#include "plasmazoneseffect.h"
#include "tilinghandler/tilinghandler.h"

#include <PhosphorEngine/CenteredResize.h>
#include <PhosphorProtocol/ClientHelpers.h>
#include <PhosphorProtocol/ServiceConstants.h>

#include <effect/effecthandler.h>
#include <window.h>

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QPointer>

#include <cmath>

namespace PlasmaZones {

void PlasmaZonesEffect::requestCenteredResizeSpan(KWin::EffectWindow* w)
{
    // Only a strip holds a column that it centers, so a resize on a desktop
    // with no strip sends nothing.
    if (!w || !m_daemonGate.serviceRegistered || !m_tilingHandler->hasScrollingScreens()) {
        return;
    }
    // An X11 window resizes with _NET_WM_SYNC_REQUEST: KWin sends its step
    // size with a sync request and drops the pointer motion until the client
    // answers it (X11Window::doInteractiveResizeSync). A second moveResize
    // from the step handler goes around that request, so the client could
    // answer the one-sided size. It keeps the one-edge resize, and the strip
    // centers it after the release.
    if (!w->isWaylandClient()) {
        return;
    }
    const QString windowId = getWindowId(w);
    if (windowId.isEmpty()) {
        return;
    }
    KWin::Window* const kw = w->window();
    if (!kw) {
        return;
    }
    m_resizeHold.centeredStart = QRectF(kw->moveResizeGeometry());
    const quint64 generation = m_resizeHold.generation;
    auto* watcher = new QDBusPendingCallWatcher(
        PhosphorProtocol::ClientHelpers::asyncCall(PhosphorProtocol::Service::Interface::Scrolling,
                                                   QStringLiteral("centeredResizeSpan"), {windowId}),
        this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, safeW = QPointer<KWin::EffectWindow>(w), generation](QDBusPendingCallWatcher* pw) {
                pw->deleteLater();
                const QDBusPendingReply<QVariantMap> reply = *pw;
                // The answer is for this resize only: a newer resize, or the
                // end of this one, makes it stale.
                if (!safeW || m_resizeHold.window != safeW || m_resizeHold.generation != generation
                    || m_resizeHold.finished || !reply.isValid()) {
                    return;
                }
                m_resizeHold.centeredSpan = PhosphorEngine::CenteredResize::fromVariantMap(reply.value());
                if (!m_resizeHold.centeredSpan.isValid()) {
                    return;
                }
                qCDebug(lcEffect) << "Centered resize of" << getWindowId(safeW) << "in span"
                                  << m_resizeHold.centeredSpan.low << m_resizeHold.centeredSpan.extent
                                  << (m_resizeHold.centeredSpan.vertical ? "vertical" : "horizontal");
                // The steps before the answer were one-sided: KWin's request
                // still is the last of them, so it is mirrored now.
                if (KWin::Window* const kw = safeW->window(); kw && kw->isInteractiveResize()) {
                    applyCenteredResizeStep(safeW, QRectF(kw->moveResizeGeometry()));
                }
            });
}

void PlasmaZonesEffect::applyCenteredResizeStep(KWin::EffectWindow* w, const QRectF& stepped)
{
    KWin::Window* const kw = w ? w->window() : nullptr;
    if (!kw || !kw->isInteractiveResize() || !stepped.isValid()) {
        return;
    }
    const PhosphorEngine::CenteredResize::Span span = m_resizeHold.centeredSpan;
    const QRectF start = m_resizeHold.centeredStart;
    if (!start.isValid()) {
        return;
    }
    // The frame's own limits, from the client's minimum and maximum size.
    // KWin clamps only the one-sided size it proposes, so the mirrored size
    // is clamped here.
    const QSizeF minFrame = kw->constrainFrameSize(QSizeF(1, 1));
    const qreal hugeExtent = qreal(span.extent) * 4;
    const QSizeF maxFrame = kw->constrainFrameSize(QSizeF(hugeExtent, hugeExtent));
    // Along the strip only: the extent across it stays KWin's, from the step.
    // A drag of both edges along the strip (a corner of a vertical strip's
    // column, say) or of neither has no symmetric extent and is left as KWin
    // made it.
    QRectF mirrored = stepped;
    if (span.vertical) {
        const auto extent = PhosphorEngine::CenteredResize::symmetricExtent(
            start.y(), start.height(), stepped.y(), stepped.height(), minFrame.height(),
            maxFrame.height() < hugeExtent ? maxFrame.height() : 0, span);
        if (!extent) {
            return;
        }
        mirrored.setY(extent->low);
        mirrored.setHeight(extent->size);
    } else {
        const auto extent = PhosphorEngine::CenteredResize::symmetricExtent(
            start.x(), start.width(), stepped.x(), stepped.width(), minFrame.width(),
            maxFrame.width() < hugeExtent ? maxFrame.width() : 0, span);
        if (!extent) {
            return;
        }
        mirrored.setX(extent->low);
        mirrored.setWidth(extent->size);
    }
    if (mirrored == stepped) {
        return;
    }
    kw->moveResize(mirrored);
}

} // namespace PlasmaZones
