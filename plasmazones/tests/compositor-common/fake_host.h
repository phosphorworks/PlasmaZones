// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorCompositor/IHost.h>

#include <QHash>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>

/**
 * @brief In-memory IHost test double for DecorationManager unit tests.
 *
 * Windows are FakeWindow records owned by the host. Each window receives a
 * distinct generational WindowId. Every mutating command appends to callLog so
 * tests can assert exact call order.
 */
class FakeHost final : public PhosphorCompositor::IHost
{
public:
    struct FakeWindow
    {
        PhosphorCompositor::WindowId handle;
        QString id;
        QString screenId;
        QRectF frame;
        QRectF moveResizeGeo;
        bool noBorder = false;
        bool userCanSetNoBorder = true;
        bool hasDecoration = true;
        bool minimized = false;
    };

    FakeWindow* addWindow(const QString& id, const QString& screenId = QStringLiteral("screen-0"),
                          const QRectF& frame = QRectF(0, 0, 800, 600))
    {
        removeWindow(id);
        auto win = std::make_unique<FakeWindow>();
        win->handle = PhosphorCompositor::WindowId{m_nextHandle++};
        win->id = id;
        win->screenId = screenId;
        win->frame = frame;
        win->moveResizeGeo = frame;
        FakeWindow* raw = win.get();
        m_byHandle.insert(raw->handle, raw);
        m_windows[id] = std::move(win);
        return raw;
    }

    void removeWindow(const QString& id)
    {
        auto it = m_windows.find(id);
        if (it == m_windows.end()) {
            return;
        }
        m_byHandle.remove(it->second->handle);
        m_windows.erase(it);
    }

    FakeWindow* window(const QString& id) const
    {
        auto it = m_windows.find(id);
        return it != m_windows.end() ? it->second.get() : nullptr;
    }

    QStringList callLog;

    void clearLog()
    {
        callLog.clear();
    }

    // ── IHost ──────────────────────────────────────────────────────────

    void addObserver(PhosphorCompositor::IHostObserver*) override
    {
    }
    void removeObserver(PhosphorCompositor::IHostObserver*) override
    {
    }

    bool isWindowAlive(PhosphorCompositor::WindowId id) const override
    {
        return m_byHandle.contains(id);
    }

    bool isOutputAlive(PhosphorCompositor::OutputId) const override
    {
        return false;
    }

    std::optional<PhosphorCompositor::WindowSnapshot> windowSnapshot(PhosphorCompositor::WindowId id) const override
    {
        const FakeWindow* fw = m_byHandle.value(id, nullptr);
        if (!fw) {
            return std::nullopt;
        }
        PhosphorCompositor::WindowSnapshot snap;
        snap.id = fw->handle;
        snap.stableId = fw->id;
        snap.appId = fw->id.section(QLatin1Char('|'), 0, 0);
        snap.screenId = fw->screenId;
        snap.frameGeometry = fw->frame;
        snap.pendingGeometry = fw->moveResizeGeo;
        PhosphorCompositor::WindowStateFlags state = PhosphorCompositor::WindowStateFlags::None;
        if (fw->noBorder) {
            state |= PhosphorCompositor::WindowStateFlags::NoBorder;
        }
        if (fw->userCanSetNoBorder) {
            state |= PhosphorCompositor::WindowStateFlags::UserCanSetNoBorder;
        }
        if (fw->hasDecoration) {
            state |= PhosphorCompositor::WindowStateFlags::HasServerDecoration;
        }
        if (fw->minimized) {
            state |= PhosphorCompositor::WindowStateFlags::Minimized;
        }
        snap.state = state;
        return snap;
    }

    std::optional<PhosphorCompositor::OutputSnapshot> outputSnapshot(PhosphorCompositor::OutputId) const override
    {
        return std::nullopt;
    }

    QVector<PhosphorCompositor::WindowId> stackingOrder() const override
    {
        QVector<PhosphorCompositor::WindowId> result;
        result.reserve(static_cast<qsizetype>(m_windows.size()));
        for (const auto& [id, win] : m_windows) {
            result.append(win->handle);
        }
        return result;
    }

    PhosphorCompositor::WindowId activeWindow() const override
    {
        return {};
    }

    QPointF cursorPosition() const override
    {
        return {};
    }

    QVector<PhosphorCompositor::OutputSnapshot> outputs() const override
    {
        return {};
    }

    PhosphorCompositor::OutputId outputAt(const QPointF&) const override
    {
        return {};
    }

    QString currentDesktop(PhosphorCompositor::OutputId) const override
    {
        return {};
    }

    QString currentActivity() const override
    {
        return {};
    }

    bool isShowingDesktop() const override
    {
        return false;
    }

    void applyGeometry(PhosphorCompositor::WindowId id, const QRectF& geometry,
                       PhosphorCompositor::GeometryApplyFlags) override
    {
        FakeWindow* fw = m_byHandle.value(id, nullptr);
        if (!fw) {
            return;
        }
        fw->moveResizeGeo = geometry;
        fw->frame = geometry;
        callLog.append(QStringLiteral("moveResize(%1,%2x%3)").arg(fw->id).arg(geometry.width()).arg(geometry.height()));
    }

    void moveToOutput(PhosphorCompositor::WindowId, PhosphorCompositor::OutputId) override
    {
    }
    void moveToDesktop(PhosphorCompositor::WindowId, const QString&) override
    {
    }
    void setMaximized(PhosphorCompositor::WindowId, bool, bool) override
    {
    }
    void setFullscreen(PhosphorCompositor::WindowId, bool) override
    {
    }
    void setKeepAbove(PhosphorCompositor::WindowId, bool) override
    {
    }
    void setKeepBelow(PhosphorCompositor::WindowId, bool) override
    {
    }

    void setNoBorder(PhosphorCompositor::WindowId id, bool noBorder) override
    {
        FakeWindow* fw = m_byHandle.value(id, nullptr);
        if (!fw) {
            return;
        }
        fw->noBorder = noBorder;
        callLog.append(QStringLiteral("setNoBorder(%1,%2)")
                           .arg(fw->id, noBorder ? QStringLiteral("true") : QStringLiteral("false")));
    }

    void activateWindow(PhosphorCompositor::WindowId) override
    {
    }
    void raiseWindow(PhosphorCompositor::WindowId) override
    {
    }

    std::int64_t monotonicMs() const override
    {
        return 0;
    }

    PhosphorCompositor::TimerToken scheduleOutputTimer(PhosphorCompositor::OutputId, int) override
    {
        return {};
    }

    void cancelOutputTimer(PhosphorCompositor::TimerToken) override
    {
    }

    void requestRepaint(PhosphorCompositor::OutputId) override
    {
    }

private:
    std::uint64_t m_nextHandle = 1;
    std::map<QString, std::unique_ptr<FakeWindow>> m_windows;
    QHash<PhosphorCompositor::WindowId, FakeWindow*> m_byHandle;
};
