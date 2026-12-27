// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plasmazoneseffect/windowclasspredicates.h"

#include <QString>
#include <QTest>

using namespace PlasmaZones::WindowClassPredicates;

class TestWindowClassPredicates : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void recognizesDaemonOverlay()
    {
        QVERIFY(isOwnOverlayClass(QStringLiteral("plasmazonesd")));
        QVERIFY(isOwnOverlayClass(QStringLiteral("plasmazonesd plasmazonesd")));
        QVERIFY(isOwnOverlayClass(QStringLiteral("PlasmaZonesD")));
        QVERIFY(isOwnPassthroughOverlayClass(QStringLiteral("plasmazonesd")));
        QVERIFY(isOwnPassthroughOverlayClass(QStringLiteral("plasmazonesd plasmazonesd")));
    }

    void recognizesMullionAsOwnOverlayButNotPassthrough()
    {
        const QStringList mullionClasses = {
            QStringLiteral("mullion"),
            QStringLiteral("Mullion"),
            QStringLiteral("org.phosphor_works.Mullion"),
            QStringLiteral("org.phosphor_works.mullion"),
            QStringLiteral("mullion org.phosphor_works.Mullion"),
            QStringLiteral("org.phosphor_works.Mullion org.phosphor_works.Mullion"),
        };

        for (const QString& cls : mullionClasses) {
            QVERIFY2(isOwnOverlayClass(cls), qPrintable(cls));
            QVERIFY2(!isOwnPassthroughOverlayClass(cls), qPrintable(cls));
        }
    }

    void rejectsSettingsAndUnrelatedClasses()
    {
        const QStringList normalClasses = {
            QString(),
            QStringLiteral("plasmazones-settings"),
            QStringLiteral("org.phosphor_works.Facet"),
            QStringLiteral("plasmazones-settings org.phosphor_works.Facet"),
            QStringLiteral("mullion-viewer"),
            QStringLiteral("vermullion"),
            QStringLiteral("firefox"),
            QStringLiteral("org.kde.konsole"),
        };

        for (const QString& cls : normalClasses) {
            QVERIFY2(!isOwnOverlayClass(cls), qPrintable(cls));
            QVERIFY2(!isOwnPassthroughOverlayClass(cls), qPrintable(cls));
        }
    }
};

QTEST_GUILESS_MAIN(TestWindowClassPredicates)
#include "test_window_class_predicates.moc"
