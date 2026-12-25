// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/interfacefontwidgets.h"
#include "host/kwinsurfacepresentation.h"

#include <QApplication>
#include <QFont>
#include <QFontDatabase>
#include <QLocale>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include <QtPlugin>

#include <memory>

Q_IMPORT_PLUGIN(Phosphor_DesignPlugin)

using namespace PlasmaZones;

namespace {

const QString Bundled = QStringLiteral("Manrope");
/// The other bundled family, so it is on each computer.
const QString Other = QStringLiteral("JetBrains Mono");
const QString Missing = QStringLiteral("PlasmaZones No Such Font");

/// An item that counts the passes in which it can draw itself again, as an item
/// of the Plasma style does.
class PolishCounter : public QQuickItem
{
public:
    using QQuickItem::QQuickItem;
    int passes = 0;

protected:
    void updatePolish() override
    {
        ++passes;
    }
};

} // namespace

/**
 * The interface font: the shell, then the desktop, then the bundled font, in
 * the engine of a program and in its application font.
 */
class TestInterfaceFont : public QObject
{
    Q_OBJECT

private:
    /// A program with a stand-in for the shell and for the desktop.
    struct Program
    {
        QQmlEngine engine;
        std::unique_ptr<QObject> theme;
        QFont desktop = QGuiApplication::font();
        int applied = 0;
        std::unique_ptr<InterfaceFont> font;

        void start(const QString& shellFamily, const QString& desktopFamily, bool windows = true)
        {
            QQmlComponent component(&engine);
            component.setData("import QtQml\nQtObject { property string desktopFont }", QUrl());
            theme.reset(component.create());
            QVERIFY2(theme, qPrintable(component.errorString()));
            theme->setProperty("desktopFont", shellFamily);
            desktop.setFamily(desktopFamily);
            QApplication::setFont(desktop);
            InterfaceFont::Sources sources = interfaceFontSources();
            sources.desktopFont = [this] {
                return desktop;
            };
            if (windows) {
                sources.setApplicationFont = [this](const QFont& next) {
                    ++applied;
                    QApplication::setFont(next);
                };
            }
            font = std::make_unique<InterfaceFont>(
                theme.get(), engine.singletonInstance<QObject*>("Phosphor.Design", "Metrics"), std::move(sources));
        }

        void setShell(const QString& family)
        {
            theme->setProperty("desktopFont", family);
        }

        /// As the platform theme does it.
        void setDesktop(const QString& family, qreal size)
        {
            desktop.setFamily(family);
            desktop.setPointSizeF(size);
            QApplication::setFont(desktop);
        }

        QString shown()
        {
            return engine.singletonInstance<QObject*>("Phosphor.Design", "Metrics")->property("fontUi").toString();
        }
    };

    QFont m_font;

private Q_SLOTS:
    void initTestCase()
    {
        // The bundled fonts have the letters of this language.
        QLocale::setDefault(QLocale(QLocale::English));
    }

    void init()
    {
        m_font = QApplication::font();
    }

    void cleanup()
    {
        QApplication::setFont(m_font);
    }

    void theOrderOfTheSources_data()
    {
        QTest::addColumn<QString>("shell");
        QTest::addColumn<QString>("desktop");
        QTest::addColumn<QString>("shown");
        QTest::newRow("the shell wins") << Other << Bundled << Other;
        QTest::newRow("no shell") << QString() << Other << Other;
        QTest::newRow("the shell has a font that is not installed") << Missing << Other << Other;
        QTest::newRow("no usable font") << Missing << Missing << Bundled;
    }
    void theOrderOfTheSources()
    {
        QFETCH(const QString, shell);
        QFETCH(const QString, desktop);
        QFETCH(const QString, shown);
        Program program;
        program.start(shell, desktop);
        QCOMPARE(program.shown(), shown);
        QCOMPARE(QApplication::font().family(), shown);
    }

    void aChangeOfTheShellShowsAtOnce()
    {
        Program program;
        program.start(QString(), Bundled);
        // The application has the font of the desktop, so nothing sets it.
        QCOMPARE(program.applied, 0);
        program.setShell(Other);
        QCOMPARE(program.shown(), Other);
        QCOMPARE(QApplication::font().family(), Other);
        QCOMPARE(QApplication::font().pointSizeF(), program.desktop.pointSizeF());
        // The shell ends.
        program.setShell(QString());
        QCOMPARE(program.shown(), Bundled);
        QCOMPARE(QApplication::font(), program.desktop);
    }

    /// The controls that exist follow too, with no shell and with one.
    void aChangeOfTheDesktopShows()
    {
        Program program;
        program.start(QString(), Bundled);
        QQmlComponent component(&program.engine);
        component.setData(
            "import QtQuick.Controls.Basic\n"
            "ApplicationWindow { Button { objectName: \"button\" } }",
            QUrl());
        const std::unique_ptr<QObject> window(component.create());
        QVERIFY2(window != nullptr, qPrintable(component.errorString()));
        const auto button = [&window] {
            return window->findChild<QObject*>(QStringLiteral("button"))->property("font").value<QFont>();
        };
        QCOMPARE(button().family(), Bundled);
        const qreal size = program.desktop.pointSizeF();
        program.setDesktop(Other, size);
        QTRY_COMPARE(program.shown(), Other);
        QCOMPARE(program.applied, 0);
        QTRY_COMPARE(button().family(), Other);
        program.setDesktop(Other, size + 1);
        QTRY_COMPARE(button().pointSizeF(), size + 1);

        // With a shell, only the size of the desktop counts.
        program.setShell(Bundled);
        QCOMPARE(QApplication::font().family(), Bundled);
        program.setDesktop(Other, size + 3);
        QTRY_COMPARE(QApplication::font().family(), Bundled);
        QCOMPARE(QApplication::font().pointSizeF(), size + 3);
        QTRY_COMPARE(button().pointSizeF(), size + 3);
        QCOMPARE(button().family(), Bundled);
        QCOMPARE(program.shown(), Bundled);
    }

    /// The daemon has no windows with controls.
    void aProgramWithNoApplicationFontKeepsIt()
    {
        Program program;
        program.start(Other, Bundled, false);
        QCOMPARE(program.shown(), Other);
        QCOMPARE(QApplication::font().family(), Bundled);
    }

    /// The presentation host of the daemon gives the font of the desktop to
    /// the engine of the overlays.
    void theOverlaysHaveTheFont()
    {
        KWinSurfacePresentation presentation;
        QQmlEngine engine;
        presentation.configureQmlEngine(engine);
        QVERIFY(engine.findChild<InterfaceFont*>() != nullptr);
        const QString desktop = QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
        QCOMPARE(engine.singletonInstance<QObject*>("Phosphor.Design", "Metrics")->property("uiFont").toString(),
                 interfaceFontSources().usable(desktop) ? desktop : QString());
    }

    /// The Plasma style paints a button with the font of its widget class, so
    /// that font follows the shell too.
    void eachWidgetClassHasTheFont()
    {
        Program program;
        program.start(QString(), Bundled);
        QApplication::setFont(QFont(Missing), "QPushButton");
        program.setShell(Other);
        QCOMPARE(QApplication::font("QPushButton").family(), Other);
    }

    /// A new widget style brings the desktop font back to the widget classes
    /// with no event, so the font applies again after it.
    void theFontAppliesAgainAfterAStyleChange()
    {
        Program program;
        program.start(Other, Bundled);
        applyAfterStyleChanges(program.font.get());
        QCOMPARE(program.applied, 1);
        // Two times, because each style is another object.
        for (int change = 2; change <= 3; ++change) {
            QVERIFY(QApplication::setStyle(QStringLiteral("Fusion")) != nullptr);
            QTRY_COMPARE(program.applied, change);
        }
    }

    /// The Plasma style draws a control again only when its size changes. Each
    /// item gets a new pass, so a control of a fixed size follows too.
    void eachItemDrawsAgain()
    {
        Program program;
        program.start(QString(), Bundled);
        QQuickWindow window;
        window.resize(100, 100);
        QQuickItem parent(window.contentItem());
        PolishCounter item(&parent);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        item.polish();
        QTRY_COMPARE(item.passes, 1);
        program.setShell(Other);
        QTRY_VERIFY(item.passes > 1);
    }

    /// A control that exists already follows through the font of its window,
    /// also one that sets a size of its own. With the font of the desktop the
    /// window sets none.
    void theControlsOfAWindowFollow()
    {
        Program program;
        program.start(QString(), Bundled);
        QQmlComponent component(&program.engine);
        component.setData(
            "import QtQuick.Controls.Basic\n"
            "ApplicationWindow {\n"
            "Button { objectName: \"button\" }\n"
            "Label { objectName: \"caption\"; font.pointSize: 7 }\n"
            "Popup { objectName: \"popup\"; Label { objectName: \"inPopup\" } } }",
            QUrl());
        const std::unique_ptr<QObject> window(component.create());
        QVERIFY2(window != nullptr, qPrintable(component.errorString()));
        const auto family = [&window](const char* name) {
            return window->findChild<QObject*>(QLatin1String(name))->property("font").value<QFont>().family();
        };
        // setFamily() marks the list of the families.
        const auto setsAFamily = [](const QObject& item) {
            return (item.property("font").value<QFont>().resolveMask()
                    & (QFont::FamilyResolved | QFont::FamiliesResolved))
                != 0;
        };
        QVERIFY(!setsAFamily(*window));
        program.setShell(Other);
        QCOMPARE(family("button"), Other);
        QCOMPARE(family("caption"), Other);
        QVERIFY(setsAFamily(*window));
        // The style name of the desktop font would win over a bold weight.
        QVERIFY(window->property("font").value<QFont>().resolveMask() & QFont::StyleNameResolved);

        // A popup that was closed during the change.
        window->setProperty("visible", true);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>(QStringLiteral("popup")), "open"));
        QTRY_COMPARE(family("inPopup"), Other);

        // A window that comes later.
        const std::unique_ptr<QObject> later(component.create());
        QVERIFY2(later != nullptr, qPrintable(component.errorString()));
        later->setProperty("visible", true);
        QCOMPARE(later->property("font").value<QFont>().family(), Other);
        QVERIFY(setsAFamily(*later));

        // The shell ends.
        program.setShell(QString());
        QVERIFY(!setsAFamily(*window));
        QVERIFY(!setsAFamily(*later));
        QCOMPARE(family("button"), Bundled);
        QCOMPARE(family("caption"), Bundled);
        QCOMPARE(family("inPopup"), Bundled);
    }
};

QTEST_MAIN(TestInterfaceFont)
#include "test_interface_font.moc"
