// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/engineruntimenamespace.h"

#include <QGuiApplication>
#include <QObject>
#include <QStringList>
#include <QTest>
#include <QUuid>

#include <memory>

#include <PhosphorEngineRuntime/OverlayControlService.h>
#include <PhosphorZones/Layout.h>
#include <PhosphorZones/LayoutRegistry.h>
#include <PhosphorZones/Zone.h>

#include "helpers/IsolatedConfigGuard.h"
#include "helpers/LayoutRegistryTestHelpers.h"
#include "helpers/StubOverlayService.h"
#include "helpers/StubSettings.h"
#include "helpers/StubZoneDetector.h"

using namespace PlasmaZones;

namespace OverlayControlHighlightSupport {

/// Records the highlight state that reaches the overlay service.
class RecordingOverlay : public TestHelpers::StubOverlayService
{
public:
    void highlightZone(const QString& zoneId) override
    {
        highlighted = QStringList{zoneId};
    }
    void highlightZones(const QStringList& zoneIds) override
    {
        highlighted = zoneIds;
    }
    void clearHighlight() override
    {
        highlighted.clear();
        ++clears;
    }
    QStringList highlighted;
    int clears = 0;
};

} // namespace OverlayControlHighlightSupport

/**
 * @brief The Overlay D-Bus highlight methods reach the overlay (workspace#182).
 *
 * The overlay draws a zone highlight from the slot state that only
 * IOverlayService::highlightZone(), highlightZones() and clearHighlight()
 * write. A rebuild of the zone lists stamps each zone from that state, so a
 * highlight set on the zone detector alone never shows. These slots check that
 * OverlayControlService, which serves org.phosphor_works.Placement.Overlay,
 * sends each highlight change to the overlay service, with the zone ids in the
 * form the overlay's zone lists carry.
 */
class TestOverlayControlHighlight : public QObject
{
    Q_OBJECT

private:
    struct Fixture
    {
        Fixture()
        {
            layout = createTestLayout(3, layouts.get());
            layouts->addLayout(layout);
            layouts->setActiveLayout(layout);
        }

        TestHelpers::IsolatedConfigGuard guard;
        std::unique_ptr<PhosphorZones::LayoutRegistry> layouts{
            TestHelpers::makeLayoutRegistry(QStringLiteral("phosphor-works/layouts"))};
        OverlayControlHighlightSupport::RecordingOverlay overlay;
        StubZoneDetector detector;
        StubSettings settings;
        QObject parent;
        PhosphorZones::Layout* layout = nullptr;
        OverlayControlService* service =
            new OverlayControlService(&overlay, &detector, layouts.get(), nullptr, &settings, &parent);

        QString zoneId(int index) const
        {
            return layout->zones().at(index)->id().toString();
        }
    };

private Q_SLOTS:
    void highlightZoneReachesTheOverlay()
    {
        Fixture f;
        f.service->highlightZone(f.zoneId(1));
        QCOMPARE(f.overlay.highlighted, QStringList{f.zoneId(1)});
    }

    void highlightZonesReachesTheOverlay()
    {
        Fixture f;
        f.service->highlightZones({f.zoneId(0), f.zoneId(2)});
        QCOMPARE(f.overlay.highlighted, (QStringList{f.zoneId(0), f.zoneId(2)}));
    }

    void unknownZoneChangesNothing()
    {
        Fixture f;
        f.service->highlightZone(f.zoneId(0));
        f.service->highlightZone(QUuid::createUuid().toString());
        QCOMPARE(f.overlay.highlighted, QStringList{f.zoneId(0)});
    }

    void clearHighlightReachesTheOverlay()
    {
        Fixture f;
        f.service->highlightZone(f.zoneId(0));
        f.service->clearHighlight();
        QCOMPARE(f.overlay.clears, 1);
        QVERIFY(f.overlay.highlighted.isEmpty());
    }
};

QTEST_MAIN(TestOverlayControlHighlight)
#include "test_overlay_control_highlight.moc"
