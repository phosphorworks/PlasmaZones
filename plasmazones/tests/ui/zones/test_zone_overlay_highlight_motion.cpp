// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/engineruntimenamespace.h"
#include "helpers/TestHelpers.h"

#include <PhosphorAnimation/PhosphorProfileRegistry.h>
#include <PhosphorAnimation/Profile.h>
#include <PhosphorEngineRuntime/OverlayHelpers.h>
#include <PhosphorEngineRuntime/OverlayQmlPropertyNames.h>

#include <QCoreApplication>
#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QPointF>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QTest>
#include <QVariantList>

#include <QtPlugin>

#include <memory>

Q_IMPORT_PLUGIN(org_phosphor_zonerenderingPlugin)
Q_IMPORT_PLUGIN(Phosphor_ComponentsPlugin)
Q_IMPORT_PLUGIN(Phosphor_DesignPlugin)

using namespace PlasmaZones;

/**
 * @brief A zone highlight change animates in place on the zone overlay.
 *
 * The daemon re-stamps the zone list of each overlay slot on every highlight
 * change (OverlayService::restampZoneHighlights writes a new `zones` list from
 * patchZonesWithHighlight). The zone delegates must survive that write, or the
 * Behavior animations in ZoneItem.qml never run and the highlight switches
 * instantly under every motion profile.
 *
 * Both overlay contents are checked: ZoneOverlayContent (the rectangle overlay)
 * and the ZoneItem fallback of RenderNodeOverlayContent (shown while a shader
 * pack is missing or not ready). The QML comes from the overlay resources of
 * the linked PhosphorEngineRuntime, which is the copy that the daemon loads.
 */
class TestZoneOverlayHighlightMotion : public QObject
{
    Q_OBJECT

private:
    static constexpr qreal kInactiveOpacity = 0.3;
    static constexpr qreal kActiveOpacity = 0.5;
    /// Long enough that a check at cursor-event pace sees the value in flight.
    static constexpr qreal kHighlightDurationMs = 2000.0;

    PhosphorAnimation::PhosphorProfileRegistry m_registry;
    QQmlEngine m_engine;

    static QVariantList twoZones()
    {
        return {TestHelpers::makeZone(QStringLiteral("z1"), 0, 0, 200, 200, 1, false),
                TestHelpers::makeZone(QStringLiteral("z2"), 200, 0, 200, 200, 2, false)};
    }

    /// The ZoneItem under @p item that shows zone number @p zoneNumber.
    static QQuickItem* findZoneItem(QQuickItem* item, int zoneNumber)
    {
        if (!item) {
            return nullptr;
        }
        const QVariant number = item->property("zoneNumber");
        if (number.isValid() && item->property("isHighlighted").isValid() && number.toInt() == zoneNumber) {
            return item;
        }
        const auto children = item->childItems();
        for (QQuickItem* child : children) {
            if (QQuickItem* found = findZoneItem(child, zoneNumber)) {
                return found;
            }
        }
        return nullptr;
    }

    /// The zone background: the ZoneItem's Rectangle child that carries the
    /// highlight opacity Behavior.
    static QQuickItem* background(QQuickItem* zoneItem)
    {
        const auto children = zoneItem->childItems();
        for (QQuickItem* child : children) {
            if (child->property("radius").isValid() && child->property("border").isValid()) {
                return child;
            }
        }
        return nullptr;
    }

    /// The overlay content inside a host Item. The host is loaded from the same
    /// qrc directory as the overlay files, so the directory's types resolve as
    /// they do for the daemon's slot.
    std::unique_ptr<QQuickItem> createHost(const QString& contentType, QString* errors)
    {
        QQmlComponent component(&m_engine);
        component.setData(QStringLiteral("import QtQuick\n"
                                         "Item {\n"
                                         "    width: 400; height: 200\n"
                                         "    property alias content: c\n"
                                         "    %1 { id: c }\n"
                                         "}\n")
                              .arg(contentType)
                              .toUtf8(),
                          QUrl(QStringLiteral("qrc:/phosphor-engine-runtime/overlay/TestHost.qml")));
        std::unique_ptr<QQuickItem> host(qobject_cast<QQuickItem*>(component.create()));
        *errors = component.errorString();
        return host;
    }

private Q_SLOTS:
    void initTestCase()
    {
        // org.phosphor.animation is a dynamic module in the build tree's qml/
        // root, next to bin/ (see test_shared_module_load).
        m_engine.addImportPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../qml"));

        PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(&m_registry);
        PhosphorAnimation::Profile profile;
        profile.duration = kHighlightDurationMs;
        m_registry.registerProfile(QStringLiteral("widget.zoneHighlight"), profile);

        QVERIFY2(QFile::exists(QStringLiteral(":/phosphor-engine-runtime/overlay/ZoneOverlayContent.qml")),
                 "the overlay resources of PhosphorEngineRuntime are not loaded");
    }

    void cleanupTestCase()
    {
        m_registry.clear();
        PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(nullptr);
    }

    void highlightAnimatesInPlace_data()
    {
        QTest::addColumn<QString>("contentType");
        QTest::newRow("rectangle overlay") << QStringLiteral("ZoneOverlayContent");
        // No shaderSource, so the ZoneItem fallback is what is on screen.
        QTest::newRow("shader overlay fallback") << QStringLiteral("RenderNodeOverlayContent");
    }

    void highlightAnimatesInPlace()
    {
        QFETCH(QString, contentType);

        QString errors;
        const auto host = createHost(contentType, &errors);
        QVERIFY2(host, qPrintable(errors));
        auto* content = host->property("content").value<QQuickItem*>();
        QVERIFY(content);
        content->setProperty("activeOpacity", kActiveOpacity);
        content->setProperty("inactiveOpacity", kInactiveOpacity);
        // The shader overlay lights the zone under the cursor while nothing is
        // highlighted. Keep the cursor off every zone.
        if (content->property("mousePosition").isValid()) {
            content->setProperty("mousePosition", QPointF(-100, -100));
        }

        // The first push of the zone list, as updateOverlayWindow writes it.
        PhosphorEngineRuntime::writeQmlProperty(content, QString(PhosphorEngineRuntime::OverlayQmlPropertyNames::Zones),
                                                twoZones());

        const QPointer<QQuickItem> zoneItem = findZoneItem(content, 1);
        QVERIFY(zoneItem);
        QQuickItem* zoneBackground = background(zoneItem);
        QVERIFY(zoneBackground);
        QCOMPARE(zoneItem->property("isHighlighted").toBool(), false);
        QCOMPARE(zoneBackground->opacity(), kInactiveOpacity);

        // A highlight change, as OverlayService::highlightZone does it: write
        // the id, then re-stamp the list that the slot holds.
        PhosphorEngineRuntime::writeQmlProperty(
            content, QString(PhosphorEngineRuntime::OverlayQmlPropertyNames::HighlightedZoneId), QStringLiteral("z1"));
        const QVariantList current =
            content->property(PhosphorEngineRuntime::OverlayQmlPropertyNames::Zones.data()).toList();
        const QVariantList restamped = PhosphorEngineRuntime::patchZonesWithHighlight(current, content);
        QVERIFY(restamped != current);
        PhosphorEngineRuntime::writeQmlProperty(content, QString(PhosphorEngineRuntime::OverlayQmlPropertyNames::Zones),
                                                restamped);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

        // The delegate survives the re-stamp. A rebuilt delegate starts at its
        // end value, so its Behavior never runs.
        QVERIFY2(zoneItem, "the zone delegate was rebuilt by the highlight change");
        QCOMPARE(findZoneItem(content, 1), zoneItem.data());
        QCOMPARE(zoneItem->property("isHighlighted").toBool(), true);

        // The Behavior runs: the opacity is between the two ends for a while,
        // then settles on the active opacity.
        QTRY_VERIFY_WITH_TIMEOUT(zoneBackground->opacity() > kInactiveOpacity + 0.01
                                     && zoneBackground->opacity() < kActiveOpacity - 0.01,
                                 1000);
        QTRY_COMPARE_WITH_TIMEOUT(zoneBackground->opacity(), kActiveOpacity, int(kHighlightDurationMs) * 3);
    }
};

QTEST_MAIN(TestZoneOverlayHighlightMotion)
#include "test_zone_overlay_highlight_motion.moc"
