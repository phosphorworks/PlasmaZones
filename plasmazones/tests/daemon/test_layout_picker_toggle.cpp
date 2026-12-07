// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_layout_picker_toggle.cpp
 * @brief The layout picker shortcut toggles the picker (workspace#181).
 *
 * EngineRuntime's layoutPickerRequested handler starts with
 * closeLayoutPickerOnPress, and runs its open path only when that returns
 * false. This test drives the same sequence against an overlay that records
 * the picker state: a second press hides the picker, and a picker that Escape
 * closed (DragResolver::cancelSnap, the KGlobalAccel Escape grab of the
 * picker) opens again on the next press.
 */

#include "common/engineruntimenamespace.h"

#include <QSignalSpy>
#include <QTest>

#include <PhosphorZones/LayoutRegistry.h>

#include <PhosphorEngineRuntime/DragResolver.h>
#include <PhosphorEngineRuntime/LayoutPickerToggle.h>
#include <PhosphorEngineRuntime/WindowTracker.h>

#include "helpers/IsolatedConfigGuard.h"
#include "helpers/LayoutRegistryTestHelpers.h"
#include "helpers/StubOverlayService.h"
#include "helpers/StubSettings.h"
#include "helpers/StubZoneDetector.h"

#include <memory>

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;
using PlasmaZones::TestHelpers::StubOverlayService;

// Named, not anonymous: the test class holds a PickerOverlay by value, and a
// field of anonymous-namespace type there is a -Wsubobject-linkage warning.
namespace LayoutPickerToggleTestSupport {

/// An overlay with the picker state of OverlayService: show sets the flag,
/// and hide clears it and emits layoutPickerDismissed.
class PickerOverlay : public StubOverlayService
{
public:
    void showLayoutPicker()
    {
        m_visible = true;
        ++shows;
    }
    void hideLayoutPicker() override
    {
        m_visible = false;
        Q_EMIT layoutPickerDismissed();
    }
    bool isLayoutPickerVisible() const override
    {
        return m_visible;
    }
    int shows = 0;

private:
    bool m_visible = false;
};

/// One press of the shortcut, in the order of the handler in
/// EngineRuntime::connectShortcutSignals.
void press(PickerOverlay& overlay)
{
    if (closeLayoutPickerOnPress(overlay)) {
        return;
    }
    overlay.showLayoutPicker();
}

} // namespace LayoutPickerToggleTestSupport

using namespace LayoutPickerToggleTestSupport;

class TestLayoutPickerToggle : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Press opens the picker, the next press closes it, and the one after
    /// opens it again.
    void secondPressHidesThePicker()
    {
        PickerOverlay overlay;
        QSignalSpy dismissed(&overlay, &IOverlayService::layoutPickerDismissed);

        press(overlay);
        QVERIFY(overlay.isLayoutPickerVisible());
        QCOMPARE(overlay.shows, 1);

        press(overlay);
        QVERIFY(!overlay.isLayoutPickerVisible());
        QCOMPARE(overlay.shows, 1);
        QCOMPARE(dismissed.size(), 1);

        press(overlay);
        QVERIFY(overlay.isLayoutPickerVisible());
        QCOMPARE(overlay.shows, 2);
    }

    /// Ten fast presses alternate the state, and an even count leaves the
    /// picker hidden.
    void pressesAlternate()
    {
        PickerOverlay overlay;
        for (int i = 0; i < 10; ++i) {
            press(overlay);
            QCOMPARE(overlay.isLayoutPickerVisible(), i % 2 == 0);
        }
        QVERIFY(!overlay.isLayoutPickerVisible());
        QCOMPARE(overlay.shows, 5);
    }

    /// A press while the picker is hidden changes nothing in the close half.
    void closeOnHiddenPickerDoesNothing()
    {
        PickerOverlay overlay;
        QSignalSpy dismissed(&overlay, &IOverlayService::layoutPickerDismissed);
        QVERIFY(!closeLayoutPickerOnPress(overlay));
        QCOMPARE(dismissed.size(), 0);
        QVERIFY(!overlay.isLayoutPickerVisible());
    }

    /// Press, Escape, press: Escape closes the picker through the shared
    /// cancel-overlay grab, and the next press opens it again.
    void pressAfterEscapeOpensAgain()
    {
        IsolatedConfigGuard guard;
        PickerOverlay overlay;
        StubZoneDetector detector;
        StubSettings settings;
        std::unique_ptr<PhosphorZones::LayoutRegistry> layouts(
            PlasmaZones::TestHelpers::makeLayoutRegistry(QStringLiteral("phosphor-works/layouts")));
        QObject parent; // owns the tracker and the resolver, and dies before what they point at
        auto* tracker = new WindowTracker(layouts.get(), &detector, nullptr, &settings, nullptr, nullptr, &parent);
        auto* resolver = new DragResolver(&overlay, &detector, layouts.get(), nullptr, &settings, tracker, &parent);

        press(overlay);
        QVERIFY(overlay.isLayoutPickerVisible());

        resolver->cancelSnap();
        QVERIFY(!overlay.isLayoutPickerVisible());

        press(overlay);
        QVERIFY(overlay.isLayoutPickerVisible());
        QCOMPARE(overlay.shows, 2);
    }
};

QTEST_MAIN(TestLayoutPickerToggle)
#include "test_layout_picker_toggle.moc"
