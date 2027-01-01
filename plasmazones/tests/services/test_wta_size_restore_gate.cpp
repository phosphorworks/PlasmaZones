// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The size an engine restores when a floated window reopens
// (sizeRestoreRequested) follows that engine's own floated-restore setting,
// for the scrolling and tiling engines as for snapping (test_wta_routing has
// the snapping case, #1241). Each mode answers to its own setting only.

#include "wta_convenience_fixture.h"
#include "helpers/AutotileTestHelpers.h"

#include <PhosphorScrollEngine/ScrollEngine.h>
#include <PhosphorTileEngine/AutotileEngine.h>

#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>

class TestWtaSizeRestoreGate : public QObject, protected WtaConvenienceFixture
{
    Q_OBJECT

private:
    /// Emits @p engine's sizeRestoreRequested for a fresh window and answers
    /// whether the tracker passed it on as a size-only apply.
    bool relayed(PhosphorEngine::PlacementEngineBase* engine, const QString& windowId)
    {
        QSignalSpy spy(m_wta, &WindowTracker::applyGeometryRequested);
        Q_EMIT engine->sizeRestoreRequested(windowId, QSize(700, 500), m_screenId);
        if (spy.count() != 1) {
            return false;
        }
        const QList<QVariant> args = spy.takeFirst();
        return args.at(0).toString() == windowId && args.at(3).toInt() == 700 && args.at(4).toInt() == 500
            && args.at(7).toBool();
    }

private Q_SLOTS:
    void init()
    {
        initFixture();
    }
    void cleanup()
    {
        cleanupFixture();
    }

    void scrolling_followsItsOwnSetting()
    {
        QObject owner;
        auto* scroll = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &owner);
        m_wta->setEngines(m_snapEngine, nullptr, scroll);
        const auto detach = qScopeGuard([this] {
            m_settings->setScrollingRestoreFloatedWindowsOnLogin(true);
            m_wta->setEngines(m_snapEngine, nullptr, nullptr);
        });

        m_settings->setScrollingRestoreFloatedWindowsOnLogin(false);
        QVERIFY2(!relayed(scroll, QStringLiteral("sizegate|scroll-off")), "the scrolling setting is off");
        m_settings->setScrollingRestoreFloatedWindowsOnLogin(true);
        QVERIFY2(relayed(scroll, QStringLiteral("sizegate|scroll-on")), "the scrolling setting is on");
    }

    void tiling_followsItsOwnSetting()
    {
        PhosphorTileEngine::AutotileEngine autotile(nullptr, nullptr, nullptr,
                                                    PlasmaZones::TestHelpers::testRegistry());
        m_wta->setEngines(m_snapEngine, &autotile, nullptr);
        const auto detach = qScopeGuard([this] {
            m_settings->setAutotileRestoreFloatedWindowsOnLogin(true);
            m_wta->setEngines(m_snapEngine, nullptr, nullptr);
        });

        m_settings->setAutotileRestoreFloatedWindowsOnLogin(false);
        QVERIFY2(!relayed(&autotile, QStringLiteral("sizegate|tile-off")), "the tiling setting is off");
        m_settings->setAutotileRestoreFloatedWindowsOnLogin(true);
        QVERIFY2(relayed(&autotile, QStringLiteral("sizegate|tile-on")), "the tiling setting is on");
    }

    // One mode's setting never gates another mode's restore.
    void modes_areIndependent()
    {
        QObject owner;
        auto* scroll = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &owner);
        m_wta->setEngines(m_snapEngine, nullptr, scroll);
        const auto detach = qScopeGuard([this] {
            m_settings->setScrollingRestoreFloatedWindowsOnLogin(true);
            m_settings->setSnappingRestoreFloatedWindowsOnLogin(true);
            m_wta->setEngines(m_snapEngine, nullptr, nullptr);
        });

        m_settings->setSnappingRestoreFloatedWindowsOnLogin(true);
        m_settings->setScrollingRestoreFloatedWindowsOnLogin(false);
        QVERIFY2(relayed(m_snapEngine, QStringLiteral("sizegate|snap-on")), "snapping is on, scrolling off");
        QVERIFY2(!relayed(scroll, QStringLiteral("sizegate|scroll-off2")), "scrolling stays off");

        m_settings->setSnappingRestoreFloatedWindowsOnLogin(false);
        m_settings->setScrollingRestoreFloatedWindowsOnLogin(true);
        QVERIFY2(!relayed(m_snapEngine, QStringLiteral("sizegate|snap-off")), "snapping is off, scrolling on");
        QVERIFY2(relayed(scroll, QStringLiteral("sizegate|scroll-on2")), "scrolling stays on");
    }
};

QTEST_MAIN(TestWtaSizeRestoreGate)
#include "test_wta_size_restore_gate.moc"
