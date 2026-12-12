// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_settings_shell.cpp
 * @brief The shell of the settings window: the release history of What's
 *        New, the window geometry, the chords of the shortcut overlay, the
 *        addresses of the deep links of older versions, and the QML of the
 *        shell.
 *
 * The cases check that the names of the initial properties in main.cpp match
 * the required properties of Main.qml, that the dialogs and widgets that it
 * hosts take what it gives them, and that each signal handler in Main.qml
 * names a signal that its target has.
 */

#include <QColor>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaMethod>
#include <QRect>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "app/settingsaddress.h"
#include "app/shellsearch.h"
#include "app/shortcutreference.h"
#include "appstate/uimode.h"
#include "appstate/whatsnewhistory.h"
#include "appstate/windowgeometry.h"
#include "common/engineruntimenamespace.h"

#include <PhosphorConfig/IBackend.h>
#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/SearchController.h>
#include <PhosphorControl/SearchEntry.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/ConfigKeys.h>

#include <memory>

using namespace PlasmaZones;

namespace {

QString readSource(const char* relativePath)
{
    QFile file(QStringLiteral(P_SOURCE_DIR "/") + QLatin1String(relativePath));
    if (!file.open(QIODevice::ReadOnly)) {
        return QString();
    }
    return QString::fromUtf8(file.readAll());
}

bool hasSignal(const QMetaObject& meta, const QByteArray& name)
{
    for (int i = 0; i < meta.methodCount(); ++i) {
        const QMetaMethod method = meta.method(i);
        if (method.methodType() == QMetaMethod::Signal && method.name() == name) {
            return true;
        }
    }
    return false;
}

QJsonObject release(const QString& version)
{
    return QJsonObject{{QStringLiteral("version"), version}};
}

QStringList versions(const QVariantList& entries)
{
    QStringList out;
    for (const QVariant& entry : entries) {
        out << entry.toMap().value(QStringLiteral("version")).toString();
    }
    return out;
}

QStringList requiredProperties(const QString& qml)
{
    static const QRegularExpression kRequired(QStringLiteral("^    required property \\S+ (\\w+)$"),
                                              QRegularExpression::MultilineOption);
    QStringList out;
    auto it = kRequired.globalMatch(qml);
    while (it.hasNext()) {
        out << it.next().captured(1);
    }
    return out;
}

/// The text of the first instance of @p type in @p qml, from "type {" to its
/// closing brace, without the instances that it holds. Empty when there is
/// none.
QString instanceBlock(const QString& qml, const QString& type)
{
    const QRegularExpression open(QStringLiteral("\\b") + type + QStringLiteral("\\s*\\{"));
    const QRegularExpressionMatch match = open.match(qml);
    if (!match.hasMatch()) {
        return QString();
    }
    QString block;
    int depth = 0;
    for (qsizetype i = match.capturedEnd() - 1; i < qml.size(); ++i) {
        const QChar c = qml.at(i);
        if (c == QLatin1Char('{')) {
            ++depth;
        } else if (c == QLatin1Char('}')) {
            if (--depth == 0) {
                return block;
            }
        }
        if (depth == 1) {
            block.append(c);
        }
    }
    return QString();
}

} // namespace

class TestSettingsShell : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// markSeen stores the newest version once, and then nothing is unseen.
    /// The baseline and the marks stay as they were at the start.
    void whatsNew_markSeen_storesTheNewestOnce()
    {
        WhatsNew whatsNew({QVariantList{QVariantMap{{QStringLiteral("version"), QStringLiteral("4.0.0")}},
                                        QVariantMap{{QStringLiteral("version"), QStringLiteral("3.10.0")}}},
                           QStringLiteral("3.9.0"), 2, QStringLiteral("4.0.0")});
        QSignalSpy spy(&whatsNew, &WhatsNew::hasUnseenChanged);
        QVERIFY(whatsNew.hasUnseen());
        whatsNew.markSeen();
        QCOMPARE(spy.count(), 1);
        QVERIFY(!whatsNew.hasUnseen());
        QCOMPARE(whatsNew.lastSeenVersion(), QStringLiteral("4.0.0"));
        QCOMPARE(QSettings().value(ConfigDefaults::settingsAppLastSeenWhatsNewVersionKey()).toString(),
                 QStringLiteral("4.0.0"));
        QCOMPARE(whatsNew.baselineVersion(), QStringLiteral("3.9.0"));
        QCOMPARE(whatsNew.unseenReleaseCount(), 2);
        whatsNew.markSeen();
        QCOMPARE(spy.count(), 1);
        // A history with no entry has nothing to mark.
        WhatsNew empty({{}, QString(), 0, QStringLiteral("4.0.0")});
        QSignalSpy emptySpy(&empty, &WhatsNew::hasUnseenChanged);
        QVERIFY(!empty.hasUnseen());
        empty.markSeen();
        QCOMPARE(emptySpy.count(), 0);
    }

    /// An entry newer than the app is left out, and an app version that does
    /// not parse keeps every entry.
    void whatsNewHistory_leavesOutNewerReleases()
    {
        const QJsonArray releases{release(QStringLiteral("4.1.0")), release(QStringLiteral("4.0.0")),
                                  release(QStringLiteral("3.9.0"))};
        QCOMPARE(versions(whatsNewHistory(releases, QString(), QStringLiteral("4.0.0")).entries),
                 (QStringList{QStringLiteral("4.0.0"), QStringLiteral("3.9.0")}));
        QCOMPARE(whatsNewHistory(releases, QString(), QString()).entries.size(), 3);
    }

    /// Newest first, by version number, with the versions that do not parse
    /// last in their order.
    void whatsNewHistory_sortsNewestFirst()
    {
        const QJsonArray releases{release(QStringLiteral("3.9.0")), release(QStringLiteral("x")),
                                  release(QStringLiteral("4.0.0")), release(QStringLiteral("y")),
                                  release(QStringLiteral("3.10.0"))};
        QCOMPARE(versions(whatsNewHistory(releases, QString(), QStringLiteral("5.0.0")).entries),
                 (QStringList{QStringLiteral("4.0.0"), QStringLiteral("3.10.0"), QStringLiteral("3.9.0"),
                              QStringLiteral("x"), QStringLiteral("y")}));
    }

    /// The entries after the baseline are new to the user. With no baseline,
    /// none is.
    void whatsNewHistory_marksTheEntriesAfterTheBaseline()
    {
        const QJsonArray releases{release(QStringLiteral("4.0.0")), release(QStringLiteral("3.10.0")),
                                  release(QStringLiteral("3.9.0"))};
        const WhatsNewHistory history = whatsNewHistory(releases, QStringLiteral("3.9.0"), QStringLiteral("4.0.0"));
        QCOMPARE(history.unseenReleaseCount, 2);
        QCOMPARE(history.baselineVersion, QStringLiteral("3.9.0"));
        QCOMPARE(history.appVersion, QStringLiteral("4.0.0"));
        QVERIFY(history.entries.at(0).toMap().value(QStringLiteral("unseen")).toBool());
        QVERIFY(history.entries.at(1).toMap().value(QStringLiteral("unseen")).toBool());
        QVERIFY(!history.entries.at(2).toMap().value(QStringLiteral("unseen")).toBool());
        const WhatsNewHistory first = whatsNewHistory(releases, QString(), QStringLiteral("4.0.0"));
        QCOMPARE(first.unseenReleaseCount, 0);
        const WhatsNewHistory broken = whatsNewHistory(releases, QStringLiteral("abc"), QStringLiteral("4.0.0"));
        QCOMPARE(broken.unseenReleaseCount, 0);
    }

    /// The series, the date and the kind of each highlight.
    void whatsNewHistory_splitsTheHighlights()
    {
        QJsonObject obj = release(QStringLiteral("3.4.13"));
        obj.insert(QStringLiteral("date"), QStringLiteral("2026-01-02"));
        obj.insert(QStringLiteral("highlights"),
                   QJsonArray{QStringLiteral("New: a"), QStringLiteral("Fixed: b: c"), QStringLiteral("Changed: d"),
                              QStringLiteral("Other text"), QStringLiteral(": e")});
        const QVariantMap entry =
            whatsNewHistory(QJsonArray{obj, release(QStringLiteral("7"))}, QString(), QStringLiteral("9.0.0"))
                .entries.at(1)
                .toMap();
        QCOMPARE(entry.value(QStringLiteral("series")).toString(), QStringLiteral("3.4"));
        QCOMPARE(entry.value(QStringLiteral("date")).toString(), QStringLiteral("2026-01-02"));
        const QVariantList highlights = entry.value(QStringLiteral("highlights")).toList();
        QCOMPARE(highlights.size(), 5);
        const auto kindText = [&highlights](int i) {
            const QVariantMap h = highlights.at(i).toMap();
            return h.value(QStringLiteral("kind")).toString() + QLatin1Char('|')
                + h.value(QStringLiteral("text")).toString();
        };
        QCOMPARE(kindText(0), QStringLiteral("new|a"));
        QCOMPARE(kindText(1), QStringLiteral("fixed|b: c"));
        QCOMPARE(kindText(2), QStringLiteral("changed|d"));
        QCOMPARE(kindText(3), QStringLiteral("|Other text"));
        QCOMPARE(kindText(4), QStringLiteral("|: e"));
        const QVariantMap single =
            whatsNewHistory(QJsonArray{release(QStringLiteral("7"))}, QString(), QString()).entries.at(0).toMap();
        QCOMPARE(single.value(QStringLiteral("series")).toString(), QStringLiteral("7"));
    }

    /// The release notes of an entry: the announcements first, then the
    /// other notes, each in the order of the file. A note of a kind that the
    /// page does not know is a plain note, and a note with no title has an
    /// empty one. A release with no notes has an empty list.
    void whatsNewHistory_readsTheNotes()
    {
        QJsonObject obj = release(QStringLiteral("4.0.0"));
        obj.insert(QStringLiteral("notes"),
                   QJsonArray{QJsonObject{{QStringLiteral("kind"), QStringLiteral("note")},
                                          {QStringLiteral("paragraphs"), QJsonArray{QStringLiteral("p1")}}},
                              QJsonObject{{QStringLiteral("kind"), QStringLiteral("announcement")},
                                          {QStringLiteral("title"), QStringLiteral("Big news")},
                                          {QStringLiteral("paragraphs"),
                                           QJsonArray{QStringLiteral("a1"), QStringLiteral("a2")}}},
                              QJsonObject{{QStringLiteral("kind"), QStringLiteral("later")},
                                          {QStringLiteral("title"), QStringLiteral("Odd")},
                                          {QStringLiteral("paragraphs"), QJsonArray{QStringLiteral("o1")}}}});
        const WhatsNewHistory history =
            whatsNewHistory(QJsonArray{obj, release(QStringLiteral("3.9.0"))}, QString(), QStringLiteral("4.0.0"));
        const QVariantList notes = history.entries.at(0).toMap().value(QStringLiteral("notes")).toList();
        QCOMPARE(notes.size(), 3);
        const auto describe = [&notes](int i) {
            const QVariantMap note = notes.at(i).toMap();
            return note.value(QStringLiteral("kind")).toString() + QLatin1Char('|')
                + note.value(QStringLiteral("title")).toString() + QLatin1Char('|')
                + note.value(QStringLiteral("paragraphs")).toStringList().join(QLatin1Char('/'));
        };
        QCOMPARE(describe(0), QStringLiteral("announcement|Big news|a1/a2"));
        QCOMPARE(describe(1), QStringLiteral("note||p1"));
        QCOMPARE(describe(2), QStringLiteral("note|Odd|o1"));
        const QVariant none = history.entries.at(1).toMap().value(QStringLiteral("notes"));
        QVERIFY(none.isValid());
        QVERIFY(none.toList().isEmpty());
    }

    /// The page opens when the newest release is newer than the last seen
    /// one, and on a first launch. A newest release above the app does not
    /// count.
    void whatsNewHasUnseen_comparesTheNewest()
    {
        const QVariantList entries{QVariantMap{{QStringLiteral("version"), QStringLiteral("bad")}},
                                   QVariantMap{{QStringLiteral("version"), QStringLiteral("3.10.0")}},
                                   QVariantMap{{QStringLiteral("version"), QStringLiteral("3.9.0")}}};
        QCOMPARE(latestWhatsNewVersion(entries), QStringLiteral("3.10.0"));
        QVERIFY(whatsNewHasUnseen(entries, QString(), QStringLiteral("3.10.0")));
        QVERIFY(whatsNewHasUnseen(entries, QStringLiteral("3.9.0"), QStringLiteral("3.10.0")));
        QVERIFY(!whatsNewHasUnseen(entries, QStringLiteral("3.10.0"), QStringLiteral("3.10.0")));
        QVERIFY(!whatsNewHasUnseen(entries, QString(), QStringLiteral("3.9.5")));
        QVERIFY(whatsNewHasUnseen(entries, QString(), QString()));
        QVERIFY(!whatsNewHasUnseen({}, QString(), QString()));
        QCOMPARE(latestWhatsNewVersion({}), QString());
    }

    void windowGeometry_roundTripsAndFloorsATinySize()
    {
        QSettings().clear();
        QRect virtualGeo;
        for (auto* screen : QGuiApplication::screens()) {
            virtualGeo = virtualGeo.united(screen->availableGeometry());
        }
        QVERIFY(!virtualGeo.isEmpty());

        const int width = qMin(500, virtualGeo.width());
        const int height = qMin(400, virtualGeo.height());
        WindowGeometry::save(virtualGeo.x(), virtualGeo.y(), width, height);
        QVariantMap geo = WindowGeometry::load();
        QCOMPARE(geo.value(QStringLiteral("width")).toInt(), width);
        QCOMPARE(geo.value(QStringLiteral("height")).toInt(), height);
        QCOMPARE(geo.value(QStringLiteral("hasPosition")).toBool(), true);

        // A hand-edited 12x8 is floored, and a position off every screen is
        // dropped.
        WindowGeometry::save(virtualGeo.right() + 5000, virtualGeo.bottom() + 5000, 12, 8);
        geo = WindowGeometry::load();
        QCOMPARE(geo.value(QStringLiteral("width")).toInt(), qMin(480, virtualGeo.width()));
        QCOMPARE(geo.value(QStringLiteral("height")).toInt(), qMin(360, virtualGeo.height()));
        QCOMPARE(geo.value(QStringLiteral("hasPosition")).toBool(), false);
        QSettings().clear();
    }

    void settingsAddress_data()
    {
        QTest::addColumn<QString>("address");
        QTest::addColumn<QString>("expected");
        QTest::newRow("empty") << QString() << QString();
        QTest::newRow("placement page") << QStringLiteral("general") << QStringLiteral("placement:general");
        QTest::newRow("nested page") << QStringLiteral("snapping-layouts")
                                     << QStringLiteral("placement:snapping-layouts");
        QTest::newRow("page with anchor")
            << QStringLiteral("tiling-behavior#gaps") << QStringLiteral("placement:tiling-behavior#gaps");
        QTest::newRow("last page") << QStringLiteral("overlays-shaders")
                                   << QStringLiteral("placement:overlays-shaders");
        QTest::newRow("about") << QStringLiteral("about") << QStringLiteral("plasmazones:about");
        QTest::newRow("gpu device") << QStringLiteral("general#gpuDevice")
                                    << QStringLiteral("placement:general#plasmazones:gpuDevice");
        QTest::newRow("rendering") << QStringLiteral("general#rendering")
                                   << QStringLiteral("placement:general#plasmazones:rendering");
        QTest::newRow("kwin consent") << QStringLiteral("workspaces-behavior#workspacesKWinConsent")
                                      << QStringLiteral(
                                             "placement:workspaces-behavior#plasmazones:workspacesKWinConsent");
        QTest::newRow("kwin shortcuts")
            << QStringLiteral("workspaces-behavior#workspacesRebindKWinShortcuts")
            << QStringLiteral("placement:workspaces-behavior#plasmazones:workspacesRebindKWinShortcuts");
        QTest::newRow("focused mode") << QStringLiteral("animations-windows#animationFocusedMode")
                                      << QStringLiteral(
                                             "placement:animations-windows#plasmazones:animationFocusedMode");
        QTest::newRow("placement anchor") << QStringLiteral("workspaces-behavior#workspacesSnapBackOsdHint")
                                          << QStringLiteral("placement:workspaces-behavior#workspacesSnapBackOsdHint");
        QTest::newRow("new address") << QStringLiteral("placement:general#plasmazones:gpuDevice")
                                     << QStringLiteral("placement:general#plasmazones:gpuDevice");
        QTest::newRow("new about") << QStringLiteral("plasmazones:about") << QStringLiteral("plasmazones:about");
        QTest::newRow("empty anchor") << QStringLiteral("general#") << QStringLiteral("placement:general");
        QTest::newRow("category") << QStringLiteral("@category/system") << QStringLiteral("@category/system");
        QTest::newRow("unknown") << QStringLiteral("nowhere#x") << QStringLiteral("nowhere#x");
    }

    /// A deep link of an older version opens its page in the modules, and
    /// an address of this version stays as it is.
    void settingsAddress()
    {
        QFETCH(QString, address);
        QFETCH(QString, expected);
        QCOMPARE(PlasmaZones::settingsAddress(address), expected);
    }

    /// The window opens the overview when the command line names no page, as
    /// the built-in pages did. Otherwise it opens the page of the command line.
    void startAddress_isTheOverviewWhenTheCommandLineNamesNoPage()
    {
        QCOMPARE(PlasmaZones::startAddress(QString()), QStringLiteral("placement:overview"));
        QCOMPARE(PlasmaZones::startAddress(QStringLiteral("snapping-layouts")), QStringLiteral("snapping-layouts"));
        QCOMPARE(PlasmaZones::settingsAddress(PlasmaZones::startAddress(QString())),
                 QStringLiteral("placement:overview"));
    }

    /// Every page of the metadata of the placement module before the module
    /// loader is a page of the pinned placement module now.
    void settingsAddress_coversEveryOldPage()
    {
        const QStringList lines =
            readSource("settings/tests/data/old-placement-pages.txt").split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QStringList pages;
        for (const QString& line : lines) {
            if (!line.startsWith(QLatin1Char('#'))) {
                pages.append(line);
            }
        }
        QCOMPARE(pages.size(), 76);
        QFile moduleFile(QStringLiteral(P_PLACEMENT_MODULE_JSON));
        QVERIFY2(moduleFile.open(QIODevice::ReadOnly), qPrintable(moduleFile.fileName()));
        QSet<QString> modulePages;
        for (const QJsonValue& value :
             QJsonDocument::fromJson(moduleFile.readAll()).object().value(QLatin1String("Pages")).toArray()) {
            modulePages.insert(value.toObject().value(QLatin1String("Id")).toString());
        }
        for (const QString& page : pages) {
            QCOMPARE(PlasmaZones::settingsAddress(page), QStringLiteral("placement:") + page);
            QVERIFY2(modulePages.contains(page), qPrintable(page));
        }
    }

    /// Every extension of the plasmazones module, and every anchor in it,
    /// was a section of the built-in pages. A deep link of an older version
    /// to one of them reaches it in the extension.
    void settingsAddress_coversEveryExtensionAnchor()
    {
        const QJsonObject metadata =
            QJsonDocument::fromJson(readSource("settings/modules/plasmazones/plasmazones-module.json").toUtf8())
                .object();
        const QJsonArray extensions = metadata.value(QLatin1String("Extensions")).toArray();
        QVERIFY(!extensions.isEmpty());
        for (const QJsonValue& value : extensions) {
            const QJsonObject extension = value.toObject();
            const QString target = extension.value(QLatin1String("Target")).toString();
            QVERIFY(target.startsWith(QLatin1String("placement:")));
            const QString page = target.mid(QLatin1String("placement:").size());
            QStringList anchors{extension.value(QLatin1String("Id")).toString()};
            for (const QJsonValue& anchor : extension.value(QLatin1String("Anchors")).toArray()) {
                anchors.append(anchor.toString());
            }
            for (const QString& anchor : std::as_const(anchors)) {
                QCOMPARE(PlasmaZones::settingsAddress(page + QLatin1Char('#') + anchor),
                         target + QStringLiteral("#plasmazones:") + anchor);
            }
        }
    }

    /// The overlay lists the saved chords, which are the ones that the
    /// daemon binds, and the defaults while the file has none. A chord that a
    /// page staged and did not save yet is not listed. Reading changes
    /// nothing in the file.
    void shortcutReference_readsTheSavedChordsAndNeverWrites()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("config.json"));
        ShortcutReference shortcuts(path);
        QCOMPARE(shortcuts.openSettingsShortcut(), ConfigDefaults::openSettingsShortcut());
        QCOMPARE(shortcuts.openEditorShortcut(), ConfigDefaults::openEditorShortcut());
        QCOMPARE(shortcuts.toggleCheatsheetShortcut(), ConfigDefaults::toggleCheatsheetShortcut());

        // The backend that the modules share: it saves one chord and stages
        // another.
        PhosphorConfig::JsonBackend shared(path);
        {
            const std::unique_ptr<PhosphorConfig::IGroup> group = shared.group(ConfigKeys::shortcutsGlobalGroup());
            group->writeString(ConfigKeys::openSettingsKey(), QStringLiteral("Meta+F1"));
            group->writeString(ConfigKeys::openEditorKey(), QStringLiteral("Meta+F2"));
        }
        shared.sync();
        {
            const std::unique_ptr<PhosphorConfig::IGroup> group = shared.group(ConfigKeys::shortcutsGlobalGroup());
            group->writeString(ConfigKeys::openEditorKey(), QStringLiteral("Meta+F3"));
        }
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray saved = file.readAll();
        file.close();

        QSignalSpy changed(&shortcuts, &ShortcutReference::changed);
        shortcuts.refresh();
        QCOMPARE(changed.count(), 1);
        QCOMPARE(shortcuts.openSettingsShortcut(), QStringLiteral("Meta+F1"));
        QCOMPARE(shortcuts.openEditorShortcut(), QStringLiteral("Meta+F2"));
        QCOMPARE(shortcuts.toggleCheatsheetShortcut(), ConfigDefaults::toggleCheatsheetShortcut());
        shortcuts.refresh();
        QCOMPARE(changed.count(), 1);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), saved);
        file.close();

        // A chord that the user cleared and saved is empty, which the overlay
        // shows as unassigned, and not the default.
        shared.reparseConfiguration();
        {
            const std::unique_ptr<PhosphorConfig::IGroup> group = shared.group(ConfigKeys::shortcutsGlobalGroup());
            group->writeString(ConfigKeys::openSettingsKey(), QString());
        }
        shared.sync();
        shortcuts.refresh();
        QCOMPARE(changed.count(), 2);
        QCOMPARE(shortcuts.openSettingsShortcut(), QString());

        // A file that does not read keeps the chords that the overlay lists,
        // and does not show the defaults as if they were saved.
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("{ not json");
        file.close();
        shortcuts.refresh();
        QCOMPARE(changed.count(), 2);
        QCOMPARE(shortcuts.openSettingsShortcut(), QString());
        QCOMPARE(shortcuts.openEditorShortcut(), QStringLiteral("Meta+F2"));
    }

    /// A first run opens in the simple mode, although the page registry
    /// starts in the advanced one. A change of the mode is stored, and the
    /// next run opens in it.
    void uiMode_firstRunIsSimpleAndAChangeIsKept()
    {
        QSettings().clear();
        {
            PhosphorControl::ApplicationController app;
            QVERIFY(app.registry()->showAdvanced());
            PlasmaZones::UiMode::keep(*app.registry());
            QVERIFY(!app.registry()->showAdvanced());
            QVERIFY(!PlasmaZones::UiMode::storedAdvanced());
            app.registry()->setShowAdvanced(true);
            QVERIFY(PlasmaZones::UiMode::storedAdvanced());
        }
        PhosphorControl::ApplicationController next;
        next.registry()->setShowAdvanced(false);
        PlasmaZones::UiMode::keep(*next.registry());
        QVERIFY(next.registry()->showAdvanced());
        QSettings().clear();
    }

    /// The window draws no badge of its own, so the sidebar shows the dirty
    /// badge of each row, and the rows of the simple mode show the edits of
    /// the hidden pages that they stand for.
    void mainQml_badgesTheDirtyRows()
    {
        QVERIFY(readSource("settings/qml/Main.qml").contains(QStringLiteral("sidebar.dirtyBadges: true")));
        QVERIFY(!readSource("settings/qml/Main.qml").contains(QStringLiteral("sidebar.trailingDelegate")));
    }

    /// The search of the window lists the shortcut overlay as an action, and
    /// Main.qml runs the action by the same id.
    void shellSearch_listsTheShortcutOverlay()
    {
        PhosphorControl::ApplicationController app;
        PhosphorControl::SearchController search(&app);
        search.setLimit(-1);
        PlasmaZones::addShellSearchEntries(search);
        search.setQuery(QStringLiteral("shortcut"));
        QString actionId;
        for (const QVariant& result : search.results()) {
            const QVariantMap entry = result.toMap();
            if (entry.value(QStringLiteral("kind")).toInt()
                == static_cast<int>(PhosphorControl::SearchEntry::Kind::Action)) {
                actionId = entry.value(QStringLiteral("actionId")).toString();
            }
        }
        QCOMPARE(actionId, QStringLiteral("show-shortcut-overlay"));
        QVERIFY(readSource("settings/qml/Main.qml").contains(QStringLiteral("actionId === \"show-shortcut-overlay\"")));
    }

    /// main.cpp gives Main.qml its objects as initial properties. A name that
    /// does not match a required property fails only at run time, so the two
    /// lists must agree.
    void mainCpp_initialPropertiesMatchMainQml()
    {
        const QString mainCpp = readSource("settings/src/main.cpp");
        const QString mainQml = readSource("settings/qml/Main.qml");
        QVERIFY(!mainCpp.isEmpty());
        QVERIFY(!mainQml.isEmpty());
        const QStringList required{QStringLiteral("host"), QStringLiteral("daemon"), QStringLiteral("whatsNew"),
                                   QStringLiteral("shortcuts"), QStringLiteral("workspacesAvailable")};
        QCOMPARE(requiredProperties(mainQml), required);
        for (const QString& name : required + QStringList{QStringLiteral("controller")}) {
            QVERIFY2(mainCpp.contains(QStringLiteral("{QStringLiteral(\"") + name + QStringLiteral("\"), ")),
                     qPrintable(name));
        }
        QVERIFY(mainCpp.contains(QStringLiteral("engine.setInitialProperties(")));
    }

    /// The dialogs and header widgets that Main hosts take what it gives
    /// them: each instance in Main.qml binds each required property of its
    /// type.
    void hostedComponents_takeWhatMainGives()
    {
        struct Hosted
        {
            QString type;
            const char* file;
            QStringList required;
        };
        const QList<Hosted> hosted{
            {QStringLiteral("ConfirmDialogs"),
             "settings/qml/dialogs/ConfirmDialogs.qml",
             {QStringLiteral("controller"), QStringLiteral("daemon"), QStringLiteral("workspacesAvailable")}},
            {QStringLiteral("GlobalSearchField"),
             "settings/qml/components/GlobalSearchField.qml",
             {QStringLiteral("registry"), QStringLiteral("host")}},
            {QStringLiteral("WhatsNewPage"), "settings/qml/WhatsNewPage.qml", {QStringLiteral("whatsNew")}},
            {QStringLiteral("KeyboardShortcutOverlay"),
             "settings/qml/dialogs/KeyboardShortcutOverlay.qml",
             {QStringLiteral("shortcuts")}},
        };
        const QString mainQml = readSource("settings/qml/Main.qml");
        for (const Hosted& component : hosted) {
            const QString text = readSource(component.file);
            QVERIFY2(!text.isEmpty(), component.file);
            QCOMPARE(requiredProperties(text), component.required);
            const QString block = instanceBlock(mainQml, component.type);
            QVERIFY2(!block.isEmpty(), qPrintable(component.type));
            for (const QString& name : component.required) {
                const QRegularExpression binding(QStringLiteral("\\n\\s*") + name + QStringLiteral(":\\s"));
                QVERIFY2(block.contains(binding), qPrintable(component.type + QLatin1Char(':') + name));
            }
        }
    }

    /// A Connections handler whose signal does not exist is only a run-time
    /// warning. Each handler of the shell names a signal of its target.
    void mainQml_handlersNameRealSignals()
    {
        const QString mainQml = readSource("settings/qml/Main.qml");
        const QList<QPair<const char*, const QMetaObject*>> handlers{
            {"function onShowAdvancedChanged()", &PhosphorControl::PageRegistry::staticMetaObject},
            {"function onCurrentPageIdChanged()", &PhosphorControl::ApplicationController::staticMetaObject},
        };
        for (const auto& [handler, meta] : handlers) {
            QVERIFY2(mainQml.contains(QLatin1String(handler)), handler);
            QByteArray name = QByteArray(handler).mid(int(qstrlen("function on")));
            name = name.left(name.indexOf('('));
            name[0] = char(QChar::toLower(uchar(name[0])));
            QVERIFY2(hasSignal(*meta, name), name.constData());
        }
        QVERIFY(mainQml.contains(QStringLiteral("target: window.controller.registry")));
        QVERIFY(mainQml.contains(QStringLiteral("target: window.controller\n")));
    }
};

QTEST_MAIN(TestSettingsShell)
#include "test_settings_shell.moc"
