// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "windowanimator.h"

#include "compositor/effectlogging.h"
#include "plasmazoneseffect/shader_internal.h"

#include <PhosphorAnimation/Curve.h>

#include <effect/effect.h>
#include <effect/effecthandler.h>
#include <effect/effectwindow.h>

#include <QLoggingCategory>

#include <cmath>
#include <utility>

namespace PlasmaZones {

void WindowAnimator::setOutputClockResolver(OutputClockResolver resolver)
{
    m_outputClockResolver = std::move(resolver);
}

void WindowAnimator::setOnAnimationCompleteCallback(AnimationCompleteCallback callback)
{
    m_onAnimationCompleteCallback = std::move(callback);
}

void WindowAnimator::setEnabled(bool enabled)
{
    if (isEnabled() == enabled) {
        return;
    }
    PhosphorAnimation::AnimationController<KWin::EffectWindow*>::setEnabled(enabled);
    if (!enabled && hasActiveAnimations()) {
        // Reap in-flight animations on disable so stale trajectories cannot
        // override immediate geometry commits. Uses onAnimationReaped rather
        // than m_onAnimationCompleteCallback because setEnabled() fires outside
        // a GL paint pass.
        reapAllAnimations();
    }
}

void WindowAnimator::setDuration(qreal ms)
{
    PhosphorAnimation::Profile p = profile();
    if (!std::isfinite(ms) || ms <= 0.0) {
        p.duration.reset();
    } else {
        p.duration = qMin(ms, kMaxDurationMs);
    }
    setProfile(p);
}

bool WindowAnimator::startAnimation(KWin::EffectWindow* handle, const QRectF& oldFrame, const QRectF& newFrame,
                                    const PhosphorAnimation::Profile* profileOverride)
{
    if (profileOverride) {
        PhosphorAnimation::Profile normalized = *profileOverride;
        if (normalized.duration && (!std::isfinite(*normalized.duration) || *normalized.duration <= 0.0)) {
            normalized.duration.reset();
        }
        return PhosphorAnimation::AnimationController<KWin::EffectWindow*>::startAnimation(handle, oldFrame, newFrame,
                                                                                           &normalized);
    }
    return PhosphorAnimation::AnimationController<KWin::EffectWindow*>::startAnimation(handle, oldFrame, newFrame);
}

void WindowAnimator::applyTransform(KWin::EffectWindow* window, KWin::WindowPaintData& data) const
{
    if (!window || window->isDeleted()) {
        return;
    }

    const PhosphorAnimation::AnimatedValue<QRectF>* anim = animationFor(window);
    if (!anim || !anim->isAnimating()) {
        return;
    }

    const QRectF current = anim->value();

    // Translate only. KWin has already committed the final geometry, so scaling
    // the finished content into an intermediate rect would stretch and settle.
    const QPointF desiredPos = current.topLeft();
    const QPointF actualPos = window->frameGeometry().topLeft();
    data += (desiredPos - actualPos);
}

void WindowAnimator::onAnimationStarted(KWin::EffectWindow* window,
                                        const PhosphorAnimation::AnimatedValue<QRectF>& anim)
{
    if (window) {
        window->addRepaintFull();
    }
    qCDebug(lcEffect) << "Started animation from" << anim.from() << "to" << anim.to()
                      << "duration:" << anim.spec().profile.effectiveDuration();
}

void WindowAnimator::onAnimationComplete(KWin::EffectWindow* window,
                                         const PhosphorAnimation::AnimatedValue<QRectF>& anim)
{
    qCDebug(lcEffect) << "Window snap animation complete:" << static_cast<const void*>(window)
                      << "target:" << anim.to();
    if (m_onAnimationCompleteCallback) {
        m_onAnimationCompleteCallback(window);
    }
}

void WindowAnimator::onAnimationReplaced(KWin::EffectWindow* window,
                                         const PhosphorAnimation::AnimatedValue<QRectF>& displaced)
{
    const QRectF bounds = displaced.value().marginsAdded(expandedPadding(window, displaced));
    if (bounds.isValid()) {
        onRepaintNeeded(window, bounds);
    }
    qCDebug(lcEffect) << "Window snap animation replaced:" << static_cast<const void*>(window)
                      << "displaced-from:" << displaced.from() << "displaced-to:" << displaced.to();
}

void WindowAnimator::onAnimationRetargeted(KWin::EffectWindow* window,
                                           const PhosphorAnimation::AnimatedValue<QRectF>& anim)
{
    qCDebug(lcEffect) << "Window snap animation retargeted:" << static_cast<const void*>(window)
                      << "new-from:" << anim.from() << "new-to:" << anim.to();
}

void WindowAnimator::onAnimationReaped(KWin::EffectWindow* window, const PhosphorAnimation::AnimatedValue<QRectF>& anim)
{
    qCDebug(lcEffect) << "Window snap animation reaped:" << static_cast<const void*>(window) << "target:" << anim.to();
}

void WindowAnimator::onAnimationAbandoned(KWin::EffectWindow* window,
                                          const PhosphorAnimation::AnimatedValue<QRectF>& anim)
{
    qCDebug(lcEffect) << "Window snap animation abandoned (handle invalidated):" << static_cast<const void*>(window)
                      << "target:" << anim.to();
}

void WindowAnimator::onRepaintNeeded(KWin::EffectWindow*, const QRectF& bounds) const
{
    if (bounds.isValid() && KWin::effects) {
        KWin::effects->addRepaint(KWin::Rect(bounds.toAlignedRect()));
    }
}

bool WindowAnimator::isHandleValid(KWin::EffectWindow* window) const
{
    return window && !window->isDeleted();
}

QMarginsF WindowAnimator::expandedPadding(KWin::EffectWindow* window,
                                          const PhosphorAnimation::AnimatedValue<QRectF>& anim) const
{
    const QRectF expanded = (window && !window->isDeleted()) ? QRectF(window->expandedGeometry()) : anim.to();

    const QRectF frameGeo = anim.to();
    QMarginsF margins(qMax(0.0, frameGeo.x() - expanded.x()), qMax(0.0, frameGeo.y() - expanded.y()),
                      qMax(0.0, expanded.right() - frameGeo.right()), qMax(0.0, expanded.bottom() - frameGeo.bottom()));

    // Cover what applyTransform draws: the window translates at its final size
    // along the sweep, so a morph moving into a larger rect can overrun
    // anim.bounds() by (finalExtent - minExtent).
    const QSizeF finalSize = (window && !window->isDeleted()) ? window->frameGeometry().size() : anim.to().size();
    const qreal minWidth = qMin(anim.from().width(), anim.to().width());
    const qreal minHeight = qMin(anim.from().height(), anim.to().height());
    margins.setRight(margins.right() + qMax(0.0, finalSize.width() - minWidth));
    margins.setBottom(margins.bottom() + qMax(0.0, finalSize.height() - minHeight));
    return margins;
}

PhosphorAnimation::IMotionClock* WindowAnimator::clockForHandle(KWin::EffectWindow* window) const
{
    if (m_outputClockResolver && window && !window->isDeleted()) {
        if (auto* clk = m_outputClockResolver(window->screen())) {
            return clk;
        }
    }
    return clock();
}

std::optional<int> WindowAnimator::resolveMaxLifetimeMs(const PhosphorAnimation::Profile& p) const
{
    return ShaderInternal::resolveTransitionLifetimeMs(qRound(p.effectiveDuration()), p.curve.get());
}

} // namespace PlasmaZones
