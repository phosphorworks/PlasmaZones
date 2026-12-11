// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_settings_host.cpp
 * @brief The host tier of the settings app (settings/host): the deep-link
 *        address of the command line, the navigation, and the deep-link
 *        adaptor on the single-instance D-Bus name.
 *
 * The test links the host and phosphor-control only, as the host does. It runs
 * on the private session bus of the test launcher.
 */

#include <hostcommandline.h>
#include <hostlaunchcontroller.h>
#include <settingshost.h>

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/PageController.h>
#include <PhosphorControl/PageRegistry.h>

#include <QDBusConnection>
#include <QRegularExpression>
#include <QTest>

namespace {

/// A page with no staged state.
class StubPage : public PhosphorControl::PageController
{
public:
    explicit StubPage(const QString& id, QObject* parent = nullptr)
        : PhosphorControl::PageController(id, parent)
    {
    }
    bool isDirty() const override
    {
        return false;
    }
    void apply() override
    {
    }
    void discard() override
    {
    }
};

/// An application with the pages "first" and "second".
struct TwoPages
{
    PhosphorControl::ApplicationController app;
    TwoPages()
    {
        app.registerPage(new StubPage(QStringLiteral("first")), QString(), QStringLiteral("First"),
                         QUrl(QStringLiteral("qrc:/first.qml")));
        app.registerPage(new StubPage(QStringLiteral("second")), QString(), QStringLiteral("Second"),
                         QUrl(QStringLiteral("qrc:/second.qml")));
    }
};

} // namespace

class TestSettingsHost : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void deepLinkAddress_data()
    {
        QTest::addColumn<QString>("page");
        QTest::addColumn<QString>("setting");
        QTest::addColumn<QString>("section");
        QTest::addColumn<QString>("address");
        QTest::newRow("nothing") << QString() << QString() << QString() << QString();
        QTest::newRow("page") << QStringLiteral("tiling") << QString() << QString() << QStringLiteral("tiling");
        QTest::newRow("setting") << QStringLiteral("tiling") << QStringLiteral("gaps") << QString()
                                 << QStringLiteral("tiling#gaps");
        QTest::newRow("section") << QStringLiteral("tiling") << QString() << QStringLiteral("focus")
                                 << QStringLiteral("tiling#focus");
        QTest::newRow("setting before section") << QStringLiteral("tiling") << QStringLiteral("gaps")
                                                << QStringLiteral("focus") << QStringLiteral("tiling#gaps");
        QTest::newRow("anchor without page") << QString() << QStringLiteral("gaps") << QString() << QString();
    }

    /// --page, --setting and --section make one address. An anchor without a
    /// page cannot open, so it gives no address.
    void deepLinkAddress()
    {
        QFETCH(QString, page);
        QFETCH(QString, setting);
        QFETCH(QString, section);
        QFETCH(QString, address);
        if (page.isEmpty() && !(setting.isEmpty() && section.isEmpty())) {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("it requires --page")));
        }
        QCOMPARE(Facet::deepLinkAddress(page, setting, section), address);
    }

    /// The parser reads the short and long forms, and keeps the options that
    /// the app adds.
    void commandLine_readsTheDeepLinkAndTheAppOptions()
    {
        Facet::HostCommandLine commandLine(QStringLiteral("Test"));
        const QCommandLineOption appOption(QStringLiteral("check-pages"));
        commandLine.parser().addOption(appOption);
        QVERIFY(commandLine.parser().parse({QStringLiteral("program"), QStringLiteral("-p"), QStringLiteral("tiling"),
                                            QStringLiteral("--section"), QStringLiteral("focus"),
                                            QStringLiteral("--check-pages")}));
        QCOMPARE(commandLine.address(), QStringLiteral("tiling#focus"));
        QVERIFY(commandLine.parser().isSet(appOption));
    }

    /// The default navigator opens the page in the ApplicationController and
    /// hands it the anchor.
    void navigateTo_opensThePageAndHandsItTheAnchor()
    {
        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        QCOMPARE(host.controller(), &pages.app);
        host.navigateTo(QStringLiteral("second#gaps"));
        QCOMPARE(pages.app.currentPageId(), QStringLiteral("second"));
        QCOMPARE(pages.app.takePendingAnchor(QStringLiteral("second")), QStringLiteral("gaps"));

        host.navigateTo(QStringLiteral("first"));
        QCOMPARE(pages.app.currentPageId(), QStringLiteral("first"));
        QCOMPARE(pages.app.takePendingAnchor(QStringLiteral("first")), QString());
    }

    /// The navigator of the app replaces the default, an empty address
    /// reaches no navigator, and an empty navigator restores the default.
    void navigateTo_usesTheNavigatorOfTheApp()
    {
        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        QStringList opened;
        host.setNavigator([&opened](const QString& address) {
            opened.append(address);
        });
        host.navigateTo(QStringLiteral("second#gaps"));
        host.navigateTo(QString());
        QCOMPARE(opened, QStringList{QStringLiteral("second#gaps")});
        QCOMPARE(pages.app.currentPageId(), QString());

        host.setNavigator({});
        host.navigateTo(QStringLiteral("second"));
        QCOMPARE(pages.app.currentPageId(), QStringLiteral("second"));
    }

    /// The host holds a ModuleHost over its ApplicationController.
    void modules_isOverTheController()
    {
        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        QVERIFY(host.modules() != nullptr);
        QCOMPARE(host.modules()->parent(), &host);
    }

    /// A second launch finds the claimed name, and its setActivePage call
    /// reaches the navigator through the adaptor.
    void claimInstance_receivesTheDeepLinkOfASecondLaunch()
    {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QSKIP("No session bus");
        }
        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        QStringList opened;
        host.setNavigator([&opened](const QString& address) {
            opened.append(address);
        });
        QVERIFY(!Facet::forwardToRunningInstance(QString()));
        QVERIFY(host.claimInstance());
        QVERIFY(Facet::forwardToRunningInstance(QString()));

        // Qt sends a call to a name of this connection locally, so the call
        // reaches the adaptor while this thread waits for its reply.
        QVERIFY(Facet::forwardToRunningInstance(QStringLiteral("second#gaps")));
        QTRY_COMPARE(opened, QStringList{QStringLiteral("second#gaps")});
    }

    /// A second claim keeps the name and the adaptor of the first.
    void claimInstance_twiceKeepsTheName()
    {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QSKIP("No session bus");
        }
        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        QStringList opened;
        host.setNavigator([&opened](const QString& address) {
            opened.append(address);
        });
        QVERIFY(host.claimInstance());
        QVERIFY(host.claimInstance());
        QVERIFY(Facet::forwardToRunningInstance(QStringLiteral("first")));
        QTRY_COMPARE(opened, QStringList{QStringLiteral("first")});
    }
};

QTEST_GUILESS_MAIN(TestSettingsHost)
#include "test_settings_host.moc"
