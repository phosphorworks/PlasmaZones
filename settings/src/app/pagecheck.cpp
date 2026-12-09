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
#include <QRegularExpression>
#include <QStringList>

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
