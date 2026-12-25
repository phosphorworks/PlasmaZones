// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/interfacefont.h"
#include "common/engineruntimenamespace.h"

#include <PhosphorEngineRuntime/Logging.h>

#include <QEvent>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>

#include <utility>

namespace PlasmaZones {

namespace {

QObject* designSingleton(QQmlEngine& engine, const char* name)
{
    auto* const singleton = engine.singletonInstance<QObject*>("Phosphor.Design", name);
    if (singleton == nullptr) {
        qCWarning(lcCore) << "Phosphor.Design has no" << name << "so the interface font does not apply";
    }
    return singleton;
}

void polishAll(QQuickItem& item)
{
    item.polish();
    const QList<QQuickItem*> children = item.childItems();
    for (QQuickItem* const child : children) {
        polishAll(*child);
    }
}

} // namespace

InterfaceFont::InterfaceFont(QQmlEngine& engine, Sources sources, QObject* parent)
    : InterfaceFont(designSingleton(engine, "Theme"), designSingleton(engine, "Metrics"), std::move(sources), parent)
{
}

InterfaceFont::InterfaceFont(QObject* theme, QObject* metrics, Sources sources, QObject* parent)
    : QObject(parent)
    , m_theme(theme)
    , m_metrics(metrics)
    , m_sources(std::move(sources))
{
    if (!m_theme || !m_metrics) {
        return;
    }
    // Theme is a QML type, so its signals have no C++ pointer.
    connect(m_theme, SIGNAL(desktopFontChanged()), this, SLOT(update()));
    connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, this, &InterfaceFont::update);
    qGuiApp->installEventFilter(this);
    update();
}

bool InterfaceFont::eventFilter(QObject* watched, QEvent* event)
{
    // The platform theme sets the application font again when the user changes
    // the fonts of the desktop.
    if (watched == qGuiApp && event->type() == QEvent::ApplicationFontChange) {
        QMetaObject::invokeMethod(this, &InterfaceFont::followDesktop, Qt::QueuedConnection);
    } else if (event->type() == QEvent::Show && !m_applied.isEmpty()) {
        // A window that is newer than the font.
        if (auto* const window = qobject_cast<QWindow*>(watched)) {
            setWindowFont(*window);
        }
    }
    return QObject::eventFilter(watched, event);
}

void InterfaceFont::followDesktop()
{
    update();
    // Qt Quick Controls does not follow a change of the application font by
    // itself. With another family in use, update() did this already.
    if (m_applied.isEmpty() && m_sources.setApplicationFont) {
        refreshWindows();
    }
}

void InterfaceFont::update()
{
    if (!m_theme || !m_metrics) {
        return;
    }
    const QFont desktop = m_sources.desktopFont();
    QString family;
    for (const QString& candidate : {m_theme->property("desktopFont").toString(), desktop.family()}) {
        if (!candidate.isEmpty() && m_sources.usable(candidate)) {
            family = candidate;
            break;
        }
    }
    // Empty gives the font of the design.
    m_metrics->setProperty("uiFont", family);
    if (!m_sources.setApplicationFont) {
        return;
    }
    const QString shown = m_metrics->property("fontUi").toString();
    if (!shown.isEmpty() && shown != desktop.family()) {
        // The platform theme can also have replaced the font since the last
        // time, with a new size.
        if (m_applied != shown || QGuiApplication::font().family() != shown) {
            m_applied = shown;
            applyAgain();
        }
    } else if (!m_applied.isEmpty()) {
        // This clears the fonts of the widget classes, as the platform theme
        // itself does when the user changes a font. A tool button then has the
        // general font until the next start.
        m_applied.clear();
        setApplicationFont(desktop);
    }
}

void InterfaceFont::applyAgain()
{
    if (m_applied.isEmpty() || !m_sources.setApplicationFont) {
        return;
    }
    // The size of the desktop, and no style name of its font: "Book" would
    // select no face of another family.
    QFont font = m_sources.desktopFont();
    font.setFamily(m_applied);
    font.setStyleName(QString());
    setApplicationFont(font);
}

void InterfaceFont::setWindowFont(QWindow& window)
{
    if (window.metaObject()->indexOfProperty("font") < 0) {
        return;
    }
    // Only the family, and no style name: the one of the desktop font would win
    // over a bold weight. A font that sets nothing gives each control the
    // application font, which is the one of the desktop then.
    QFont font;
    if (!m_applied.isEmpty()) {
        font.setFamily(m_applied);
        font.setStyleName(QString());
    }
    window.setProperty("font", font);
}

void InterfaceFont::setApplicationFont(const QFont& font)
{
    m_sources.setApplicationFont(font);
    refreshWindows();
}

void InterfaceFont::refreshWindows()
{
    // The Plasma style draws a control again after a font change only when the
    // size of the control changes too. A combo box with a fixed width kept its
    // old text, so each item of each window gets a new pass here.
    const QWindowList windows = QGuiApplication::topLevelWindows();
    for (QWindow* const window : windows) {
        setWindowFont(*window);
        if (auto* const quickWindow = qobject_cast<QQuickWindow*>(window)) {
            polishAll(*quickWindow->contentItem());
        }
    }
}

} // namespace PlasmaZones
