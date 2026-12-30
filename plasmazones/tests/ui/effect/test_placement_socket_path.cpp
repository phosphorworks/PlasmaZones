// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_placement_socket_path.cpp
 * @brief Unit tests for KWin effect placement role socket path resolution
 *        (kwin-effect/compositor/placementsocketpath.h).
 */

#include "compositor/placementsocketpath.h"

#include <QFile>
#include <QString>
#include <QTest>

#include <cstddef>
#include <sys/un.h>

using PlasmaZones::PlacementSocketPath::resolveEffectPlacementSocketPath;
using PlasmaZones::PlacementSocketPath::resolveEffectWindowScreenSocketPath;

class TestPlacementSocketPath : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void envOverrideTakesPrecedenceAndTrimsWhitespace()
    {
        const QString resolved = resolveEffectPlacementSocketPath(
            QStringLiteral("  /tmp/custom-placement.sock  "), QStringLiteral("wayland-1"),
            QStringLiteral("/run/user/1000"), QStringLiteral("/run/user/1000/phosphor-placement-wayland-0.sock"));
        QCOMPARE(resolved, QStringLiteral("/tmp/custom-placement.sock"));
    }

    void headlessNestedSessionUsesWaylandServerSocketName()
    {
        // Headless nested kwin_wayland has WAYLAND_DISPLAY unset, so fallback would
        // point at wayland-0. Server socketName() must win.
        const QString resolved = resolveEffectPlacementSocketPath(
            QString(), QStringLiteral("pznested"), QStringLiteral("/tmp/pz-nested/runtime"),
            QStringLiteral("/tmp/pz-nested/runtime/phosphor-placement-wayland-0.sock"));
        QCOMPARE(resolved, QStringLiteral("/tmp/pz-nested/runtime/phosphor-placement-pznested.sock"));
    }

    void visibleNestedSessionIgnoresHostWaylandDisplayFallback()
    {
        // Visible nested kwin_wayland inherits host WAYLAND_DISPLAY=wayland-0, so
        // fallback points at the host display. Server socketName() must isolate it.
        const QString resolved = resolveEffectPlacementSocketPath(
            QString(), QStringLiteral("pznested-42"), QStringLiteral("/tmp/pz-nested/runtime/"),
            QStringLiteral("/run/user/1000/phosphor-placement-wayland-0.sock"));
        QCOMPARE(resolved, QStringLiteral("/tmp/pz-nested/runtime/phosphor-placement-pznested-42.sock"));
    }

    void nonWaylandZeroPlasmaSessionResolvesServerDisplay()
    {
        const QString resolved =
            resolveEffectPlacementSocketPath(QString(), QStringLiteral("wayland-1"), QStringLiteral("/run/user/1000"),
                                             QStringLiteral("/run/user/1000/phosphor-placement-wayland-0.sock"));
        QCOMPARE(resolved, QStringLiteral("/run/user/1000/phosphor-placement-wayland-1.sock"));
    }

    void absoluteServerSocketInsideRuntimeDirNormalizesSameDisplayName()
    {
        const QString resolved = resolveEffectPlacementSocketPath(QString(), QStringLiteral("/run/user/1000/wayland-1"),
                                                                  QStringLiteral("/run/user/1000"), QString());
        QCOMPARE(resolved, QStringLiteral("/run/user/1000/phosphor-placement-wayland-1.sock"));
    }

    void relativeOrEmptyRuntimeDirReturnsEmptyWhenServerSocketPresent()
    {
        QVERIFY(resolveEffectPlacementSocketPath(QString(), QStringLiteral("wayland-1"), QString(),
                                                 QStringLiteral("/fallback.sock"))
                    .isEmpty());
        QVERIFY(resolveEffectPlacementSocketPath(QString(), QStringLiteral("wayland-1"),
                                                 QStringLiteral("relative/runtime"), QStringLiteral("/fallback.sock"))
                    .isEmpty());
    }

    void overlongSunPathReturnsEmpty()
    {
        const QString longDir =
            QStringLiteral("/") + QString(static_cast<qsizetype>(sizeof(sockaddr_un::sun_path)), QLatin1Char('a'));
        const QString resolved =
            resolveEffectPlacementSocketPath(QString(), QStringLiteral("wayland-1"), longDir, QStringLiteral("/fb"));
        QVERIFY(resolved.isEmpty());
    }

    void emptyServerSocketNameFallsBackToRoleSocketPath()
    {
        const QString fallback = QStringLiteral("/run/user/1000/phosphor-placement-wayland-0.sock");
        const QString resolved =
            resolveEffectPlacementSocketPath(QString(), QString(), QStringLiteral("/run/user/1000"), fallback);
        QCOMPARE(resolved, fallback);
    }

    void windowScreenSocketPathFollowsSamePrecedence()
    {
        QCOMPARE(resolveEffectWindowScreenSocketPath(QStringLiteral(" /tmp/custom-screens.sock "),
                                                     QStringLiteral("wayland-1"), QStringLiteral("/run/user/1000"),
                                                     QStringLiteral("/fallback.sock")),
                 QStringLiteral("/tmp/custom-screens.sock"));
        QCOMPARE(resolveEffectWindowScreenSocketPath(QString(), QStringLiteral("pznested"),
                                                     QStringLiteral("/tmp/pz-nested/runtime"),
                                                     QStringLiteral("/fallback.sock")),
                 QStringLiteral("/tmp/pz-nested/runtime/plasmazones-screens-pznested.sock"));
        QCOMPARE(
            resolveEffectWindowScreenSocketPath(QString(), QString(), QStringLiteral("/run/user/1000"),
                                                QStringLiteral("/run/user/1000/plasmazones-screens-wayland-0.sock")),
            QStringLiteral("/run/user/1000/plasmazones-screens-wayland-0.sock"));
    }
};

QTEST_GUILESS_MAIN(TestPlacementSocketPath)
#include "test_placement_socket_path.moc"
