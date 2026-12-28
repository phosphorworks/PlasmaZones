// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QFont>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>
#include <memory>

class QQmlEngine;
class QWindow;

namespace Facet {

/// Keeps the interface font of the settings shell synchronized with the
/// desktop shell font, the system general font, and Phosphor.Design's fallback.
/// Lives in the shell so the window links only Phosphor.Design and Qt.
class InterfaceFont : public QObject
{
    Q_OBJECT

public:
    struct Sources
    {
        std::function<bool(const QString&)> usable;
        std::function<QFont()> desktopFont;
        std::function<void(const QFont&)> setApplicationFont;
    };

    InterfaceFont(QQmlEngine& engine, Sources sources, QObject* parent = nullptr);
    InterfaceFont(QObject* theme, QObject* metrics, Sources sources, QObject* parent = nullptr);

    bool eventFilter(QObject* watched, QEvent* event) override;

    void applyAgain();

private Q_SLOTS:
    void update();

private:
    void followDesktop();
    void setApplicationFont(const QFont& font);
    void refreshWindows();
    void setWindowFont(QWindow& window);

    QPointer<QObject> m_theme;
    QPointer<QObject> m_metrics;
    Sources m_sources;
    QString m_applied;
};

/// Creates an InterfaceFont wired to QApplication::setFont and re-applies it
/// whenever the widget style changes.
std::unique_ptr<InterfaceFont> makeWidgetInterfaceFont(QQmlEngine& engine);

} // namespace Facet
