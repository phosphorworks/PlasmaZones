// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_search_index.cpp
 * @brief What the global search of the settings app finds, and where it lands.
 *
 * The cases seed a SearchController the way main.cpp does, with every page of
 * the app registered, and pin one result of each kind of entry: a setting, a
 * section, an advanced-only setting, a page found by a keyword (also the
 * About page of the app shell), a section of
 * the plasmazones module on a page of the placement module and its rows, the
 * entries that only a build with KDE Frameworks has, and the app action. The
 * last cases check the labels in German, from the catalogs of the modules.
 */

#include <QTest>

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/SearchController.h>
#include <PhosphorControl/SearchEntry.h>

#include "app/modulelabels.h"
#include "pageadapter.h"
#include "search/searchcatalog.h"

using PhosphorControl::SearchEntry;

namespace {

/// Every page id that the app registers, in a build without KDE Frameworks.
const QStringList kPages{
    QStringLiteral("overview"),
    QStringLiteral("profiles"),
    QStringLiteral("general"),
    QStringLiteral("virtualscreens"),
    QStringLiteral("placement"),
    QStringLiteral("appearance"),
    QStringLiteral("decorations"),
    QStringLiteral("animations"),
    QStringLiteral("rules"),
    QStringLiteral("editor"),
    QStringLiteral("about"),
    QStringLiteral("snapping"),
    QStringLiteral("tiling"),
    QStringLiteral("scrolling"),
    QStringLiteral("snapping-simple"),
    QStringLiteral("snapping-layouts"),
    QStringLiteral("snapping-overlay-behavior"),
    QStringLiteral("snapping-zoneselector"),
    QStringLiteral("snapping-window-behavior"),
    QStringLiteral("snapping-config-cat"),
    QStringLiteral("snapping-ordering"),
    QStringLiteral("snapping-shortcuts"),
    QStringLiteral("tiling-simple"),
    QStringLiteral("tiling-library"),
    QStringLiteral("tiling-behavior"),
    QStringLiteral("tiling-algorithm"),
    QStringLiteral("tiling-config-cat"),
    QStringLiteral("tiling-ordering"),
    QStringLiteral("tiling-shortcuts"),
    QStringLiteral("scrolling-simple"),
    QStringLiteral("scrolling-templates"),
    QStringLiteral("scrolling-columns"),
    QStringLiteral("scrolling-tabs"),
    QStringLiteral("scrolling-window"),
    QStringLiteral("scrolling-zoneselector"),
    QStringLiteral("scrolling-config-cat"),
    QStringLiteral("scrolling-ordering"),
    QStringLiteral("scrolling-shortcuts"),
    QStringLiteral("animations-simple"),
    QStringLiteral("animations-general"),
    QStringLiteral("animations-transitions"),
    QStringLiteral("animations-motion"),
    QStringLiteral("animations-library"),
    QStringLiteral("animations-windows"),
    QStringLiteral("animations-osds"),
    QStringLiteral("animations-overlays"),
    QStringLiteral("animations-desktops"),
    QStringLiteral("animations-shell"),
    QStringLiteral("animations-scrolling"),
    QStringLiteral("animations-window-motion"),
    QStringLiteral("animations-window-dragging"),
    QStringLiteral("animations-side-panels"),
    QStringLiteral("animations-widgets"),
    QStringLiteral("animations-editor"),
    QStringLiteral("animations-presets"),
    QStringLiteral("animations-motionsets"),
    QStringLiteral("animations-shaders"),
    QStringLiteral("window-appearance"),
    QStringLiteral("decorations-surfaces"),
    QStringLiteral("decorations-library"),
    QStringLiteral("decorations-windows"),
    QStringLiteral("decorations-osds"),
    QStringLiteral("decorations-popups"),
    QStringLiteral("decorations-shell"),
    QStringLiteral("decorations-pointer"),
    QStringLiteral("decorations-sets"),
    QStringLiteral("decorations-shaders"),
    QStringLiteral("overlays"),
    QStringLiteral("overlays-appearance"),
    QStringLiteral("overlays-assignments"),
    QStringLiteral("overlays-library"),
    QStringLiteral("overlays-sets"),
    QStringLiteral("overlays-shaders"),
};

/// The pages that only a build with KDE Frameworks registers.
const QStringList kWorkspacePages{
    QStringLiteral("workspaces"),
    QStringLiteral("workspaces-behavior"),
    QStringLiteral("workspaces-named"),
    QStringLiteral("workspaces-shortcuts"),
};

/// An app with @p pages registered, flat, and the search seeded as main.cpp
/// seeds it, with the labels for @p locale.
struct App
{
    explicit App(const QStringList& pages, const QLocale& locale = QLocale(QLocale::English))
        : labels(locale)
    {
        for (const QString& id : pages) {
            // A page with QML: search drops an entry on a page that has none.
            controller.registerPage(new PlasmaZones::PageAdapter(id), QString(), id,
                                    QUrl(QStringLiteral("qrc:/%1.qml").arg(id)));
        }
        search.setLimit(-1);
        PlasmaZones::seedSearchCatalog(&search, labels, *controller.registry());
    }
    PlasmaZones::ModuleLabels labels;
    PhosphorControl::ApplicationController controller;
    PhosphorControl::SearchController search{&controller};

    /// The result of @p query on @p pageId at @p anchor, or an empty map.
    QVariantMap find(const QString& query, const QString& pageId, const QString& anchor)
    {
        search.setQuery(query);
        for (const QVariant& result : search.results()) {
            const QVariantMap map = result.toMap();
            if (map.value(QStringLiteral("pageId")).toString() == pageId
                && map.value(QStringLiteral("anchor")).toString() == anchor) {
                return map;
            }
        }
        return {};
    }
};

int kindOf(const QVariantMap& result)
{
    return result.value(QStringLiteral("kind")).toInt();
}

int modeOf(const QVariantMap& result)
{
    return result.value(QStringLiteral("mode")).toInt();
}

} // namespace

class TestSearchIndex : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// A setting and a section of a page, by their titles.
    void findsSettingsAndSections()
    {
        App app(kPages);
        const QVariantMap setting =
            app.find(QStringLiteral("Grid snapping"), QStringLiteral("editor"), QStringLiteral("editorGridSnapping"));
        QCOMPARE(setting.value(QStringLiteral("title")).toString(), QStringLiteral("Grid snapping"));
        QCOMPARE(kindOf(setting), static_cast<int>(SearchEntry::Kind::Setting));
        QCOMPARE(modeOf(setting), static_cast<int>(SearchEntry::Mode::Both));
        // And by a keyword.
        QVERIFY(!app.find(QStringLiteral("neighbor"), QStringLiteral("editor"), QStringLiteral("editorEdgeSnapping"))
                     .isEmpty());
        const QVariantMap section =
            app.find(QStringLiteral("Fill on Drop"), QStringLiteral("editor"), QStringLiteral("editorFillOnDrop"));
        QCOMPARE(kindOf(section), static_cast<int>(SearchEntry::Kind::Section));
    }

    /// A row that only advanced mode shows, on a page of both modes.
    void marksAdvancedRows()
    {
        App app(kPages);
        const QVariantMap row =
            app.find(QStringLiteral("Frame rate"), QStringLiteral("general"), QStringLiteral("frameRate"));
        QCOMPARE(modeOf(row), static_cast<int>(SearchEntry::Mode::AdvancedOnly));
    }

    /// A page by a keyword that is not in its title, and an untranslated
    /// proper noun.
    void findsPagesByTheirKeywords()
    {
        App app(kPages);
        QCOMPARE(kindOf(app.find(QStringLiteral("magnet"), QStringLiteral("snapping-simple"), QString())),
                 static_cast<int>(SearchEntry::Kind::Page));
        QVERIFY(!app.find(QStringLiteral("niri"), QStringLiteral("scrolling-simple"), QString()).isEmpty());
        QVERIFY(!app.find(QStringLiteral("vulkan"), QStringLiteral("general"), QString()).isEmpty());
    }

    /// The About page of the app shell by its keywords.
    void findsTheAboutPageByItsKeywords()
    {
        App app(kPages);
        QCOMPARE(kindOf(app.find(QStringLiteral("credits"), QStringLiteral("about"), QString())),
                 static_cast<int>(SearchEntry::Kind::Page));
        QVERIFY(!app.find(QStringLiteral("license"), QStringLiteral("about"), QString()).isEmpty());
    }

    /// The Rendering section of the General page and its rows, and the
    /// shell surfaces, which only KWin and Plasma have.
    void findsTheKWinAndPlasmaEntries()
    {
        App app(kPages);
        QCOMPARE(kindOf(app.find(QStringLiteral("Rendering"), QStringLiteral("general"), QStringLiteral("rendering"))),
                 static_cast<int>(SearchEntry::Kind::Section));
        QVERIFY(!app.find(QStringLiteral("Rendering device"), QStringLiteral("general"), QStringLiteral("gpuDevice"))
                     .isEmpty());
        QVERIFY(!app.find(QStringLiteral("vulkan"), QStringLiteral("general"), QStringLiteral("gpuDevice")).isEmpty());
        QVERIFY(!app.find(QStringLiteral("Applet Popup Shown"), QStringLiteral("animations-shell"),
                          QStringLiteral("shell.appletPopup.show"))
                     .isEmpty());
        QVERIFY(!app.find(QStringLiteral("taskbar"), QStringLiteral("decorations-shell"), QString()).isEmpty());
    }

    /// The workspace entries are found where their pages are registered, and
    /// the Rules page has the keyword "workspace" only in a build with KDE
    /// Frameworks, which has the RouteToWorkspace action.
    void findsTheWorkspaceEntriesWhereTheirPagesAre()
    {
        {
            App app(kPages + kWorkspacePages);
            QVERIFY(!app.find(QStringLiteral("Replace KWin desktop shortcuts"), QStringLiteral("workspaces-behavior"),
                              QStringLiteral("workspacesRebindKWinShortcuts"))
                         .isEmpty());
            QVERIFY(!app.find(QStringLiteral("Workspace hint"), QStringLiteral("workspaces-behavior"),
                              QStringLiteral("workspacesSnapBackOsdHint"))
                         .isEmpty());
            QVERIFY(!app.find(QStringLiteral("dynamic workspaces"), QStringLiteral("workspaces-behavior"), QString())
                         .isEmpty());
        }
        App app(kPages);
        const bool rulesHaveTheKeyword =
            !app.find(QStringLiteral("workspace"), QStringLiteral("rules"), QString()).isEmpty();
#ifdef PLASMAZONES_USE_KDE_FRAMEWORKS
        QVERIFY(rulesHaveTheKeyword);
#else
        QVERIFY(!rulesHaveTheKeyword);
#endif
    }

    /// Every module of the app is read, and has the page names that the
    /// registration takes.
    void readsEveryModule()
    {
        const PlasmaZones::ModuleLabels labels{QLocale(QLocale::English)};
        QCOMPARE(labels.modules().size(), PlasmaZones::ModuleLabels::moduleIds().size());
        QCOMPARE(labels.pageName(QStringLiteral("general")), QStringLiteral("General"));
        QCOMPARE(labels.pageName(QStringLiteral("decorations-shell")), QStringLiteral("Shell"));
        // The About page is a page of the plasmazones module. Its search
        // keywords are in searchcatalog.cpp.
        QCOMPARE(labels.pageName(QStringLiteral("about")), QStringLiteral("About"));
        for (const QString& id : kPages + kWorkspacePages) {
            QVERIFY2(!labels.pageName(id).isEmpty(), qPrintable(id));
        }
    }

    /// In German the page names, the search titles and the keywords come
    /// from the catalogs of the modules, and an entry is found by its
    /// translated title.
    void labelsAreTranslated()
    {
        const PlasmaZones::ModuleLabels labels{QLocale(QLocale::German, QLocale::Germany)};
        QCOMPARE(labels.pageName(QStringLiteral("general")), QStringLiteral("Allgemein"));
        App app(kPages, QLocale(QLocale::German, QLocale::Germany));
        const QVariantMap row =
            app.find(QStringLiteral("Rastereinrasten"), QStringLiteral("editor"), QStringLiteral("editorGridSnapping"));
        QCOMPARE(row.value(QStringLiteral("title")).toString(), QStringLiteral("Rastereinrasten"));
        QVERIFY(!app.find(QStringLiteral("Grafikausgabe"), QStringLiteral("general"), QStringLiteral("rendering"))
                     .isEmpty());
    }

    /// The app action, which has no page.
    void findsTheAppAction()
    {
        App app(kPages);
        app.search.setQuery(QStringLiteral("cheatsheet"));
        bool found = false;
        for (const QVariant& result : app.search.results()) {
            const QVariantMap map = result.toMap();
            if (map.value(QStringLiteral("actionId")).toString() == QLatin1String("show-shortcut-overlay")) {
                QCOMPARE(kindOf(map), static_cast<int>(SearchEntry::Kind::Action));
                QCOMPARE(map.value(QStringLiteral("title")).toString(), QStringLiteral("Keyboard Shortcuts"));
                found = true;
            }
        }
        QVERIFY(found);
    }
};

QTEST_GUILESS_MAIN(TestSearchIndex)
#include "test_search_index.moc"
