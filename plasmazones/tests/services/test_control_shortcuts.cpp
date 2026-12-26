// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_control_shortcuts.cpp
 * @brief ControlService's shortcut catalog read (controlservice_shortcuts.cpp)
 *        and full state snapshot.
 *
 *  1. getShortcutsJson answers "[]" without a provider, and after detach().
 *  2. With a provider it serializes every row's keys as a JSON array, the
 *     triggers as a string array, in the provider's order.
 *  3. notifyShortcutsChanged emits shortcutsChanged once per call.
 *  4. getFullState returns valid JSON with layouts, windows, and activeLayoutId.
 */

#include "common/engineruntimenamespace.h"
#include "helpers/IsolatedConfigGuard.h"
#include "helpers/LayoutRegistryTestHelpers.h"
#include "helpers/StubSettings.h"
#include "helpers/StubZoneDetector.h"

#include <PhosphorEngineRuntime/ControlService.h>
#include <PhosphorEngineRuntime/WindowTracker.h>
#include <PhosphorSnapEngine/SnapEngine.h>
#include <PhosphorZones/Layout.h>
#include <PhosphorZones/LayoutRegistry.h>
#include <PhosphorZones/Zone.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRectF>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>

#include <memory>

using namespace PlasmaZones;
using namespace PhosphorSnapEngine;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

class TestControlShortcuts : public QObject
{
    Q_OBJECT

private:
    static QVariantMap row(const QString& id, const QStringList& triggers, const QString& mode)
    {
        QVariantMap r;
        r.insert(QStringLiteral("id"), id);
        r.insert(QStringLiteral("label"), id);
        r.insert(QStringLiteral("description"), QString());
        r.insert(QStringLiteral("category"), QStringLiteral("Navigation"));
        r.insert(QStringLiteral("categoryOrder"), 1);
        r.insert(QStringLiteral("rowOrder"), 0);
        r.insert(QStringLiteral("triggers"), triggers);
        r.insert(QStringLiteral("assigned"), !triggers.isEmpty());
        r.insert(QStringLiteral("mode"), mode);
        return r;
    }

private Q_SLOTS:
    void emptyWithoutAProvider()
    {
        QObject parent;
        auto* control = new ControlService(nullptr, nullptr, nullptr, nullptr, &parent);
        QCOMPARE(control->getShortcutsJson(), QStringLiteral("[]"));
    }

    void serialisesTheProvidersRows()
    {
        QObject parent;
        auto* control = new ControlService(nullptr, nullptr, nullptr, nullptr, &parent);
        int reads = 0;
        control->setShortcutCatalogProvider([&reads]() -> QVariantList {
            ++reads;
            return {row(QStringLiteral("move_window_left"), {QStringLiteral("Meta+Left")}, QStringLiteral("all")),
                    row(QStringLiteral("snap_to_zone_3"), {}, QStringLiteral("snapping"))};
        });

        const QJsonDocument doc = QJsonDocument::fromJson(control->getShortcutsJson().toUtf8());
        QCOMPARE(reads, 1);
        QVERIFY(doc.isArray());
        const QJsonArray rows = doc.array();
        QCOMPARE(rows.size(), 2);

        const QJsonObject first = rows.at(0).toObject();
        QCOMPARE(first.value(QLatin1String("id")).toString(), QStringLiteral("move_window_left"));
        QCOMPARE(first.value(QLatin1String("mode")).toString(), QStringLiteral("all"));
        QVERIFY(first.value(QLatin1String("assigned")).toBool());
        const QJsonArray triggers = first.value(QLatin1String("triggers")).toArray();
        QCOMPARE(triggers.size(), 1);
        QCOMPARE(triggers.at(0).toString(), QStringLiteral("Meta+Left"));
        QCOMPARE(first.value(QLatin1String("categoryOrder")).toInt(), 1);

        const QJsonObject second = rows.at(1).toObject();
        QCOMPARE(second.value(QLatin1String("id")).toString(), QStringLiteral("snap_to_zone_3"));
        QVERIFY(!second.value(QLatin1String("assigned")).toBool());
        QVERIFY(second.value(QLatin1String("triggers")).toArray().isEmpty());

        // Each read goes back to the provider: nothing is cached.
        control->getShortcutsJson();
        QCOMPARE(reads, 2);

        // detach() drops the provider with the other borrowed pointers.
        control->detach();
        QCOMPARE(control->getShortcutsJson(), QStringLiteral("[]"));
        QCOMPARE(reads, 2);
    }

    void notifyRelaysTheSignal()
    {
        QObject parent;
        auto* control = new ControlService(nullptr, nullptr, nullptr, nullptr, &parent);
        QSignalSpy spy(control, &ControlService::shortcutsChanged);
        control->notifyShortcutsChanged();
        control->notifyShortcutsChanged();
        QCOMPARE(spy.count(), 2);
    }

    void getFullStateReturnsValidJson()
    {
        IsolatedConfigGuard guard;
        std::unique_ptr<PhosphorZones::LayoutRegistry> layoutManager(
            PlasmaZones::TestHelpers::makeLayoutRegistry(QStringLiteral("phosphor-works/layouts")));
        StubSettings settings;
        PlasmaZones::StubZoneDetector zoneDetector;
        QObject wtaParent;
        auto* wta =
            new WindowTracker(layoutManager.get(), &zoneDetector, nullptr, &settings, nullptr, nullptr, &wtaParent);
        SnapEngine snapEngine(layoutManager.get(), wta->service(), &zoneDetector, nullptr, nullptr);
        snapEngine.setEngineSettings(&settings);
        wta->service()->setSnapState(snapEngine.snapState());
        wta->service()->setSnapEngine(&snapEngine);
        wta->setEngines(&snapEngine, nullptr, nullptr);
        const auto detach = qScopeGuard([wta]() {
            wta->service()->setSnapState(nullptr);
            wta->service()->setSnapEngine(nullptr);
            wta->setEngines(nullptr, nullptr, nullptr);
        });

        auto* layout = new PhosphorZones::Layout(QStringLiteral("TestLayout"), layoutManager.get());
        auto* zone = new PhosphorZones::Zone(layout);
        zone->setRelativeGeometry(QRectF(0.0, 0.0, 1.0, 1.0));
        zone->setZoneNumber(1);
        layout->addZone(zone);
        layoutManager->addLayout(layout);
        layoutManager->setActiveLayout(layout);

        QObject controlParent;
        auto* control = new ControlService(wta, nullptr, layoutManager.get(), nullptr, &controlParent);
        const QString stateJson = control->getFullState();
        const QJsonDocument doc = QJsonDocument::fromJson(stateJson.toUtf8());
        QVERIFY(!doc.isNull());
        QVERIFY(doc.isObject());

        const QJsonObject obj = doc.object();
        QVERIFY(obj.contains(QLatin1String("layouts")));
        QVERIFY(obj.value(QLatin1String("layouts")).isArray());
        QVERIFY(obj.value(QLatin1String("layouts")).toArray().size() >= 1);
        QVERIFY(obj.contains(QLatin1String("windows")));
        QVERIFY(obj.value(QLatin1String("windows")).isArray());
        QVERIFY(obj.contains(QLatin1String("activeLayoutId")));
        QCOMPARE(obj.value(QLatin1String("activeLayoutId")).toString(), layout->id().toString());
    }
};

QTEST_MAIN(TestControlShortcuts)
#include "test_control_shortcuts.moc"
