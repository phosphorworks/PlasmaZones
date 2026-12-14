// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "resizefollow.h"

#include <QSet>

#include <utility>

namespace PlasmaZones {

using ResizeFollowDecisions::Side;

void ResizeFollow::setOutputClockResolver(OutputClockResolver resolver)
{
    m_outputClockResolver = std::move(resolver);
}

void ResizeFollow::setRepaintRequest(RepaintRequest request)
{
    m_repaintRequest = std::move(request);
}

void ResizeFollow::setEnabled(bool enabled)
{
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    if (m_enabled) {
        return;
    }
    // A decay from before the toggle would keep moving windows that the
    // batches now place at once. The held and tracked offsets stay: they are
    // where the windows are painted, and their release drops them.
    for (auto& [window, entry] : m_entries) {
        if (entry.decay.isAnimating()) {
            entry.decay.cancel();
            repaint(entry.output);
        }
    }
    eraseSettled();
}

void ResizeFollow::begin(KWin::LogicalOutput* output, bool vertical, const QRectF& resizedStart,
                         const QVector<Member>& members, const PhosphorAnimation::Profile& handOverProfile)
{
    m_tracking = false;
    releaseAll(handOverProfile);
    m_output = output;
    m_vertical = vertical;
    m_start = ResizeFollowDecisions::extentAlong(resizedStart, vertical);
    if (!output) {
        return;
    }
    for (const Member& member : members) {
        if (!member.window || member.side == Side::None) {
            continue;
        }
        Entry& entry = m_entries[member.window];
        if (entry.decay.isAnimating() && (entry.output != output || entry.vertical != vertical)) {
            // A decay on another strip, or along the other axis, does not add
            // to this one. The window left that strip, and the batch that
            // moved it placed it.
            entry.decay.cancel();
            repaint(entry.output);
        }
        entry.output = output;
        entry.windowId = member.windowId;
        entry.vertical = vertical;
        entry.side = member.side;
        entry.phase = Phase::Tracking;
        entry.along = 0.0;
    }
    m_tracking = true;
}

void ResizeFollow::track(const QRectF& resizedFrame)
{
    if (!m_tracking || !resizedFrame.isValid()) {
        return;
    }
    const ResizeFollowDecisions::Extent now = ResizeFollowDecisions::extentAlong(resizedFrame, m_vertical);
    bool changed = false;
    for (auto& [window, entry] : m_entries) {
        if (entry.phase != Phase::Tracking) {
            continue;
        }
        const qreal along = ResizeFollowDecisions::offsetAlong(entry.side, m_start, now);
        if (!qFuzzyCompare(1.0 + along, 1.0 + entry.along)) {
            entry.along = along;
            changed = true;
        }
    }
    if (changed) {
        repaint(m_output);
    }
}

void ResizeFollow::freeze()
{
    if (!m_tracking) {
        return;
    }
    m_tracking = false;
    for (auto& [window, entry] : m_entries) {
        if (entry.phase == Phase::Tracking) {
            entry.phase = Phase::Held;
        }
    }
    eraseSettled();
}

bool ResizeFollow::holds(KWin::EffectWindow* window) const
{
    const auto it = m_entries.find(window);
    return it != m_entries.end() && it->second.phase == Phase::Held;
}

void ResizeFollow::release(KWin::EffectWindow* window, const PhosphorAnimation::Profile& profile, const QPointF& moved)
{
    const auto it = m_entries.find(window);
    if (it == m_entries.end() || it->second.phase != Phase::Held) {
        return;
    }
    releaseEntry(it->second, profile, it->second.vertical ? moved.y() : moved.x());
    eraseSettled();
}

QVector<KWin::EffectWindow*> ResizeFollow::heldWindows() const
{
    QVector<KWin::EffectWindow*> windows;
    for (const auto& [window, entry] : m_entries) {
        if (entry.phase == Phase::Held) {
            windows.append(window);
        }
    }
    return windows;
}

void ResizeFollow::releaseAll(const PhosphorAnimation::Profile& profile)
{
    for (auto& [window, entry] : m_entries) {
        if (entry.phase == Phase::Held || entry.phase == Phase::Tracking) {
            releaseEntry(entry, profile);
        }
    }
    eraseSettled();
}

void ResizeFollow::releaseEntry(Entry& entry, const PhosphorAnimation::Profile& profile, qreal moved)
{
    const qreal from = entry.offset() - moved;
    entry.phase = Phase::Decaying;
    entry.along = 0.0;
    PhosphorAnimation::IMotionClock* const clock = m_enabled ? clockForOutput(entry.output) : nullptr;
    if (!clock) {
        // Animations off, or no clock for the output (a hotplug race): the
        // offset goes at once, as the batch places the window at once.
        entry.decay.cancel();
        repaint(entry.output);
        return;
    }
    PhosphorAnimation::MotionSpec<qreal> spec;
    spec.profile = profile;
    spec.clock = clock;
    spec.retargetPolicy = PhosphorAnimation::RetargetPolicy::PreserveVelocity;
    if (!entry.decay.start(from, 0.0, spec)) {
        // Nothing to decay: the offset is already zero.
        entry.decay.cancel();
        repaint(entry.output);
        return;
    }
    repaint(entry.output);
}

QPointF ResizeFollow::offsetFor(KWin::EffectWindow* window) const
{
    if (m_entries.empty()) {
        return {};
    }
    const auto it = m_entries.find(window);
    if (it == m_entries.end()) {
        return {};
    }
    const qreal along = it->second.offset();
    if (qFuzzyIsNull(along)) {
        return {};
    }
    return ResizeFollowDecisions::pointAlong(along, it->second.vertical);
}

QPointF ResizeFollow::offsetForWindowId(const QString& windowId) const
{
    if (windowId.isEmpty()) {
        return {};
    }
    for (const auto& [window, entry] : m_entries) {
        if (entry.windowId == windowId) {
            const qreal along = entry.offset();
            return qFuzzyIsNull(along) ? QPointF() : ResizeFollowDecisions::pointAlong(along, entry.vertical);
        }
    }
    return {};
}

bool ResizeFollow::isActiveOnOutput(KWin::LogicalOutput* output) const
{
    if (!output) {
        return false;
    }
    for (const auto& [window, entry] : m_entries) {
        if (entry.output == output) {
            return true;
        }
    }
    return false;
}

void ResizeFollow::advanceAnimations()
{
    bool settled = false;
    for (auto& [window, entry] : m_entries) {
        if (!entry.decay.isAnimating()) {
            continue;
        }
        // Per-tick clock re-resolution, as the strip view spring does: an
        // output whose clock was rebuilt must not keep stepping on the old one.
        if (PhosphorAnimation::IMotionClock* resolved = clockForOutput(entry.output)) {
            PhosphorAnimation::IMotionClock* current = entry.decay.spec().clock;
            if (resolved != current && PhosphorAnimation::IMotionClock::epochCompatible(current, resolved)) {
                entry.decay.rebindClock(resolved);
            }
        }
        entry.decay.advance();
        if (!entry.decay.isAnimating()) {
            // The settling frame: the last frame drawn still has the offset.
            repaint(entry.output);
            settled = true;
        }
    }
    if (settled) {
        eraseSettled();
    }
}

void ResizeFollow::forget(KWin::EffectWindow* window)
{
    const auto it = m_entries.find(window);
    if (it == m_entries.end()) {
        return;
    }
    // The last frame drawn can still have the offset.
    if (!qFuzzyIsNull(it->second.offset())) {
        repaint(it->second.output);
    }
    m_entries.erase(it);
}

void ResizeFollow::forgetOutput(KWin::LogicalOutput* output)
{
    if (!output) {
        return;
    }
    bool dropped = false;
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (it->second.output == output) {
            it = m_entries.erase(it);
            dropped = true;
        } else {
            ++it;
        }
    }
    if (m_output == output) {
        m_tracking = false;
        m_output = nullptr;
    }
    if (dropped) {
        repaint(output);
    }
}

int ResizeFollow::reapAnimationsForClock(const PhosphorAnimation::IMotionClock* clock)
{
    if (!clock) {
        return 0;
    }
    int reaped = 0;
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (it->second.decay.isAnimating() && it->second.decay.spec().clock == clock) {
            repaint(it->second.output);
            it = m_entries.erase(it);
            ++reaped;
        } else {
            ++it;
        }
    }
    return reaped;
}

void ResizeFollow::reset()
{
    QSet<KWin::LogicalOutput*> outputs;
    for (const auto& [window, entry] : m_entries) {
        outputs.insert(entry.output);
    }
    m_entries.clear();
    m_tracking = false;
    m_output = nullptr;
    for (KWin::LogicalOutput* output : std::as_const(outputs)) {
        repaint(output);
    }
}

void ResizeFollow::repaint(KWin::LogicalOutput* output) const
{
    if (output && m_repaintRequest) {
        m_repaintRequest(output);
    }
}

PhosphorAnimation::IMotionClock* ResizeFollow::clockForOutput(KWin::LogicalOutput* output) const
{
    return m_outputClockResolver ? m_outputClockResolver(output) : nullptr;
}

void ResizeFollow::eraseSettled()
{
    std::erase_if(m_entries, [this](const auto& item) {
        const Entry& entry = item.second;
        if (entry.decay.isAnimating()) {
            return false;
        }
        // A tracked entry stays while the resize goes on, even at zero: the
        // next frame can move it.
        if (entry.phase == Phase::Tracking && m_tracking) {
            return false;
        }
        return qFuzzyIsNull(entry.along);
    });
}

} // namespace PlasmaZones
