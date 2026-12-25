// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "plasmazones_export.h"

#include <QFont>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QQmlEngine;
class QWindow;

namespace PlasmaZones {

/**
 * The interface font of a program. The font that the shell of the desktop
 * publishes comes first, then the general font of the desktop, then the font
 * that Phosphor.Design brings. The user has no setting for it here.
 *
 * It gives the family to Phosphor.Design in the engine, at once and after each
 * change of the shell or the desktop. A program with windows of its own also
 * gives a function that sets the application font. The application font already
 * is the font of the desktop, so it changes only while another family is in use.
 *
 * A text that names no family takes the application font when it is made. The
 * controls that are there already follow the font of their ApplicationWindow,
 * so each such window has the family too, for the same time. With the font of
 * the desktop in use, the windows set none. The size always stays the one of
 * the desktop.
 *
 * Make it after the engine has its import paths and before it loads a window.
 */
class PLASMAZONES_EXPORT InterfaceFont : public QObject
{
    Q_OBJECT

public:
    struct Sources
    {
        /// Whether the interface can show its text with a family.
        std::function<bool(const QString&)> usable;
        /// The general font of the desktop.
        std::function<QFont()> desktopFont;
        /// Sets the font of the application, or empty for a program that shows
        /// only Phosphor.Design. A program with widgets gives
        /// QApplication::setFont. The Plasma style paints the text of a button
        /// with the font of its widget class, which only that call clears.
        std::function<void(const QFont&)> setApplicationFont;
    };

    /// Uses Theme and Metrics of Phosphor.Design in @p engine.
    InterfaceFont(QQmlEngine& engine, Sources sources, QObject* parent = nullptr);
    /// @p theme has the property desktopFont with a change signal, and
    /// @p metrics the property uiFont. Each can be null.
    InterfaceFont(QObject* theme, QObject* metrics, Sources sources, QObject* parent = nullptr);

    bool eventFilter(QObject* watched, QEvent* event) override;

    /// Give the font to the application again: a new widget style sets the
    /// font of each widget class.
    void applyAgain();

private Q_SLOTS:
    void update();

private:
    /// After a change of the application font by the desktop.
    void followDesktop();
    void setApplicationFont(const QFont& font);
    /// Gives each window its font and draws its items again.
    void refreshWindows();
    void setWindowFont(QWindow& window);

    QPointer<QObject> m_theme;
    QPointer<QObject> m_metrics;
    Sources m_sources;
    /// The family that the application font has in place of the one of the
    /// desktop, or empty.
    QString m_applied;
};

} // namespace PlasmaZones
