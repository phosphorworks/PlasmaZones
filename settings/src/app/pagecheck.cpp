// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "pagecheck.h"

#include "app/compositionroot.h"
#include "services/pageregistry.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/PageRegistry.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QMutex>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlIncubationController>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <csignal>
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
    // Diagnostic only (do not merge): stop in the debugger at the warning.
    if (qEnvironmentVariableIsSet("PZ_PAGECHECK_TRAP")
        && (message.contains(QLatin1String("Cannot find member"))
            || message.contains(QLatin1String("is not a function"))
            || message.contains(QLatin1String("Cannot read property")))) {
        std::fprintf(stderr, "PZ_PAGECHECK_TRAP: %s\n", qPrintable(message));
        std::fflush(stderr);
        std::raise(SIGTRAP);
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

} // namespace

void install()
{
    s_previousHandler = qInstallMessageHandler(recordMessage);
}

int run(QQmlApplicationEngine& engine, CompositionRoot& root,
        const std::vector<std::unique_ptr<QQmlComponent>>& components)
{
    QStringList failures;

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
    PageRegistry* pages = root.pageRegistry();
    const PhosphorControl::PageRegistry* tree = root.app()->registry();
    int shown = 0;
    for (const bool advanced : {false, true}) {
        pages->setAdvancedMode(advanced);
        if (!waitForIdle(engine, kPageTimeoutMs)) {
            failures.append(QStringLiteral("the %1 mode did not finish loading")
                                .arg(advanced ? QStringLiteral("advanced") : QStringLiteral("simple")));
        }
        QStringList ids;
        for (const auto& entry : tree->allPagesRef()) {
            if (!entry.qmlSource.isEmpty() && tree->allowedInMode(entry.id, advanced)) {
                ids.append(entry.id);
            }
        }
        for (const QString& id : std::as_const(ids)) {
            pages->setActivePage(id);
            if (pages->activePage() != id) {
                failures.append(QStringLiteral("page %1 could not be made active in the %2 mode")
                                    .arg(id, advanced ? QStringLiteral("advanced") : QStringLiteral("simple")));
                continue;
            }
            if (!waitForIdle(engine, kPageTimeoutMs)) {
                failures.append(QStringLiteral("page %1 did not finish loading in %2 ms").arg(id).arg(kPageTimeoutMs));
            }
            if (window != nullptr) {
                checkLayout(engine, *window, id, advanced ? QStringLiteral("advanced") : QStringLiteral("simple"),
                            failures);
            }
            ++shown;
        }
    }

    {
        QMutexLocker lock(&s_mutex);
        failures.append(s_warnings);
    }
    print(QStringLiteral("%1 QML files compiled, %2 pages shown").arg(components.size()).arg(shown));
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
