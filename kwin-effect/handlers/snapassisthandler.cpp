// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "snapassisthandler.h"
#include "compositor/kwinhost.h"
#include "compositor/snapassistthumbnailcapture.h"
#include "plasmazoneseffect/plasmazoneseffect.h"

#include <PhosphorEngine/SnapAssistSizing.h>

#include <effect/effectwindow.h>

#include <QUuid>
#include <QVector>

#include <algorithm>
#include <functional>

namespace PlasmaZones {

using namespace PhosphorCompositor;

SnapAssistHandler::SnapAssistHandler(PlasmaZonesEffect* effect, QObject* parent)
    : QObject(parent)
    , m_effect(effect)
    , m_shared(effect ? effect->host() : nullptr, effect ? effect->placementTransport() : nullptr)
{
    KWinHost* host = m_effect ? m_effect->host() : nullptr;
    m_shared.setWindowFilter([this, host](const WindowSnapshot& snap) {
        auto* ew = host ? host->effectWindowFor(snap.id) : nullptr;
        return ew && m_effect && m_effect->shouldHandleWindow(ew);
    });
    m_shared.setReadyCheck([this]() {
        return m_effect && m_effect->isDaemonReady("snap assist");
    });
    m_shared.setHandleResolver([host](const WindowSnapshot& snap) {
        auto* ew = host ? host->effectWindowFor(snap.id) : nullptr;
        return ew ? ew->internalId().toString() : QString();
    });
    m_shared.setBeforeShowHook([this](const QString&, const PhosphorProtocol::EmptyZoneList& emptyZones,
                                      const PhosphorProtocol::SnapAssistCandidateList& candidates, qreal outputScale) {
        captureCandidateThumbnails(emptyZones, candidates, outputScale);
    });
}

void SnapAssistHandler::showContinuationIfNeeded(const QString& screenId, const QString& requireSnappedWindowId)
{
    m_shared.showContinuationIfNeeded(screenId, requireSnappedWindowId);
}

void SnapAssistHandler::asyncShow(const QString& excludeWindowId, const QString& screenId,
                                  const PhosphorProtocol::EmptyZoneList& emptyZones,
                                  const QString& requireSnappedWindowId)
{
    m_shared.asyncShow(excludeWindowId, screenId, emptyZones, requireSnappedWindowId);
}

void SnapAssistHandler::captureCandidateThumbnails(const PhosphorProtocol::EmptyZoneList& emptyZones,
                                                   const PhosphorProtocol::SnapAssistCandidateList& candidates,
                                                   qreal outputScale)
{
    if (!m_capture) {
        m_capture = new SnapAssistThumbnailCapture(this);
        if (m_effect) {
            m_capture->setPlacementTransport(m_effect->placementTransport());
        }
        // The capture draws outside any paint pass, so the decoration fold
        // never runs for a candidate.
        m_capture->setCaptureDrawGuard([this](KWin::EffectWindow* w) {
            return m_effect ? m_effect->neutralisePresentForOutOfBandDraw(w) : std::function<void()>();
        });
    }

    int zoneMinAxis = 0;
    for (const auto& z : emptyZones) {
        zoneMinAxis = std::max(zoneMinAxis, std::min(z.width, z.height));
    }
    const int boxPx = PhosphorEngine::SnapAssist::thumbnailBoxPx(zoneMinAxis, int(candidates.size()), outputScale);
    QVector<SnapAssistThumbnailCapture::Candidate> captureList;
    captureList.reserve(candidates.size());
    for (const auto& c : candidates) {
        if (c.compositorHandle.isEmpty()) {
            continue;
        }
        const QUuid id(c.compositorHandle);
        if (id.isNull()) {
            continue;
        }
        captureList.append({id});
    }
    m_capture->captureCandidates(captureList, QSize(boxPx, boxPx));
}

void SnapAssistHandler::resetRecentlyPostedThumbnails()
{
    if (m_capture) {
        m_capture->resetRecentlyPosted();
        m_capture->rearmDmabufPath();
    }
}

void SnapAssistHandler::slotSnapAssistThumbnailCacheTrimmed()
{
    if (m_capture) {
        m_capture->resetRecentlyPosted();
    }
}

} // namespace PlasmaZones
