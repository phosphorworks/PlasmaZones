// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_settings_shell.cpp
 * @brief App-neutral tests of the settings window shell: window geometry,
 *        simple/advanced UI mode persistence, shell search actions, app-neutral
 *        release notes wrapper, and static QML contract checks between
 *        main.cpp, Main.qml, and hosted shell dialogs.
 */

#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMetaMethod>
#include <QRect>
#include <QRegularExpression>
#include <QScreen>
#include <QSettings>
#include <QTest>
#include <QUrl>

#include "app/shellsearch.h"
#include "appstate/uimode.h"
#include "appstate/whatsnewhistory.h"
#include "appstate/windowgeometry.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/ModuleMetadata.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/SearchController.h>
#include <PhosphorControl/SearchEntry.h>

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
    /// Generated plasmazones module metadata parses with Prepare, Version,
    /// AppDirectory, ReleaseNotes and IssuesUrl populated.
    void moduleMetadata_parsesPrepareAndReleaseNotesFields()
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
        QVERIFY(metadata.prepare);
        QCOMPARE(metadata.prepareOrder, 0);
        QCOMPARE(metadata.version, QStringLiteral(P_PROJECT_VERSION));
        QCOMPARE(metadata.appDirectory, QStringLiteral("plasmazones"));
        QCOMPARE(metadata.releaseNotes, QStringLiteral("phosphor-works/plasmazones/whatsnew.json"));
        QCOMPARE(metadata.issuesUrl, QStringLiteral("https://github.com/phosphorworks/PlasmaZones/issues"));
    }

    /// An empty ModuleHost yields clean empty release notes state and refuses
    /// invalid issue numbers.
    void whatsNew_emptyHostHasNoUnseenAndRefusesInvalidIssue()
    {
        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        WhatsNew whatsNew(&modules);
        QVERIFY(!whatsNew.failed());
        QVERIFY(!whatsNew.hasUnseen());
        QCOMPARE(whatsNew.unseenAppCount(), 0);
        QVERIFY(whatsNew.releases().isEmpty());
        QVERIFY(!whatsNew.isModuleUnseen(QStringLiteral("plasmazones")));
        QVERIFY(!whatsNew.issueUrl(QStringLiteral("163"), QStringLiteral("PlasmaZones")).isValid());
        QVERIFY(!whatsNew.openIssue(QStringLiteral("../163"), QStringLiteral("PlasmaZones")));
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
    /// for module About unseen release badges, never hardcodes a daemon switch
    /// or plasmazones:about, and never auto-opens What is new on startup.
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
        QVERIFY(!mainQml.contains(QStringLiteral("headerTrailing:")));
        QVERIFY(!mainQml.contains(QStringLiteral("plasmazones:about")));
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
        const QStringList required{QStringLiteral("host"), QStringLiteral("whatsNew")};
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
             {QStringLiteral("controller")}},
            {QStringLiteral("GlobalSearchField"),
             "settings/qml/components/GlobalSearchField.qml",
             {QStringLiteral("registry"), QStringLiteral("host")}},
            {QStringLiteral("WhatsNewDialog"), "settings/qml/dialogs/WhatsNewDialog.qml", {QStringLiteral("whatsNew")}},
            {QStringLiteral("KeyboardShortcutOverlay"),
             "settings/qml/dialogs/KeyboardShortcutOverlay.qml",
             {QStringLiteral("modules")}},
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
