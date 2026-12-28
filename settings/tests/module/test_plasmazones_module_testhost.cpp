// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The `plasmazones` module plugin passes the checks of phosphor-control's
// ModuleTestHost. The `placement` module plugin of the build is the target of
// its sections, so each section fits a slot that placement offers. The test
// runs in a process of its own, because ModuleTestHost loads its own copy of
// the plugin.

#include "PlasmaZonesModuleHarness.h"

#include <PhosphorControl/ModuleTestHost.h>

#include <QTest>

using namespace PlasmaZones::TestHelpers;

class TestPlasmaZonesModuleTestHost : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // Isolate the placement IPC socket so DaemonController in prepare()
        // never touches an ambient desktop daemon.
        qputenv("PHOSPHOR_PLACEMENT_SOCKET", "/nonexistent/phosphor-placement-testhost.sock");
    }

    /// The checks of phosphor-control pass without calling initPlasmaZonesHost()
    /// or installPlasmaZonesPlacementSettingsHost() beforehand:
    ///  - Prepare phase (IControlModulePrepare)
    ///  - The metadata.
    ///  - The registration.
    ///  - The QML sources (including header controls).
    ///  - The apply and discard round.
    ///  - The slots of the sections on the pages of placement.
    void moduleTestHost_passes()
    {
        PhosphorControl::ModuleTestHost host(plasmaZonesModulePath());
        host.setStagingDirectory(moduleStagingDirectory());
        host.addTargetModule(placementModulePath());
        const QStringList problems = host.run();
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char('\n'))));
    }
};

QTEST_MAIN(TestPlasmaZonesModuleTestHost)
#include "test_plasmazones_module_testhost.moc"
