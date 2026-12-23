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
#include "version.h"

#include <PhosphorConfig/IBackend.h>
#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleMetadata.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/SearchController.h>
#include <PhosphorControl/SearchEntry.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/ConfigKeys.h>
#include <PhosphorFsLoader/ReleaseNotes.h>

#include <QLocale>
#include <QUrl>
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

QString bundledWhatsNewPath()
{
    return QStringLiteral(P_SOURCE_DIR "/plasmazones/data/whatsnew.json");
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
    /// Fresh install loads the bundled whatsnew.json cleanly, clamps unreleased
    /// entries, and seeds state silently so no unseen badge shows.
    void whatsNew_loadsBundledReleasesAndSeedsFreshInstallSilently()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString statePath = dir.filePath(QStringLiteral("state/whatsnew.json"));

        WhatsNew whatsNew(PhosphorFsLoader::ReleaseNotesStoreOptions{
            .stateFilePath = statePath,
            .releaseFilePath = bundledWhatsNewPath(),
            .appVersion = QStringLiteral("3.6.4"),
        });
        QVERIFY(!whatsNew.failed());
        QVERIFY(!whatsNew.releases().isEmpty());
        QCOMPARE(whatsNew.latestVersion(), QStringLiteral("3.6.4"));
        QCOMPARE(whatsNew.lastSeenVersion(), QStringLiteral("3.6.4"));
        QVERIFY(!whatsNew.hasUnseen());
        QCOMPARE(whatsNew.unseenCount(), 0);
        QVERIFY(QFile::exists(statePath));
        for (const QVariant& entry : whatsNew.releases()) {
            QVERIFY(!entry.toMap().value(QStringLiteral("unseen")).toBool());
        }
    }

    /// prepareForOpen() snapshots unseen releases for the open dialog while
    /// immediately marking the latest release as seen so app-level badges clear.
    void whatsNew_prepareForOpen_preservesSnapshotAndPersistsMarkSeen()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString statePath = dir.filePath(QStringLiteral("whatsnew.json"));
        {
            QFile stateFile(statePath);
            QVERIFY(stateFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
            stateFile.write(R"({"lastSeenVersion":"3.6.3","lastNotifiedVersion":"3.6.3"})");
        }

        WhatsNew whatsNew(PhosphorFsLoader::ReleaseNotesStoreOptions{
            .stateFilePath = statePath,
            .releaseFilePath = bundledWhatsNewPath(),
            .appVersion = QStringLiteral("3.7.0"),
        });
        QVERIFY(!whatsNew.failed());
        QVERIFY(whatsNew.hasUnseen());
        QCOMPARE(whatsNew.unseenCount(), 2);
        QCOMPARE(whatsNew.latestVersion(), QStringLiteral("3.7.0"));
        QCOMPARE(whatsNew.lastSeenVersion(), QStringLiteral("3.6.3"));

        QSignalSpy unseenSpy(&whatsNew, &WhatsNew::hasUnseenChanged);
        whatsNew.prepareForOpen();
        QCOMPARE(unseenSpy.count(), 1);
        QVERIFY(!whatsNew.hasUnseen());
        QCOMPARE(whatsNew.unseenCount(), 0);
        QCOMPARE(whatsNew.lastSeenVersion(), QStringLiteral("3.7.0"));

        // The snapshot stays marked unseen for the currently open dialog.
        const QVariantList openSnapshot = whatsNew.releases();
        QVERIFY(openSnapshot.size() >= 3);
        QCOMPARE(openSnapshot.at(0).toMap().value(QStringLiteral("version")).toString(), QStringLiteral("3.7.0"));
        QVERIFY(openSnapshot.at(0).toMap().value(QStringLiteral("unseen")).toBool());
        QCOMPARE(openSnapshot.at(1).toMap().value(QStringLiteral("version")).toString(), QStringLiteral("3.6.4"));
        QVERIFY(openSnapshot.at(1).toMap().value(QStringLiteral("unseen")).toBool());
        QCOMPARE(openSnapshot.at(2).toMap().value(QStringLiteral("version")).toString(), QStringLiteral("3.6.3"));
        QVERIFY(!openSnapshot.at(2).toMap().value(QStringLiteral("unseen")).toBool());

        // Re-opening refreshes the snapshot so previously seen releases lose
        // their unseen badges, and markSeen() is idempotent.
        QSignalSpy releasesSpy(&whatsNew, &WhatsNew::releasesChanged);
        whatsNew.prepareForOpen();
        QCOMPARE(unseenSpy.count(), 1);
        QCOMPARE(releasesSpy.count(), 1);
        QVERIFY(!whatsNew.releases().isEmpty());
        QVERIFY(!whatsNew.releases().at(0).toMap().value(QStringLiteral("unseen")).toBool());

        // A fresh instance reads the persisted state file.
        WhatsNew reloaded(PhosphorFsLoader::ReleaseNotesStoreOptions{
            .stateFilePath = statePath,
            .releaseFilePath = bundledWhatsNewPath(),
            .appVersion = QStringLiteral("3.7.0"),
        });
        QVERIFY(!reloaded.hasUnseen());
        QCOMPARE(reloaded.lastSeenVersion(), QStringLiteral("3.7.0"));
    }

    /// One-time migration reads the legacy QSettings key only when the shared
    /// JSON state file does not exist yet.
    void whatsNew_legacyQSettingsMigration_runsOnce()
    {
        QSettings().clear();
        QSettings().setValue(ConfigDefaults::settingsAppLastSeenWhatsNewVersionKey(), QStringLiteral("3.6.3"));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString statePath = dir.filePath(QStringLiteral("whatsnew.json"));

        QCOMPARE(readLegacyWhatsNewSeedVersion(statePath), QStringLiteral("3.6.3"));

        WhatsNew migrated(PhosphorFsLoader::ReleaseNotesStoreOptions{
            .stateFilePath = statePath,
            .releaseFilePath = bundledWhatsNewPath(),
            .appVersion = QStringLiteral("3.7.0"),
            .legacySeedVersion = readLegacyWhatsNewSeedVersion(statePath),
        });
        QVERIFY(!migrated.failed());
        QVERIFY(migrated.hasUnseen());
        QCOMPARE(migrated.lastSeenVersion(), QStringLiteral("3.6.3"));
        QCOMPARE(migrated.unseenCount(), 2);
        QVERIFY(QFile::exists(statePath));

        migrated.markSeen();
        QVERIFY(!migrated.hasUnseen());

        // Once the JSON state file exists, QSettings is ignored even if it
        // still holds an older version.
        QSettings().setValue(ConfigDefaults::settingsAppLastSeenWhatsNewVersionKey(), QStringLiteral("3.6.0"));
        QCOMPARE(readLegacyWhatsNewSeedVersion(statePath), QString());

        WhatsNew afterMigration(PhosphorFsLoader::ReleaseNotesStoreOptions{
            .stateFilePath = statePath,
            .releaseFilePath = bundledWhatsNewPath(),
            .appVersion = QStringLiteral("3.7.0"),
            .legacySeedVersion = readLegacyWhatsNewSeedVersion(statePath),
        });
        QVERIFY(!afterMigration.hasUnseen());
        QCOMPARE(afterMigration.lastSeenVersion(), QStringLiteral("3.7.0"));
        QSettings().clear();
    }

    /// reloadState() picks up cross-process markSeen() written to the shared
    /// state file.
    void whatsNew_reloadState_picksUpCrossProcessMarkSeen()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString statePath = dir.filePath(QStringLiteral("whatsnew.json"));
        {
            QFile stateFile(statePath);
            QVERIFY(stateFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
            stateFile.write(R"({"lastSeenVersion":"3.6.4","lastNotifiedVersion":"3.6.4"})");
        }

        WhatsNew first(PhosphorFsLoader::ReleaseNotesStoreOptions{
            .stateFilePath = statePath,
            .releaseFilePath = bundledWhatsNewPath(),
            .appVersion = QStringLiteral("3.7.0"),
        });
        WhatsNew otherProcess(PhosphorFsLoader::ReleaseNotesStoreOptions{
            .stateFilePath = statePath,
            .releaseFilePath = bundledWhatsNewPath(),
            .appVersion = QStringLiteral("3.7.0"),
        });
        QVERIFY(first.hasUnseen());
        QVERIFY(otherProcess.hasUnseen());

        otherProcess.markSeen();
        QVERIFY(!otherProcess.hasUnseen());
        QVERIFY(first.hasUnseen());

        QSignalSpy unseenSpy(&first, &WhatsNew::hasUnseenChanged);
        QSignalSpy releasesSpy(&first, &WhatsNew::releasesChanged);
        first.reloadState();
        QCOMPARE(unseenSpy.count(), 1);
        QCOMPARE(releasesSpy.count(), 1);
        QVERIFY(!first.hasUnseen());
        QCOMPARE(first.lastSeenVersion(), QStringLiteral("3.7.0"));
        QVERIFY(!first.releases().isEmpty());
        QVERIFY(!first.releases().at(0).toMap().value(QStringLiteral("unseen")).toBool());
    }

    /// whatsNewIssueUrl() and openIssue() accept positive ASCII digits and
    /// reject malformed issue numbers.
    void whatsNew_issueUrlValidation()
    {
        QCOMPARE(whatsNewIssueUrl(QStringLiteral("163")),
                 QUrl(QStringLiteral("https://github.com/phosphorworks/PlasmaZones/issues/163")));
        QCOMPARE(whatsNewIssueUrl(QStringLiteral("1074")),
                 QUrl(QStringLiteral("https://github.com/phosphorworks/PlasmaZones/issues/1074")));
        QVERIFY(!whatsNewIssueUrl(QString()).isValid());
        QVERIFY(!whatsNewIssueUrl(QStringLiteral("0")).isValid());
        QVERIFY(!whatsNewIssueUrl(QStringLiteral("0163")).isValid());
        QVERIFY(!whatsNewIssueUrl(QStringLiteral("#163")).isValid());
        QVERIFY(!whatsNewIssueUrl(QStringLiteral("163/../../pulls")).isValid());
        QVERIFY(!whatsNewIssueUrl(QStringLiteral("163?x=1")).isValid());
        QVERIFY(!whatsNewIssueUrl(QStringLiteral("12345678901")).isValid());

        QList<QUrl> opened;
        WhatsNew whatsNew(PhosphorFsLoader::ReleaseNotesStoreOptions{
            .releaseFilePath = bundledWhatsNewPath(),
            .appVersion = QStringLiteral("3.7.0"),
        });
        whatsNew.setUrlOpener([&opened](const QUrl& url) {
            opened.append(url);
            return true;
        });
        QVERIFY(whatsNew.openIssue(QStringLiteral("163")));
        QVERIFY(!whatsNew.openIssue(QStringLiteral("../163")));
        QCOMPARE(opened, QList<QUrl>{QUrl(QStringLiteral("https://github.com/phosphorworks/PlasmaZones/issues/163"))});
    }

    /// Generated plasmazones module metadata parses with Version, AppDirectory,
    /// ReleaseNotes and IssuesUrl populated for Facet's ModuleReleaseNotes.
    void moduleMetadata_parsesReleaseNotesFields()
    {
        QFile file(QStringLiteral(P_PLASMAZONES_MODULE_METADATA_JSON));
        QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
        QCOMPARE(parseError.error, QJsonParseError::NoError);
        QVERIFY(doc.isObject());

        QStringList errors;
        QStringList warnings;
        const PhosphorControl::ModuleMetadata metadata =
            PhosphorControl::ModuleMetadata::parse(doc.object(), QLocale::c(), &errors, &warnings);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(QLatin1Char('\n'))));
        QCOMPARE(metadata.id, QStringLiteral("plasmazones"));
        QCOMPARE(metadata.version, PlasmaZones::VERSION_STRING);
        QCOMPARE(metadata.appDirectory, QStringLiteral("plasmazones"));
        QCOMPARE(metadata.releaseNotes, QStringLiteral("phosphor-works/plasmazones/whatsnew.json"));
        QCOMPARE(metadata.issuesUrl, QStringLiteral("https://github.com/phosphorworks/PlasmaZones/issues"));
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

    /// The sidebar draws dirty badges on its own, uses trailingDelegate only
    /// for the About unseen release badge, and never auto-opens What is new on
    /// startup.
    void mainQml_badgesDirtyRowsAndUnseenAboutWithoutAutoOpen()
    {
        const QString mainQml = readSource("settings/qml/Main.qml");
        QVERIFY(mainQml.contains(QStringLiteral("sidebar.dirtyBadges: true")));
        QVERIFY(mainQml.contains(
            QStringLiteral("sidebar.trailingDelegate: window.whatsNew.hasUnseen ? unseenAboutBadge : null")));
        QCOMPARE(mainQml.count(QStringLiteral("whatsNewDialog.open(")), 1);
        QVERIFY(
            mainQml.contains(QStringLiteral("function showWhatsNew(): void {\n        whatsNewDialog.open();\n    }")));
        QVERIFY(!mainQml.contains(QStringLiteral("Timer {")));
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
            {QStringLiteral("WhatsNewDialog"), "settings/qml/dialogs/WhatsNewDialog.qml", {QStringLiteral("whatsNew")}},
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
