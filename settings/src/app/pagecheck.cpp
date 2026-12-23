// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "pagecheck.h"

#include "settingsaddress.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/PageController.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/PageToggle.h>
#include <PhosphorControl/StagingDomain.h>
#include <PhosphorRegistry/PluginCatalog.h>
#include <settingshost.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFileInfo>
#include <QMutex>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlIncubationController>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <optional>
#include <cstdio>

namespace PlasmaZones::PageCheck {

namespace {

// A component that does not compile in this time, or a page that does not
// finish loading in it, is a failure of its own.
constexpr int kCompileTimeoutMs = 120000;
constexpr int kPageTimeoutMs = 60000;
// The engine is idle when nothing incubates for this many passes of the event
// loop in a row. A page that loads a part of itself later (a Loader that a
// binding activates) starts to incubate again within one pass.
constexpr int kIdlePasses = 10;
constexpr int kPassMs = 10;
// The layout pass shows each page in a window of each of these widths, in
// logical px. 940 is the narrowest window that keeps the sidebar beside the
// page, and 1600 shows the pack editors with the preview in a second column.
constexpr int kLayoutWidths[] = {940, 1600};
constexpr int kLayoutHeight = 1150;
// Expanding a row starts animations of its height. They end in this time.
constexpr int kSettleMs = 600;
// The rounds of expansion: an expanded row can show rows that expand too.
constexpr int kExpandRounds = 4;
// Less than one device pixel at scale 2 is rounding, not overflow.
constexpr qreal kOverflowTolerance = 0.5;

QtMessageHandler s_previousHandler = nullptr;
QMutex s_mutex;
QStringList s_warnings;

void recordMessage(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    // file:///…/Page.qml:12:5: …, qrc:/…/Page.qml:12: …, or a context
    // with the QML file as its file name.
    static const QRegularExpression qmlLocation(QStringLiteral("\\.qml:\\d+"));
    const bool namesQml = message.contains(qmlLocation)
        || (context.file != nullptr && QLatin1String(context.file).endsWith(QLatin1String(".qml")));
    if (type != QtDebugMsg && type != QtInfoMsg && namesQml) {
        QMutexLocker lock(&s_mutex);
        s_warnings.append(message);
    }
    if (s_previousHandler != nullptr) {
        s_previousHandler(type, context, message);
    }
}

void print(const QString& line)
{
    std::fprintf(stderr, "page-check: %s\n", qPrintable(line));
}

/// Runs the event loop until nothing incubates for kIdlePasses passes. Returns
/// false when @p timeoutMs ends first.
bool waitForIdle(QQmlApplicationEngine& engine, int timeoutMs)
{
    QDeadlineTimer deadline(timeoutMs);
    int idlePasses = 0;
    while (idlePasses < kIdlePasses) {
        if (deadline.hasExpired()) {
            return false;
        }
        // One pass runs the event loop for kPassMs, so the timers and the
        // frames that drive incubation get their turn.
        const QDeadlineTimer pass(kPassMs);
        while (!pass.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, int(pass.remainingTime()));
        }
        QQmlIncubationController* incubation = engine.incubationController();
        const bool incubating = incubation != nullptr && incubation->incubatingObjectCount() > 0;
        idlePasses = incubating ? 0 : idlePasses + 1;
    }
    return true;
}

/// Runs the event loop for @p ms.
void settle(int ms)
{
    const QDeadlineTimer deadline(ms);
    while (!deadline.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, int(deadline.remainingTime()));
    }
}

/// Expands every collapsed part below @p item: a row with `expandable` and
/// `expanded`, a section with `expanded`, and a card with `collapsed`. Returns
/// the number of parts that it expanded.
int expandAll(QQuickItem* item)
{
    int expanded = 0;
    if (!item->isVisible()) {
        return expanded;
    }
    const QVariant expandable = item->property("expandable");
    const QVariant isExpanded = item->property("expanded");
    if (isExpanded.typeId() == QMetaType::Bool && !isExpanded.toBool()
        && (!expandable.isValid() || expandable.toBool())) {
        item->setProperty("expanded", true);
        ++expanded;
    }
    const QVariant collapsed = item->property("collapsed");
    if (collapsed.typeId() == QMetaType::Bool && collapsed.toBool()) {
        item->setProperty("collapsed", false);
        ++expanded;
    }
    const QList<QQuickItem*> children = item->childItems();
    for (QQuickItem* child : children) {
        expanded += expandAll(child);
    }
    return expanded;
}

QString describe(const QQuickItem* item)
{
    QString name = QString::fromLatin1(item->metaObject()->className());
    // A type from QML has a class name like Label_QMLTYPE_12.
    const qsizetype suffix = name.indexOf(QLatin1String("_QML"));
    if (suffix > 0) {
        name.truncate(suffix);
    }
    const QString text = item->property("text").toString().simplified();
    if (!text.isEmpty()) {
        name += QStringLiteral(" \"%1\"").arg(text.left(48));
    }
    return name;
}

/// Records each text and each control below @p item that reaches past the
/// left or the right edge of the area that shows it: the window, or an
/// ancestor that clips. Such an item is cut off, or overlaps its neighbor.
/// [@p left, @p right] is that area in scene coordinates.
void checkOverflow(QQuickItem* item, qreal left, qreal right, const QString& where, QStringList& failures)
{
    if (!item->isVisible() || item->opacity() <= 0.0) {
        return;
    }
    const QRectF rect = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
    // A flickable that scrolls sideways shows a part of a wider content on
    // purpose.
    if (item->inherits("QQuickFlickable") && item->property("contentWidth").toReal() > item->width() + 1.0) {
        return;
    }
    const bool checked = item->inherits("QQuickText") || item->inherits("QQuickControl");
    // An item wholly outside the area is moved away on purpose (a closed
    // drawer, a page that slides in), not cut off.
    const bool overlaps = rect.right() > left && rect.left() < right;
    if (checked && overlaps && rect.width() > 0.0
        && (rect.right() > right + kOverflowTolerance || rect.left() < left - kOverflowTolerance)) {
        failures.append(QStringLiteral("%1: %2 spans x %3 to %4, past the area from %5 to %6")
                            .arg(where, describe(item))
                            .arg(rect.left(), 0, 'f', 1)
                            .arg(rect.right(), 0, 'f', 1)
                            .arg(left, 0, 'f', 1)
                            .arg(right, 0, 'f', 1));
        // Its children overflow with it. One failure is enough.
        return;
    }
    if (item->clip()) {
        // A collapsed part clips its content to nothing.
        if (rect.width() <= 0.0 || rect.height() <= 0.0) {
            return;
        }
        left = std::max(left, rect.left());
        right = std::min(right, rect.right());
    }
    const QList<QQuickItem*> children = item->childItems();
    for (QQuickItem* child : children) {
        checkOverflow(child, left, right, where, failures);
    }
}

/// Shows the active page in a window of each width of kLayoutWidths, with
/// every part expanded, and records each item that overflows.
void checkLayout(QQmlApplicationEngine& engine, QQuickWindow& window, const QString& page, const QString& mode,
                 QStringList& failures)
{
    for (const int width : kLayoutWidths) {
        window.resize(width, kLayoutHeight);
        for (int round = 0; round < kExpandRounds; ++round) {
            waitForIdle(engine, kPageTimeoutMs);
            settle(kSettleMs);
            if (expandAll(window.contentItem()) == 0) {
                break;
            }
        }
        waitForIdle(engine, kPageTimeoutMs);
        settle(kSettleMs);
        const QString where = QStringLiteral("page %1 (%2 mode, %3 px)").arg(page, mode).arg(width);
        checkOverflow(window.contentItem(), 0.0, window.width(), where, failures);
    }
}

QString modeName(bool advanced)
{
    return advanced ? QStringLiteral("advanced") : QStringLiteral("simple");
}

/// The frame of the module section @p extensionId (`<module>:<extension>`)
/// in @p item, or null.
QQuickItem* findFrame(QQuickItem* item, const QString& extensionId)
{
    if (item == nullptr) {
        return nullptr;
    }
    if (item->objectName() == QStringLiteral("module-extension:") + extensionId) {
        return item;
    }
    const auto children = item->childItems();
    for (QQuickItem* child : children) {
        if (QQuickItem* frame = findFrame(child, extensionId)) {
            return frame;
        }
    }
    return nullptr;
}

/// The child of @p frame with the object name @p name, or null.
QQuickItem* frameChild(QQuickItem* frame, const QString& name)
{
    const auto children = frame->childItems();
    for (QQuickItem* child : children) {
        if (child->objectName() == name) {
            return child;
        }
    }
    return nullptr;
}

/// The item that the Loader of the section of @p frame shows, or null.
QQuickItem* sectionItem(QQuickItem* frame)
{
    QQuickItem* loader = frameChild(frame, QStringLiteral("module-extension-section"));
    return loader != nullptr ? loader->property("item").value<QQuickItem*>() : nullptr;
}

/// Each section that the modules add to @p page is on the page, with the
/// caption of its module, and shows its QML or is hidden by its own choice.
void checkSections(QQuickWindow& window, PhosphorControl::ModuleHost& modules, const QString& page, const QString& mode,
                   QStringList& failures)
{
    const QStringList sections = modules.extensionsOn(page);
    for (const QString& id : sections) {
        const QString where = QStringLiteral("section %1 on page %2 (%3 mode)").arg(id, page, mode);
        QQuickItem* frame = findFrame(window.contentItem(), id);
        if (frame == nullptr) {
            failures.append(where + QStringLiteral(" is not on the page"));
            continue;
        }
        const QString module = id.section(QLatin1Char(':'), 0, 0);
        const std::optional<PhosphorControl::ModuleMetadata> metadata = modules.metadata(module);
        QQuickItem* caption = frameChild(frame, QStringLiteral("module-extension-caption"));
        const QString text = caption != nullptr ? caption->property("text").toString() : QString();
        if (!metadata || metadata->name.isEmpty()) {
            failures.append(where
                            + QStringLiteral(" is from module %1, which has no name in its metadata").arg(module));
        } else if (!text.contains(metadata->name)) {
            failures.append(where + QStringLiteral(" has the caption \"%1\"").arg(text));
        }
        QQuickItem* error = frameChild(frame, QStringLiteral("module-extension-error"));
        if (error != nullptr && error->isVisible()) {
            failures.append(where + QStringLiteral(" shows an error"));
        }
        QQuickItem* section = frameChild(frame, QStringLiteral("module-extension-section"));
        QQuickItem* item = sectionItem(frame);
        if (frame->isVisible() && (section == nullptr || !section->isVisible() || item == nullptr)) {
            failures.append(where + QStringLiteral(" did not load its QML"));
        } else if (frame->isVisible() && !item->isVisible()) {
            failures.append(where + QStringLiteral(" shows its caption, but its QML is hidden"));
        }
    }
}

/// Opens an ordering page first, which shows zone previews and does not read
/// the settings of the placement module itself. Its previews show the colors
/// of the user: ZoneColorDefaults of Phosphor.Components reads the settings
/// of the module.
void checkZoneColors(QQmlApplicationEngine& engine, PhosphorControl::ApplicationController& app, QStringList& failures)
{
    const QString page = QStringLiteral("placement:snapping-ordering");
    app.setCurrentPageId(page);
    if (app.currentPageId() != page) {
        failures.append(QStringLiteral("page %1 could not be made active").arg(page));
        return;
    }
    waitForIdle(engine, kPageTimeoutMs);
    QObject* zoneColors =
        engine.singletonInstance<QObject*>(QStringLiteral("Phosphor.Components"), QStringLiteral("ZoneColorDefaults"));
    QObject* context = engine.singletonInstance<QObject*>(QStringLiteral("org.phosphor.placementsettings"),
                                                          QStringLiteral("PlacementContext"));
    QObject* settings = context != nullptr ? context->property("settings").value<QObject*>() : nullptr;
    if (zoneColors == nullptr || settings == nullptr
        || zoneColors->property("settingsSource").value<QObject*>() != settings) {
        failures.append(QStringLiteral("the zone previews of %1 do not read the settings of the user").arg(page));
    }
    QObject* theme = engine.singletonInstance<QObject*>(QStringLiteral("Phosphor.Design"), QStringLiteral("Theme"));
    if (theme == nullptr || theme->property("scheme").toString() != QLatin1String("system")) {
        failures.append(QStringLiteral("the zone previews of %1 do not follow the color scheme").arg(page));
    }
}

/// Stages an edit on a page of the placement module and discards that page
/// alone, as the Discard of the shell does. The value goes back, and the page
/// is clean again. The page can reset, and the About page, which has no
/// setting, cannot.
void checkPageDiscard(QQmlApplicationEngine& engine, PhosphorControl::ApplicationController& app, QStringList& failures)
{
    const QString page = QStringLiteral("placement:general");
    app.setCurrentPageId(page);
    waitForIdle(engine, kPageTimeoutMs);
    PhosphorControl::PageController* controller = app.registry()->controller(page);
    auto* values = controller != nullptr ? controller->property("values").value<QQmlPropertyMap*>() : nullptr;
    if (app.currentPageId() != page || values == nullptr) {
        failures.append(QStringLiteral("page %1 has no values to edit").arg(page));
        return;
    }
    if (!app.canResetPage(page)) {
        failures.append(QStringLiteral("page %1 offers no Reset").arg(page));
    }
    if (app.canResetPage(QStringLiteral("plasmazones:about"))) {
        failures.append(QStringLiteral("the About page offers a Reset, but it has no setting"));
    }
    QString anchor;
    for (const QString& candidate : controller->property("anchors").toStringList()) {
        if (values->value(candidate).typeId() == QMetaType::Bool) {
            anchor = candidate;
            break;
        }
    }
    if (anchor.isEmpty()) {
        failures.append(QStringLiteral("page %1 has no switch to edit").arg(page));
        return;
    }
    const bool saved = values->value(anchor).toBool();
    values->setProperty(anchor.toUtf8().constData(), !saved);
    waitForIdle(engine, kPageTimeoutMs);
    if (!app.isPageOwnDirty(page)) {
        failures.append(QStringLiteral("an edit of %1 on %2 does not make the page dirty").arg(anchor, page));
    }
    app.discardCurrentPage();
    waitForIdle(engine, kPageTimeoutMs);
    if (values->value(anchor).toBool() != saved || app.isPageOwnDirty(page)) {
        failures.append(QStringLiteral("the Discard of %1 keeps the edit of %2").arg(page, anchor));
    }
    app.discardAll();
    waitForIdle(engine, kPageTimeoutMs);
}

#ifdef PLASMAZONES_USE_KDE_FRAMEWORKS
/// Shows the KWin consent section of the plasmazones module in both of its
/// states: shown while the workspaces are on and the user has not consented,
/// and hidden with its caption once the user consents. The Discard of the
/// page discards the staged consent, because the section is on the page.
/// Discards the other edits.
void checkKWinConsent(QQmlApplicationEngine& engine, QQuickWindow& window, PhosphorControl::ApplicationController& app,
                      Facet::SettingsHost& host, QStringList& failures)
{
    PhosphorControl::ModuleHost& modules = *host.modules();
    const QString page = QStringLiteral("placement:workspaces-behavior");
    const QString id = QStringLiteral("plasmazones:workspacesKWinConsent");
    QPointer<QObject> domain;
    const auto extensions = modules.moduleExtensions(QStringLiteral("plasmazones"));
    for (const auto& extension : extensions) {
        if (extension.id == QLatin1String("workspacesKWinConsent")) {
            domain = extension.domain;
        }
    }
    PhosphorControl::PageToggle* toggle = app.pageToggle(QStringLiteral("placement:workspaces"));
    if (domain == nullptr || toggle == nullptr) {
        failures.append(QStringLiteral("the KWin consent section or the workspaces toggle is missing"));
        return;
    }
    app.registry()->setShowAdvanced(true);
    app.setCurrentPageId(page);
    toggle->requestChecked(true);
    waitForIdle(engine, kPageTimeoutMs);
    settle(kSettleMs);
    QQuickItem* frame = findFrame(window.contentItem(), id);
    QQuickItem* item = frame != nullptr ? sectionItem(frame) : nullptr;
    if (domain == nullptr || frame == nullptr || !domain->property("shown").toBool() || !frame->isVisible()
        || item == nullptr || !item->isVisible() || item->height() <= 0) {
        failures.append(QStringLiteral("the KWin consent section does not show while the workspaces are on"));
    }
    if (!QMetaObject::invokeMethod(domain, "consent")) {
        failures.append(QStringLiteral("the KWin consent section has no consent()"));
        return;
    }
    waitForIdle(engine, kPageTimeoutMs);
    settle(kSettleMs);
    frame = findFrame(window.contentItem(), id);
    if (domain == nullptr || frame == nullptr || domain->property("shown").toBool() || frame->isVisible()) {
        failures.append(QStringLiteral("the KWin consent section still shows after the consent"));
    }
    if (domain == nullptr || !domain->property("dirty").toBool()) {
        failures.append(QStringLiteral("the consent is not staged"));
    }
    if (!app.isPageOwnDirty(page)) {
        failures.append(QStringLiteral("the staged consent does not make its page dirty"));
    }
    app.discardCurrentPage();
    waitForIdle(engine, kPageTimeoutMs);
    if (domain == nullptr || domain->property("dirty").toBool()) {
        failures.append(QStringLiteral("the Discard of its page keeps the staged consent"));
    }
    app.discardAll();
    waitForIdle(engine, kPageTimeoutMs);
}
#endif

} // namespace

void install()
{
    s_previousHandler = qInstallMessageHandler(recordMessage);
}

int run(QQmlApplicationEngine& engine, PhosphorControl::ApplicationController& app, Facet::SettingsHost& host,
        const QStringList& moduleIds, const std::vector<std::unique_ptr<QQmlComponent>>& components)
{
    QStringList failures;
    PhosphorControl::ModuleHost& modules = *host.modules();

    // The command line of the check names no page, so the window opened at
    // the overview.
    const QString startPage = PlasmaZones::startAddress(QString());
    if (app.currentPageId() != startPage) {
        failures.append(
            QStringLiteral("the window opened at page \"%1\" and not at %2").arg(app.currentPageId(), startPage));
    }

    // Both modules, through the loader, as a user who opens their pages gets
    // them.
    for (const QString& id : moduleIds) {
        QString error;
        if (!modules.loadModule(id, &error)) {
            failures.append(QStringLiteral("module %1 did not load: %2").arg(id, error));
        }
    }
    // The catalog takes a module of the same id from a later directory when
    // it refuses the file of the build tree, so the check would show the
    // installed pages. A refused file under PHOSPHOR_WORKS_PLUGIN_PATH fails.
    const QStringList checkedDirs =
        qEnvironmentVariable("PHOSPHOR_WORKS_PLUGIN_PATH").split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const PhosphorRegistry::RefusedPlugin& refused : modules.refusedModules()) {
        const QString file = QFileInfo(refused.filePath).absoluteFilePath();
        const bool checked = std::any_of(checkedDirs.cbegin(), checkedDirs.cend(), [&file](const QString& dir) {
            const QFileInfo info(dir);
            return file.startsWith(info.absoluteFilePath() + QLatin1Char('/'))
                || (!info.canonicalFilePath().isEmpty()
                    && file.startsWith(info.canonicalFilePath() + QLatin1Char('/')));
        });
        if (checked) {
            failures.append(QStringLiteral("the module file %1 was refused: %2").arg(refused.filePath, refused.reason));
        }
    }

    // Every QML file of the app compiles, also the ones that no page loads
    // at once (a dialog, a row of a list, a part that a Loader builds later).
    QDeadlineTimer compileDeadline(kCompileTimeoutMs);
    for (const auto& component : components) {
        while (component->isLoading() && !compileDeadline.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, kPassMs);
        }
        if (component->isLoading()) {
            failures.append(
                QStringLiteral("%1 did not compile in %2 ms").arg(component->url().toString()).arg(kCompileTimeoutMs));
        } else if (component->isError()) {
            for (const QQmlError& error : component->errors()) {
                failures.append(error.toString());
            }
        }
    }

    // Every page with QML, in the mode that shows it. A page that both modes
    // show is shown in each, because its parent and its neighbors differ.
    auto* window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (window == nullptr) {
        failures.append(QStringLiteral("the main window is not a QQuickWindow"));
    }
    checkZoneColors(engine, app, failures);
    checkPageDiscard(engine, app, failures);

    PhosphorControl::PageRegistry* tree = app.registry();
    int shown = 0;
    int sections = 0;
    for (const bool advanced : {false, true}) {
        tree->setShowAdvanced(advanced);
        if (!waitForIdle(engine, kPageTimeoutMs)) {
            failures.append(QStringLiteral("the %1 mode did not finish loading").arg(modeName(advanced)));
        }
        QStringList ids;
        for (const auto& entry : tree->allPagesRef()) {
            if (!entry.qmlSource.isEmpty() && tree->allowedInMode(entry.id, advanced)) {
                ids.append(entry.id);
            }
        }
        for (const QString& id : std::as_const(ids)) {
            app.setCurrentPageId(id);
            if (app.currentPageId() != id) {
                failures.append(
                    QStringLiteral("page %1 could not be made active in the %2 mode").arg(id, modeName(advanced)));
                continue;
            }
            if (!waitForIdle(engine, kPageTimeoutMs)) {
                failures.append(QStringLiteral("page %1 did not finish loading in %2 ms").arg(id).arg(kPageTimeoutMs));
            }
            if (window != nullptr) {
                checkLayout(engine, *window, id, modeName(advanced), failures);
                checkSections(*window, modules, id, modeName(advanced), failures);
                sections += modules.extensionsOn(id).size();
            }
            ++shown;
        }
    }
#ifdef PLASMAZONES_USE_KDE_FRAMEWORKS
    if (window != nullptr) {
        checkKWinConsent(engine, *window, app, host, failures);
    }
#endif

    {
        QMutexLocker lock(&s_mutex);
        failures.append(s_warnings);
    }
    print(QStringLiteral("%1 QML files compiled, %2 pages shown, %3 module sections checked")
              .arg(components.size())
              .arg(shown)
              .arg(sections));
    if (shown == 0) {
        failures.append(QStringLiteral("no page was shown"));
    }
    for (const QString& failure : std::as_const(failures)) {
        print(failure);
    }
    print(failures.isEmpty() ? QStringLiteral("passed") : QStringLiteral("%1 failures").arg(failures.size()));
    return failures.isEmpty() ? 0 : 1;
}

} // namespace PlasmaZones::PageCheck
