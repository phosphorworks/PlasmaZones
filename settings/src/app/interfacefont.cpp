// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app/interfacefont.h"

#include <PhosphorDesign/Fonts.h>
#include <hostlogging.h>

#include <QApplication>
#include <QEvent>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStyle>

#include <utility>

namespace Facet {

namespace {

QObject* designSingleton(QQmlEngine& engine, const char* name)
{
    auto* const singleton = engine.singletonInstance<QObject*>("Phosphor.Design", name);
    if (singleton == nullptr) {
        qCWarning(lcHost) << "Phosphor.Design has no" << name << "so the interface font does not apply";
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

void applyAfterStyleChanges(InterfaceFont* font)
{
    QObject::connect(
        QApplication::style(), &QObject::destroyed, font,
        [font] {
            font->applyAgain();
            applyAfterStyleChanges(font);
        },
        Qt::QueuedConnection);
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
    connect(m_theme, SIGNAL(desktopFontChanged()), this, SLOT(update()));
    connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, this, &InterfaceFont::update);
    qGuiApp->installEventFilter(this);
    update();
}

bool InterfaceFont::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == qGuiApp && event->type() == QEvent::ApplicationFontChange) {
        QMetaObject::invokeMethod(this, &InterfaceFont::followDesktop, Qt::QueuedConnection);
    } else if (event->type() == QEvent::Show && !m_applied.isEmpty()) {
        if (auto* const window = qobject_cast<QWindow*>(watched)) {
            setWindowFont(*window);
        }
    }
    return QObject::eventFilter(watched, event);
}

void InterfaceFont::followDesktop()
{
    update();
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
    m_metrics->setProperty("uiFont", family);
    if (!m_sources.setApplicationFont) {
        return;
    }
    const QString shown = m_metrics->property("fontUi").toString();
    if (!shown.isEmpty() && shown != desktop.family()) {
        if (m_applied != shown || QGuiApplication::font().family() != shown) {
            m_applied = shown;
            applyAgain();
        }
    } else if (!m_applied.isEmpty()) {
        m_applied.clear();
        setApplicationFont(desktop);
    }
}

void InterfaceFont::applyAgain()
{
    if (m_applied.isEmpty() || !m_sources.setApplicationFont) {
        return;
    }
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
    const QWindowList windows = QGuiApplication::topLevelWindows();
    for (QWindow* const window : windows) {
        setWindowFont(*window);
        if (auto* const quickWindow = qobject_cast<QQuickWindow*>(window)) {
            polishAll(*quickWindow->contentItem());
        }
    }
}

std::unique_ptr<InterfaceFont> makeWidgetInterfaceFont(QQmlEngine& engine)
{
    InterfaceFont::Sources sources{
        .usable =
            [](const QString& family) {
                return PhosphorDesign::isInterfaceFont(family, QLocale());
            },
        .desktopFont =
            [] {
                return QFontDatabase::systemFont(QFontDatabase::GeneralFont);
            },
        .setApplicationFont =
            [](const QFont& font) {
                QApplication::setFont(font);
            },
    };
    auto font = std::make_unique<InterfaceFont>(engine, std::move(sources));
    applyAfterStyleChanges(font.get());
    return font;
}

} // namespace Facet
