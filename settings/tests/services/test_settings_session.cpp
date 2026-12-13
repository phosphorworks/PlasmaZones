// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_settings_session.cpp
 * @brief SettingsSession owns the load, the save and the dirty tracking.
 *
 * The session runs over real services: Settings in an isolated config home,
 * a PageRegistry with no ApplicationController, and the staging of the
 * virtual screens and the orders. ctest gives each test a private session
 * bus where no daemon answers, so every daemon call fails at once. The cases
 * pin what an edit marks, what a load, a save and a factory reset do to the
 * marks, and how an external change keeps the edits.
 */

#include <QSignalSpy>
#include <QTest>

#include "common/engineruntimenamespace.h"
#include "common/hostsettings.h"
#include "helpers/IsolatedConfigGuard.h"
#include "pages/namedworkspaces.h"
#include "pages/placementorder.h"
#include "pages/settingscatalog.h"
#include "pages/virtualscreenstaging.h"
#include "services/layoutstore.h"
#include "services/pageregistry.h"
#include "services/settingssession.h"
#include "services/stagingservice.h"
#include "utils/screenhelper.h"

#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/LayoutBundleBuilder.h>
#include <PhosphorEngineRuntime/ScreenRenameHold.h>
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorLayoutApi/LayoutSourceBundle.h>
#include <PhosphorRules/RuleStore.h>
#include <PhosphorScreens/VirtualScreen.h>
#include <PhosphorTiles/AlgorithmRegistry.h>
#include <PhosphorZones/AssignmentEntry.h>
#include <PhosphorZones/LayoutRegistry.h>
#include <PhosphorZones/ScrollingTemplateStore.h>

#include <memory>
#include <optional>

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace {

/// Tells Fixture that the test holds the IsolatedConfigGuard itself.
struct CallerConfig
{
};

/// The session and the services that it holds, in an isolated config home.
struct Fixture
{
    std::optional<IsolatedConfigGuard> guard{std::in_place};
    PhosphorTiles::AlgorithmRegistry algorithms{nullptr};
    PhosphorZones::ScrollingTemplateStore templates{ConfigDefaults::scrollingTemplatesSubdir()};
    PhosphorRules::RuleStore rules{ConfigDefaults::rulesFilePath()};
    PhosphorZones::LayoutRegistry layouts{&rules, ConfigDefaults::layoutsSubdir()};
    PhosphorLayout::LayoutSourceBundle sources;
    LayoutStore store{layouts, sources, templates};
    Settings settings{&rules, nullptr};
    HostSettings hostSettings{&settings};
    PageRegistry pages;
    StagingService staging;
    ScreenHelper screens{&settings, nullptr};
    SettingsCatalog catalog{store};
    NamedWorkspaces workspaces{settings, hostSettings,
                               [] {
                                   return false;
                               },
                               20};
    VirtualScreenStaging virtualScreens;
    PlacementOrder snappingOrder{settings, PlacementOrder::Mode::Snapping, noCandidates()};
    PlacementOrder tilingOrder{settings, PlacementOrder::Mode::Tiling, noCandidates()};
    PlacementOrder scrollingOrder{settings, PlacementOrder::Mode::Scrolling, noCandidates()};
    SettingsSession::Services services;
    std::unique_ptr<SettingsSession> session;

    Fixture()
    {
        init();
    }

    /// For a test that reads the config home after the fixture is gone. The
    /// caller holds the guard of the config home.
    explicit Fixture(CallerConfig)
        : guard()
    {
        init();
    }

    void init()
    {
        PhosphorEngineRuntime::buildStandardLayoutSourceBundle(sources, &layouts, &algorithms, &templates);
        services.settings = &settings;
        services.pages = &pages;
        services.staging = &staging;
        services.screens = &screens;
        services.localRuleStore = &rules;
        services.layoutStore = &store;
        services.catalog = &catalog;
        services.workspaces = &workspaces;
        services.virtualScreens = &virtualScreens;
        services.snappingOrder = &snappingOrder;
        services.tilingOrder = &tilingOrder;
        services.scrollingOrder = &scrollingOrder;
        session = std::make_unique<SettingsSession>(services);
        session->connectSettingsEdits();
        pages.setActivePage(QStringLiteral("general"));
    }

    static PlacementOrder::Candidates noCandidates()
    {
        return [](bool) {
            return QVariantList();
        };
    }

    /// A frame rate that differs from the committed one.
    int editedFrameRate() const
    {
        return settings.shaderFrameRate() == 30 ? 45 : 30;
    }
};

/// Runs the queued work of the current event-loop turn.
void settle()
{
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
}

} // namespace

class TestSettingsSession : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// A Settings edit marks the active page, and the reconcile of the next
    /// turn keeps the mark while the value differs from the saved one.
    void edit_marksTheActivePage()
    {
        Fixture f;
        QVERIFY(!f.session->needsSave());
        f.settings.setShaderFrameRate(f.editedFrameRate());
        QCOMPARE(f.pages.dirtyPages(), QStringList{QStringLiteral("general")});
        QVERIFY(f.session->isPageDirty(QStringLiteral("general")));
        settle();
        QCOMPARE(f.pages.dirtyPages(), QStringList{QStringLiteral("general")});
    }

    /// A value edited back to the saved one drops the mark on the next turn.
    void editBackToSaved_dropsTheMark()
    {
        Fixture f;
        const int saved = f.settings.shaderFrameRate();
        f.settings.setShaderFrameRate(f.editedFrameRate());
        f.settings.setShaderFrameRate(saved);
        QVERIFY(f.session->needsSave());
        settle();
        QVERIFY(!f.session->needsSave());
    }

    /// A load adopts the file: the edit is gone, and the NOTIFYs of the load
    /// are not edits.
    void load_dropsTheEditsAndMarksNothing()
    {
        Fixture f;
        const int saved = f.settings.shaderFrameRate();
        f.settings.setShaderFrameRate(f.editedFrameRate());
        f.session->load();
        QCOMPARE(f.settings.shaderFrameRate(), saved);
        QVERIFY(!f.session->needsSave());
        QVERIFY(!f.session->loading());
    }

    /// A save writes the file and clears the marks. The saving flag holds for
    /// one more turn, and savingFinished comes after it, once.
    void save_writesClearsAndFinishesOnTheNextTurn()
    {
        Fixture f;
        const int edited = f.editedFrameRate();
        f.settings.setShaderFrameRate(edited);
        QSignalSpy finished(f.session.get(), &SettingsSession::savingFinished);
        QSignalSpy writeFailed(f.session.get(), &SettingsSession::configWriteFailed);
        f.session->save();
        QVERIFY(!f.session->needsSave());
        QVERIFY(f.session->saving());
        QCOMPARE(finished.count(), 0);
        settle();
        QVERIFY(!f.session->saving());
        QCOMPARE(finished.count(), 1);
        QCOMPARE(writeFailed.count(), 0);
        f.session->load();
        QCOMPARE(f.settings.shaderFrameRate(), edited);
    }

    /// An edit while the save runs is the save's own echo, not an edit.
    void editWhileSaving_marksNothing()
    {
        Fixture f;
        f.settings.setShaderFrameRate(f.editedFrameRate());
        f.session->save();
        QVERIFY(f.session->saving());
        f.session->onSettingsPropertyChanged();
        QVERIFY(!f.session->needsSave());
        settle();
    }

    /// A per-screen override edit has no manifest key, so it latches the
    /// reconcile off, and the mark stays.
    void perScreenEdit_latchesTheReconcile()
    {
        Fixture f;
        f.settings.setPerScreenAutotileSetting(QStringLiteral("DP-1"), QStringLiteral("MasterCount"), 3);
        QCOMPARE(f.pages.dirtyPages(), QStringList{QStringLiteral("general")});
        QVERIFY(f.pages.valueBlindDirty());
        settle();
        QCOMPARE(f.pages.dirtyPages(), QStringList{QStringLiteral("general")});
    }

    /// An external change with no edits is a load. With edits, the untouched
    /// keys are adopted and the edit and its mark stay.
    void externalChange_keepsTheEdits()
    {
        Fixture f;
        const int edited = f.editedFrameRate();
        f.settings.setShaderFrameRate(edited);
        QVERIFY(QMetaObject::invokeMethod(f.session.get(), "onExternalSettingsChanged"));
        QCOMPARE(f.settings.shaderFrameRate(), edited);
        QVERIFY(f.session->needsSave());

        Fixture clean;
        QVERIFY(QMetaObject::invokeMethod(clean.session.get(), "onExternalSettingsChanged"));
        QVERIFY(!clean.session->needsSave());
    }

    /// A Discard of a page writes the saved values back into the document of
    /// the config backend, which leaves the backend dirty. Closing the app
    /// then keeps a change that another process saved in the meantime.
    void closingAfterADiscard_keepsAnotherWritersChange()
    {
        IsolatedConfigGuard guard;
        auto f = std::make_unique<Fixture>(CallerConfig{});
        const int savedRate = f->settings.shaderFrameRate();
        const bool scrollingWasOn = f->settings.scrollingEnabled();
        f->settings.setShaderFrameRate(f->editedFrameRate());
        f->session->discardPage(QStringLiteral("general"));
        QCOMPARE(f->settings.shaderFrameRate(), savedRate);
        {
            Settings other;
            other.setScrollingEnabled(!scrollingWasOn);
            QVERIFY(other.save());
        }
        f.reset();
        Settings next;
        QCOMPARE(next.scrollingEnabled(), !scrollingWasOn);
        QCOMPARE(next.shaderFrameRate(), savedRate);
    }

    /// An external change of a per-screen override, while a page has an
    /// edit, shows at once, and the edit stays. A Save of the edit then
    /// keeps the external override in the file. Before, the override did not
    /// show until the next load, and the Save removed it from the file.
    void externalPerScreenChange_showsAndSurvivesASave()
    {
        Fixture f;
        const QString screen = QStringLiteral("DP-2");
        const QString key = QStringLiteral("MasterCount");
        const int edited = f.editedFrameRate();
        f.settings.setShaderFrameRate(edited);
        QVERIFY(f.session->needsSave());
        {
            // Another process, such as the daemon, saves an override.
            Settings other;
            other.setPerScreenAutotileSetting(screen, key, 4);
            QVERIFY(other.save());
        }
        QVERIFY(QMetaObject::invokeMethod(f.session.get(), "onExternalSettingsChanged"));
        QVERIFY(f.session->needsSave());
        QCOMPARE(f.settings.shaderFrameRate(), edited);
        QCOMPARE(f.settings.getPerScreenAutotileSettings(screen).value(key).toInt(), 4);

        f.session->save();
        settle();
        QVERIFY(!f.session->needsSave());
        Settings disk;
        QCOMPARE(disk.shaderFrameRate(), edited);
        QCOMPARE(disk.getPerScreenAutotileSettings(screen).value(key).toInt(), 4);
    }

    /// A per-screen edit kept across an external change of another screen's
    /// override: both reach the file at the next Save.
    void perScreenEdit_survivesAnExternalChangeOfAnotherScreen()
    {
        Fixture f;
        const QString key = QStringLiteral("MasterCount");
        f.settings.setPerScreenAutotileSetting(QStringLiteral("DP-1"), key, 3);
        QVERIFY(f.session->needsSave());
        {
            Settings other;
            other.setPerScreenAutotileSetting(QStringLiteral("DP-2"), key, 4);
            QVERIFY(other.save());
        }
        QVERIFY(QMetaObject::invokeMethod(f.session.get(), "onExternalSettingsChanged"));
        QVERIFY(f.session->needsSave());
        QCOMPARE(f.settings.getPerScreenAutotileSettings(QStringLiteral("DP-1")).value(key).toInt(), 3);
        QCOMPARE(f.settings.getPerScreenAutotileSettings(QStringLiteral("DP-2")).value(key).toInt(), 4);

        f.session->save();
        settle();
        QVERIFY(!f.session->needsSave());
        Settings disk;
        QCOMPARE(disk.getPerScreenAutotileSettings(QStringLiteral("DP-1")).value(key).toInt(), 3);
        QCOMPARE(disk.getPerScreenAutotileSettings(QStringLiteral("DP-2")).value(key).toInt(), 4);
    }

    /// An override that another process removes stays removed across a
    /// reload that keeps a per-screen edit of another screen, and across the
    /// next save.
    void externalPerScreenRemoval_survivesASave()
    {
        IsolatedConfigGuard guard;
        const QString key = QStringLiteral("MasterCount");
        {
            Settings first;
            first.setPerScreenAutotileSetting(QStringLiteral("DP-2"), key, 4);
            QVERIFY(first.save());
        }
        Settings settings;
        settings.setPerScreenAutotileSetting(QStringLiteral("DP-1"), key, 3);
        {
            Settings other;
            other.clearPerScreenAutotileSettings(QStringLiteral("DP-2"));
            QVERIFY(other.save());
        }
        settings.reloadPreservingLocalEdits();
        QVERIFY(!settings.hasPerScreenAutotileSettings(QStringLiteral("DP-2")));
        QCOMPARE(settings.getPerScreenAutotileSettings(QStringLiteral("DP-1")).value(key).toInt(), 3);
        QVERIFY(settings.save());
        Settings disk;
        QVERIFY(!disk.hasPerScreenAutotileSettings(QStringLiteral("DP-2")));
        QCOMPARE(disk.getPerScreenAutotileSettings(QStringLiteral("DP-1")).value(key).toInt(), 3);
    }

    /// A local removal of an override stays across a reload that adopts an
    /// external change of another screen.
    void localPerScreenRemoval_survivesAnExternalChange()
    {
        IsolatedConfigGuard guard;
        const QString key = QStringLiteral("MasterCount");
        {
            Settings first;
            first.setPerScreenAutotileSetting(QStringLiteral("DP-1"), key, 3);
            QVERIFY(first.save());
        }
        Settings settings;
        settings.clearPerScreenAutotileSettings(QStringLiteral("DP-1"));
        {
            Settings other;
            other.setPerScreenAutotileSetting(QStringLiteral("DP-2"), key, 4);
            QVERIFY(other.save());
        }
        settings.reloadPreservingLocalEdits();
        QVERIFY(!settings.hasPerScreenAutotileSettings(QStringLiteral("DP-1")));
        QCOMPARE(settings.getPerScreenAutotileSettings(QStringLiteral("DP-2")).value(key).toInt(), 4);
    }

    /// A reload that adopts a per-screen change announces it once, and a
    /// reload that adopts nothing announces nothing.
    void adoptedPerScreenChange_isAnnouncedOnce()
    {
        IsolatedConfigGuard guard;
        Settings settings;
        QSignalSpy autotile(&settings, &Settings::perScreenAutotileSettingsChanged);
        QSignalSpy any(&settings, &Settings::settingsChanged);
        settings.reloadPreservingLocalEdits();
        QCOMPARE(autotile.count(), 0);
        QCOMPARE(any.count(), 0);
        {
            Settings other;
            other.setPerScreenAutotileSetting(QStringLiteral("DP-2"), QStringLiteral("MasterCount"), 4);
            QVERIFY(other.save());
        }
        settings.reloadPreservingLocalEdits();
        QCOMPARE(autotile.count(), 1);
        QCOMPARE(any.count(), 1);
    }

    /// A reload that keeps the unsaved edits adopts the virtual screens that
    /// another process saved, and announces them.
    void adoptedVirtualScreens_areAnnounced()
    {
        IsolatedConfigGuard guard;
        Settings settings;
        QSignalSpy changed(&settings, &Settings::virtualScreenConfigsChanged);
        const QString physical = QStringLiteral("DP-3");
        PhosphorScreens::VirtualScreenConfig config;
        config.physicalScreenId = physical;
        for (int i = 0; i < 2; ++i) {
            PhosphorScreens::VirtualScreenDef def;
            def.id = physical + QStringLiteral("/vs:") + QString::number(i);
            def.physicalScreenId = physical;
            def.displayName = i == 0 ? QStringLiteral("Left") : QStringLiteral("Right");
            def.region = QRectF(i * 0.5, 0.0, 0.5, 1.0);
            def.index = i;
            config.screens.append(def);
        }
        {
            Settings other;
            QVERIFY(other.setVirtualScreenConfig(physical, config));
            QVERIFY(other.save());
        }
        settings.reloadPreservingLocalEdits();
        QCOMPARE(settings.virtualScreenConfig(physical).screens.size(), 2);
        QCOMPARE(changed.count(), 1);
        settings.reloadPreservingLocalEdits();
        QCOMPARE(changed.count(), 1);

        // During a screen rename, the announcement waits for its end.
        {
            Settings other;
            QVERIFY(other.setVirtualScreenConfig(physical, PhosphorScreens::VirtualScreenConfig{physical, {}}));
            QVERIFY(other.save());
        }
        PhosphorEngineRuntime::ScreenRenameHold::begin(settings);
        settings.reloadPreservingLocalEdits();
        QVERIFY(settings.virtualScreenConfig(physical).screens.isEmpty());
        QCOMPARE(changed.count(), 1);
        PhosphorEngineRuntime::ScreenRenameHold::end(settings);
        QCOMPARE(changed.count(), 2);
    }

    /// A factory reset writes the defaults and leaves the config pages
    /// clean. With no daemon, the quick layout slots of each mode cannot be
    /// read, so each Quick Shortcuts page reports the reset as refused.
    void defaults_resetsAndReportsTheUnreadableSlots()
    {
        Fixture f;
        const int defaultRate = f.settings.shaderFrameRate();
        f.settings.setShaderFrameRate(f.editedFrameRate());
        f.session->save();
        settle();
        QVERIFY(f.settings.shaderFrameRate() != defaultRate);
        QSignalSpy refused(f.session.get(), &SettingsSession::pageResetFailed);
        f.session->defaults();
        QCOMPARE(f.settings.shaderFrameRate(), defaultRate);
        QVERIFY(!f.session->isPageDirty(QStringLiteral("general")));
        QCOMPARE(refused.count(), 3);
        for (const QList<QVariant>& args : refused) {
            QCOMPARE(args.at(1).toString(), QString(SettingsSession::ReasonDaemonUnreachable));
        }
    }
};

QTEST_MAIN(TestSettingsSession)
#include "test_settings_session.moc"
