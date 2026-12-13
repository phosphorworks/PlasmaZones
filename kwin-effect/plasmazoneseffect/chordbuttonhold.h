// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// A mouse button used as the modifier of a wheel chord (the side Back button
// held to scroll the strip) must not reach the window under the pointer: a
// browser goes back a page on it (#1334). The press is held back while the
// button is down. If a chord fires with it held, it was a modifier, and its
// release is swallowed too. If none fired, it was an ordinary click, and the
// caller replays the press and the release once the button comes up.
//
// A held button that travels with no chord is a drag (a left-button text
// selection, say), so the caller replays the press at once and the rest of
// the drag goes through as usual.
//
// A filter ahead of the caller can consume the release (an effect's mouse
// interception, an interactive move, the lock screen). The caller then hands
// the hold the buttons that are down now on each pointer event (sync), and a
// button that is up leaves the hold. Without that, a later travel replayed a
// press of a button that was already up, and the compositor kept it pressed:
// each wheel turn then scrolled the strip with no button held.
//
// Pure state, no compositor: the input filter (input_filter.cpp) performs
// what this decides.

#include <QPointF>
#include <Qt>

#include <array>

namespace PlasmaZones {

class ChordButtonHold
{
public:
    /// What a release of a held button asks for.
    enum class Release {
        /// Not a button this hold has: let the release through.
        PassThrough,
        /// A chord fired while it was held: it was a modifier, so the window
        /// sees neither the press nor the release.
        Swallow,
        /// No chord fired: replay the press and the release to the window.
        Replay,
    };

    /// A press of @p button. @p chordable says a wheel chord can use this
    /// button with the modifiers held now. Answers whether to hold the press
    /// back (true) or let it through.
    /// @p nativeButton is the device's code for it, kept for nativeButton().
    bool press(Qt::MouseButton button, bool chordable, QPointF pos = {}, quint32 nativeButton = 0)
    {
        // A fresh press ends any earlier cycle of this button, so a release a
        // filter before this one consumed cannot leave it held for good.
        m_held &= ~Qt::MouseButtons(button);
        m_used &= ~Qt::MouseButtons(button);
        if (!chordable) {
            return false;
        }
        m_held |= button;
        m_pressPos[slot(button)] = pos;
        m_native[slot(button)] = nativeButton;
        return true;
    }

    /// The pointer moved to @p pos. Answers the held buttons no chord has
    /// used that are now more than @p threshold pixels (Manhattan) from their
    /// press: each is a drag, so the caller replays its press now. They leave
    /// the hold, and their release passes through.
    Qt::MouseButtons motion(QPointF pos, qreal threshold)
    {
        Qt::MouseButtons dragged;
        for (int i = 0; i < kSlots; ++i) {
            const auto button = static_cast<Qt::MouseButton>(1u << i);
            if ((m_held & button) && !(m_used & button) && (pos - m_pressPos[i]).manhattanLength() > threshold) {
                dragged |= button;
            }
        }
        m_held &= ~dragged;
        return dragged;
    }

    /// The buttons that are down now are @p down. Each held button that is
    /// not among them was released where this hold could not see it, so it
    /// leaves the hold with no replay: the window never saw its press, and
    /// a replay now would press a button that is up.
    void sync(Qt::MouseButtons down)
    {
        m_held &= down;
        m_used &= down;
    }

    /// A wheel chord fired with @p buttons held. Each held button among them
    /// served as a modifier.
    void chordFired(Qt::MouseButtons buttons)
    {
        m_used |= (buttons & m_held);
    }

    /// A release of @p button.
    Release release(Qt::MouseButton button)
    {
        if (!(m_held & button)) {
            return Release::PassThrough;
        }
        const bool used = (m_used & button) != 0;
        m_held &= ~Qt::MouseButtons(button);
        m_used &= ~Qt::MouseButtons(button);
        return used ? Release::Swallow : Release::Replay;
    }

    /// The device's code for @p button at its last held press, to replay it.
    quint32 nativeButton(Qt::MouseButton button) const
    {
        return m_native[slot(button)];
    }

    /// The buttons held back right now.
    Qt::MouseButtons held() const
    {
        return m_held;
    }

private:
    /// Qt::MouseButton values are single bits, and the low 27 bits name
    /// every button Qt has (Qt::AllButtons).
    static constexpr int kSlots = 27;
    static int slot(Qt::MouseButton button)
    {
        int i = 0;
        for (auto b = static_cast<unsigned>(button); b > 1 && i < kSlots - 1; b >>= 1) {
            ++i;
        }
        return i;
    }

    std::array<QPointF, kSlots> m_pressPos{};
    std::array<quint32, kSlots> m_native{};
    Qt::MouseButtons m_held;
    Qt::MouseButtons m_used;
};

} // namespace PlasmaZones
