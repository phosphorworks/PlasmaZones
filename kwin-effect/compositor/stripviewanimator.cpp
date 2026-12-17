// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "stripviewanimator.h"

#include <PhosphorAnimation/Curve.h>

#include <cmath>
#include <utility>

namespace PlasmaZones {

void StripViewAnimator::setOutputClockResolver(OutputClockResolver resolver)
{
    m_outputClockResolver = std::move(resolver);
}

void StripViewAnimator::setRepaintRequest(RepaintRequest request)
{
    m_repaintRequest = std::move(request);
}

void StripViewAnimator::setEnabled(bool enabled)
{
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    if (!m_enabled && !m_motions.empty()) {
        // Drop in-flight legs on disable, the same reasoning as
        // WindowAnimator's: advanceAnimations has no enabled gate, so a leg
        // from before the toggle would keep offsetting the strip while the
        // apply path has already committed the final geometry outright. Damage
        // every affected output first — the last painted frame is offset, and
        // nothing else will repaint it.
        scheduleRepaints();
        m_motions.clear();
    }
}

bool StripViewAnimator::applyBatchDelta(const QString& strip, PhosphorCompositor::OutputId output, int deltaIn,
                                        PhosphorProtocol::ScrollAxis axis, const PhosphorAnimation::Profile& profile)
{
    if (!output.isValid() || strip.isEmpty() || deltaIn == 0) {
        return false;
    }
    // Before every decline below (animations off, no clock): the strip IS
    // moving on this path even when no leg is started. See
    // viewMotionGeneration().
    ++m_viewMotionGeneration;
    const qreal delta = qBound(-kMaxViewDeltaPx, deltaIn, kMaxViewDeltaPx);

    ViewMotion& motion = m_motions[strip];
    // A physical id re-plugged onto another output keeps its strip; the clock
    // re-resolves below and on every tick.
    motion.output = output;
    if (motion.axis != axis) {
        // Also taken by the FIRST batch for any vertical strip, not only by a
        // genuine flip: ViewMotion default-constructs Horizontal, so a freshly
        // inserted entry for a vertical strip lands here. Harmless — there is
        // no leg to cancel and the accumulator is already zero — and it is what
        // stamps the axis onto the new entry.
        //
        // The strip's axis flipped under a live leg. CANCEL rather than
        // retarget: the in-flight motion describes travel along an axis this
        // output no longer has, so there is no velocity worth preserving and
        // retargeting would carry sideways momentum into a vertical slide.
        //
        // Damage first, for the same reason the no-clock arm below does: the
        // offset the leg was contributing vanishes with the cancel, and the
        // committed geometry is already final, so nothing else would repaint
        // the stale frame away.
        //
        // The accumulator resets too. It is an accumulated coordinate ALONG an
        // axis, so carrying it across a flip would leave the new axis's first
        // leg starting from a distance measured on the old one.
        if ((motion.animation.isAnimating() || motion.interactivePan) && m_repaintRequest) {
            m_repaintRequest(output);
        }
        motion.animation.cancel();
        motion.interactivePan = false;
        motion.interactivePanOffset = 0.0;
        motion.committed = 0.0;
        motion.axis = axis;
    }
    const qreal previousCommitted = motion.committed;
    const qreal panResidual = motion.interactivePan ? std::exchange(motion.interactivePanOffset, 0.0) : 0.0;
    const bool wasPanning = std::exchange(motion.interactivePan, false);
    motion.committed += delta;

    if (!m_enabled) {
        motion.animation.cancel();
        if (wasPanning && !qFuzzyIsNull(panResidual) && m_repaintRequest) {
            m_repaintRequest(output);
        }
        return false;
    }

    PhosphorAnimation::IMotionClock* clock = clockForOutput(output);
    if (!clock) {
        if ((motion.animation.isAnimating() || (wasPanning && !qFuzzyIsNull(panResidual))) && m_repaintRequest) {
            m_repaintRequest(output);
        }
        motion.animation.cancel();
        return false;
    }

    if (motion.animation.isAnimating()) {
        motion.animation.retarget(motion.committed, PhosphorAnimation::RetargetPolicy::PreserveVelocity);
    } else {
        PhosphorAnimation::MotionSpec<qreal> spec;
        spec.profile = profile;
        spec.clock = clock;
        spec.retargetPolicy = PhosphorAnimation::RetargetPolicy::PreserveVelocity;
        // Start where the strip was RENDERED (including any active interactive
        // pan offset so a mid-pan layout batch never jumps).
        motion.animation.start(previousCommitted - panResidual, motion.committed, spec);
    }

    if (m_repaintRequest) {
        m_repaintRequest(output);
    }
    return true;
}

void StripViewAnimator::applyImmediateDelta(const QString& strip, PhosphorCompositor::OutputId output, int deltaIn,
                                            PhosphorProtocol::ScrollAxis axis)
{
    if (!output.isValid() || strip.isEmpty() || deltaIn == 0) {
        return;
    }
    // This path never starts a leg at all, so it is the one that most needs
    // the counter — a whole drag edge auto-scroll is invisible to
    // hasActiveAnimations(). See viewMotionGeneration().
    ++m_viewMotionGeneration;
    ViewMotion& motion = m_motions[strip];
    motion.output = output;
    if (motion.axis != axis) {
        if ((motion.animation.isAnimating() || motion.interactivePan) && m_repaintRequest) {
            m_repaintRequest(output);
        }
        motion.animation.cancel();
        motion.interactivePan = false;
        motion.interactivePanOffset = 0.0;
        motion.committed = 0.0;
        motion.axis = axis;
    }
    motion.committed += qBound(-kMaxViewDeltaPx, deltaIn, kMaxViewDeltaPx);
    if (motion.animation.isAnimating() || motion.interactivePan) {
        if (m_repaintRequest) {
            m_repaintRequest(output);
        }
        motion.animation.cancel();
        motion.interactivePan = false;
        motion.interactivePanOffset = 0.0;
    }
}

void StripViewAnimator::beginInteractivePan(const QString& strip, PhosphorCompositor::OutputId output,
                                            PhosphorProtocol::ScrollAxis axis)
{
    if (!output.isValid() || strip.isEmpty()) {
        return;
    }
    ViewMotion& motion = m_motions[strip];
    motion.output = output;
    if (motion.axis != axis) {
        if ((motion.animation.isAnimating() || motion.interactivePan) && m_repaintRequest) {
            m_repaintRequest(output);
        }
        motion.animation.cancel();
        motion.committed = 0.0;
        motion.interactivePanOffset = 0.0;
        motion.axis = axis;
    } else if (motion.animation.isAnimating()) {
        // Capture current in-flight spring offset so grabbing the strip mid-flight
        // has zero visual discontinuity.
        motion.interactivePanOffset = motion.committed - motion.animation.value();
        motion.animation.cancel();
    } else if (!motion.interactivePan) {
        motion.interactivePanOffset = 0.0;
    }
    motion.interactivePan = true;
}

void StripViewAnimator::updateInteractivePan(const QString& strip, qreal panDeltaAlongAxisPx)
{
    if (strip.isEmpty() || !std::isfinite(panDeltaAlongAxisPx) || qFuzzyIsNull(panDeltaAlongAxisPx)) {
        return;
    }
    const auto it = m_motions.find(strip);
    if (it == m_motions.end() || !it->second.interactivePan) {
        return;
    }
    ViewMotion& motion = it->second;
    const qreal bound = static_cast<qreal>(kMaxViewDeltaPx);
    motion.interactivePanOffset = qBound(-bound, motion.interactivePanOffset - panDeltaAlongAxisPx, bound);
    ++m_viewMotionGeneration;
    if (m_repaintRequest && motion.output.isValid()) {
        m_repaintRequest(motion.output);
    }
}

void StripViewAnimator::endInteractivePan(const QString& strip, const PhosphorAnimation::Profile& profile)
{
    const auto it = m_motions.find(strip);
    if (it == m_motions.end() || !it->second.interactivePan) {
        return;
    }
    ViewMotion& motion = it->second;
    motion.interactivePan = false;
    const qreal residual = std::exchange(motion.interactivePanOffset, 0.0);
    if (qFuzzyIsNull(residual)) {
        return;
    }
    if (!m_enabled) {
        if (m_repaintRequest && motion.output.isValid()) {
            m_repaintRequest(motion.output);
        }
        return;
    }
    PhosphorAnimation::IMotionClock* clock = clockForOutput(motion.output);
    if (!clock) {
        if (m_repaintRequest && motion.output.isValid()) {
            m_repaintRequest(motion.output);
        }
        return;
    }
    PhosphorAnimation::MotionSpec<qreal> spec;
    spec.profile = profile;
    spec.clock = clock;
    spec.retargetPolicy = PhosphorAnimation::RetargetPolicy::PreserveVelocity;
    // Start at the current rendered view (committed - residual) targeting
    // committed: if commitScrollPan snaps back, the strip glides back to 0;
    // if commitScrollPan commits a column change, applyBatchDelta() retargets
    // this live leg continuously with zero jump.
    motion.animation.start(motion.committed - residual, motion.committed, spec);
    if (m_repaintRequest && motion.output.isValid()) {
        m_repaintRequest(motion.output);
    }
}

void StripViewAnimator::cancelInteractivePan(const QString& strip, const PhosphorAnimation::Profile& profile)
{
    endInteractivePan(strip, profile);
}

bool StripViewAnimator::isInteractivePanning(const QString& strip) const
{
    const auto it = m_motions.find(strip);
    return it != m_motions.end() && it->second.interactivePan;
}

qreal StripViewAnimator::offsetAlongAxis(const QString& strip) const
{
    const auto it = m_motions.find(strip);
    if (it == m_motions.end()) {
        return 0.0;
    }
    if (it->second.interactivePan) {
        return it->second.interactivePanOffset;
    }
    if (!it->second.animation.isAnimating()) {
        return 0.0;
    }
    return it->second.committed - it->second.animation.value();
}

PhosphorProtocol::ScrollAxis StripViewAnimator::axisFor(const QString& strip) const
{
    const auto it = m_motions.find(strip);
    return it == m_motions.end() ? PhosphorProtocol::ScrollAxis::Horizontal : it->second.axis;
}

QPointF StripViewAnimator::offsetFor(const QString& strip) const
{
    const auto it = m_motions.find(strip);
    if (it == m_motions.end()) {
        return {};
    }
    qreal along = 0.0;
    if (it->second.interactivePan) {
        along = it->second.interactivePanOffset;
    } else if (it->second.animation.isAnimating()) {
        along = it->second.committed - it->second.animation.value();
    } else {
        return {};
    }
    if (qFuzzyIsNull(along)) {
        return {};
    }
    return it->second.axis == PhosphorProtocol::ScrollAxis::Horizontal ? QPointF(along, 0.0) : QPointF(0.0, along);
}

bool StripViewAnimator::hasActiveAnimations() const
{
    for (const auto& [strip, motion] : m_motions) {
        if (motion.animation.isAnimating() || motion.interactivePan) {
            return true;
        }
    }
    return false;
}

bool StripViewAnimator::isAnimatingOn(const QString& strip) const
{
    const auto it = m_motions.find(strip);
    return it != m_motions.end() && (it->second.animation.isAnimating() || it->second.interactivePan);
}

bool StripViewAnimator::isAnimatingOnOutput(PhosphorCompositor::OutputId output) const
{
    if (!output.isValid()) {
        return false;
    }
    for (const auto& [strip, motion] : m_motions) {
        if (motion.output == output && (motion.animation.isAnimating() || motion.interactivePan)) {
            return true;
        }
    }
    return false;
}

void StripViewAnimator::forgetStrip(const QString& strip)
{
    m_motions.erase(strip);
}

void StripViewAnimator::forgetOutput(PhosphorCompositor::OutputId output)
{
    if (!output.isValid()) {
        return;
    }
    std::erase_if(m_motions, [output](const auto& entry) {
        return entry.second.output == output;
    });
}

void StripViewAnimator::reset()
{
    // Repaint every output with a live leg BEFORE dropping it: the offset
    // each was contributing vanishes with the erase and nothing else will
    // repaint it away (same reasoning as the no-clock arm of
    // applyBatchDelta). The enable flag is deliberately untouched — this is
    // the session-teardown path, not the master toggle.
    scheduleRepaints();
    m_motions.clear();
}

int StripViewAnimator::reapAnimationsForClock(const PhosphorAnimation::IMotionClock* clock)
{
    if (!clock) {
        return 0;
    }
    int reaped = 0;
    for (auto it = m_motions.begin(); it != m_motions.end();) {
        if (it->second.animation.isAnimating() && it->second.animation.spec().clock == clock) {
            // The whole entry goes, not just the animation: the clock dying
            // means the output did, and the accumulated view describes a strip
            // that is no longer on any screen.
            if (m_repaintRequest) {
                m_repaintRequest(it->second.output);
            }
            it = m_motions.erase(it);
            ++reaped;
        } else {
            ++it;
        }
    }
    return reaped;
}

void StripViewAnimator::advanceAnimations()
{
    for (auto& [strip, motion] : m_motions) {
        if (!motion.animation.isAnimating()) {
            continue;
        }
        // Per-tick clock re-resolution, mirroring WindowAnimator: an output
        // whose clock was rebuilt (mode change, hotplug) must not keep
        // stepping against the old one.
        if (PhosphorAnimation::IMotionClock* resolved = clockForOutput(motion.output)) {
            PhosphorAnimation::IMotionClock* current = motion.animation.spec().clock;
            if (resolved != current && PhosphorAnimation::IMotionClock::epochCompatible(current, resolved)) {
                motion.animation.rebindClock(resolved);
            }
        }
        motion.animation.advance();
        if (!motion.animation.isAnimating()) {
            // Settling frame: the offset has just become zero, and the last
            // frame drawn still carries the old one.
            if (m_repaintRequest) {
                m_repaintRequest(motion.output);
            }
        }
    }
}

void StripViewAnimator::scheduleRepaints() const
{
    if (!m_repaintRequest) {
        return;
    }
    for (const auto& [strip, motion] : m_motions) {
        if (motion.animation.isAnimating() || motion.interactivePan) {
            m_repaintRequest(motion.output);
        }
    }
}

PhosphorAnimation::IMotionClock* StripViewAnimator::clockForOutput(PhosphorCompositor::OutputId output) const
{
    return m_outputClockResolver ? m_outputClockResolver(output) : nullptr;
}

} // namespace PlasmaZones
