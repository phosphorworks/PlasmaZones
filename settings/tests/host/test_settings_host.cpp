// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_settings_host.cpp
 * @brief Tests the host tier of the settings app (settings/host). Covers
 *        command-line deep links, address mapping, navigation, staged-edit
 *        discard on exit, and SingleInstanceSocket activation.
 *
 * The test links the host, phosphor-control, and phosphor-ipc, matching the
 * host firewall. It also links Qt6::DBus only to assert that the host claims
 * no D-Bus name.
 */

#include <hostcommandline.h>
#include <hostidentity.h>
#include <hostlaunchcontroller.h>
#include <settingshost.h>

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/PageController.h>
#include <PhosphorControl/PageRegistry.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <memory>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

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

/// A page with staged state, which counts its applies and discards.
class DirtyPage : public PhosphorControl::PageController
{
public:
    explicit DirtyPage(const QString& id, QObject* parent = nullptr)
        : PhosphorControl::PageController(id, parent)
    {
    }
    bool isDirty() const override
    {
        return m_dirty;
    }
    void apply() override
    {
        ++applies;
        setDirty(false);
    }
    void discard() override
    {
        ++discards;
        setDirty(false);
    }
    void setDirty(bool dirty)
    {
        if (dirty != m_dirty) {
            m_dirty = dirty;
            Q_EMIT dirtyChanged();
        }
    }

    int applies = 0;
    int discards = 0;

private:
    bool m_dirty = false;
};

/// A page whose first discard starts and never ends: it stays dirty and
/// emits no discardResult, as a D-Bus call that has no answer yet. Later
/// discards are synchronous.
class StallingPage : public DirtyPage
{
public:
    using DirtyPage::DirtyPage;
    void discard() override
    {
        if (++discards == 1) {
            return;
        }
        setDirty(false);
        Q_EMIT discardResult(true, QString());
    }
};

/// A page whose apply starts and never ends: it stays dirty and emits
/// no applyResult, as a D-Bus call that has no answer yet.
class StallingApplyPage : public DirtyPage
{
public:
    using DirtyPage::DirtyPage;
    void apply() override
    {
        ++applies;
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

/// Runs a secondary HostLaunchController::acquireOrForward() on a worker thread
/// while the main thread pumps events so the primary's SingleInstanceSocket
/// accepts and answers the call.
Facet::HostLaunchController::AcquireResult runSecondaryForward(const QString& socketPath, const QStringList& arguments,
                                                               const QString& activationToken)
{
    std::atomic<bool> done{false};
    Facet::HostLaunchController::AcquireResult result = Facet::HostLaunchController::AcquireResult::Failed;
    const std::unique_ptr<QThread> worker(QThread::create([&]() {
        Facet::HostLaunchController secondary(socketPath);
        result = secondary.acquireOrForward(arguments, activationToken, 100);
        done.store(true);
    }));
    worker->start();
    const bool finished = QTest::qWaitFor(
        [&done]() {
            return done.load();
        },
        5000);
    worker->wait();
    return finished ? result : Facet::HostLaunchController::AcquireResult::Failed;
}

/// Acquires an exclusive flock on @p path without listening on a socket,
/// simulating an existing primary that is exiting or unreachable.
int holdLockFile(const QString& path)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) {
        return -1;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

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

    /// The map of the app turns each address into the one that opens, before
    /// the navigator gets it, also for a deep link of a second launch. An
    /// empty map passes each address as it is.
    void addressMap_rewritesEachAddress()
    {
        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        host.setAddressMap([](const QString& address) {
            return address == QStringLiteral("old") ? QStringLiteral("second#gaps") : address;
        });
        host.navigateTo(QStringLiteral("old"));
        QCOMPARE(pages.app.currentPageId(), QStringLiteral("second"));
        QCOMPARE(pages.app.takePendingAnchor(QStringLiteral("second")), QStringLiteral("gaps"));
        host.navigateTo(QStringLiteral("first"));
        QCOMPARE(pages.app.currentPageId(), QStringLiteral("first"));

        QStringList opened;
        host.setNavigator([&opened](const QString& address) {
            opened.append(address);
        });
        host.navigateTo(QStringLiteral("old"));
        QCOMPARE(opened, QStringList{QStringLiteral("second#gaps")});

        host.setAddressMap({});
        host.navigateTo(QStringLiteral("old"));
        QCOMPARE(opened, (QStringList{QStringLiteral("second#gaps"), QStringLiteral("old")}));
    }

    /// The host goes before the ApplicationController. It discards the
    /// staged edits then, so that the config backends of the modules, which
    /// go with the controller, do not save them.
    void destroyingTheHost_discardsTheStagedEdits()
    {
        PhosphorControl::ApplicationController app;
        auto* page = new DirtyPage(QStringLiteral("first"));
        app.registerPage(page, QString(), QStringLiteral("First"), QUrl(QStringLiteral("qrc:/first.qml")));
        {
            Facet::SettingsHost host(&app);
            page->setDirty(true);
            QVERIFY(app.isDirty());
        }
        QCOMPARE(page->discards, 1);
        QCOMPARE(page->applies, 0);
        QVERIFY(!app.isDirty());
    }

    /// A quit that does not come from the window, such as one that the end
    /// of the session asks for, discards the staged edits too, before the
    /// event loop returns.
    void quit_discardsTheStagedEdits()
    {
        PhosphorControl::ApplicationController app;
        auto* page = new DirtyPage(QStringLiteral("first"));
        app.registerPage(page, QString(), QStringLiteral("First"), QUrl(QStringLiteral("qrc:/first.qml")));
        Facet::SettingsHost host(&app);
        page->setDirty(true);
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        QCoreApplication::exec();
        QCOMPARE(page->discards, 1);
        QCOMPARE(page->applies, 0);
        QVERIFY(!app.isDirty());
    }

    /// A Discard of the footer can still wait for a domain when the app
    /// ends. The host stops that batch and discards again, so that the config
    /// backends do not save the edits.
    void destroyingTheHost_discardsWhileADiscardWaits()
    {
        PhosphorControl::ApplicationController app;
        auto* page = new StallingPage(QStringLiteral("first"));
        app.registerPage(page, QString(), QStringLiteral("First"), QUrl(QStringLiteral("qrc:/first.qml")));
        {
            Facet::SettingsHost host(&app);
            page->setDirty(true);
            app.discardAllAsync();
            QVERIFY(app.isDiscarding());
            QVERIFY(app.isDirty());
        }
        QCOMPARE(page->discards, 2);
        QVERIFY(!app.isDiscarding());
        QVERIFY(!app.isDirty());
    }

    /// A Save can still wait for a domain when the app ends. The host stops
    /// that batch and discards, so that the config backends do not save the
    /// rest of the edits.
    void destroyingTheHost_discardsWhileASaveWaits()
    {
        PhosphorControl::ApplicationController app;
        auto* page = new StallingApplyPage(QStringLiteral("first"));
        app.registerPage(page, QString(), QStringLiteral("First"), QUrl(QStringLiteral("qrc:/first.qml")));
        {
            Facet::SettingsHost host(&app);
            page->setDirty(true);
            app.applyAllAsync();
            QVERIFY(app.isApplying());
            QVERIFY(app.isDirty());
        }
        QCOMPARE(page->applies, 1);
        QCOMPARE(page->discards, 1);
        QVERIFY(!app.isApplying());
        QVERIFY(!app.isDirty());
    }

    /// The host holds a ModuleHost over its ApplicationController, and
    /// defaultStartAddress() picks the first visible page with QML.
    void modules_isOverTheController()
    {
        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        QVERIFY(host.modules() != nullptr);
        QCOMPARE(host.modules()->parent(), &host);
        QCOMPARE(host.property("modules").value<PhosphorControl::ModuleHost*>(), host.modules());
        QCOMPARE(host.defaultStartAddress(), QStringLiteral("first"));
    }

    /// Primary creates missing parent directories, registers no D-Bus service,
    /// and receives forwarded arguments and XDG activation tokens from a
    /// secondary launch over SingleInstanceSocket.
    void hostLaunchController_primaryAndSecondaryForwardArgsAndToken()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("nested/dir/settings.sock"));

        QStringList opened;
        QStringList tokens;
        Facet::HostLaunchController primary(socketPath, [&opened](const QString& address) {
            opened.append(address);
        });
        primary.setActivationHandler([&tokens](const QString& token) {
            tokens.append(token);
        });

        QCOMPARE(primary.acquireOrForward({QStringLiteral("plasmazones-settings")}),
                 Facet::HostLaunchController::AcquireResult::Primary);

        if (QDBusConnection::sessionBus().isConnected() && QDBusConnection::sessionBus().interface()) {
            QVERIFY(
                !QDBusConnection::sessionBus().interface()->isServiceRegistered(QString(Facet::HostIdentity::AppId)));
        }

        const auto secondaryResult =
            runSecondaryForward(socketPath,
                                {QStringLiteral("plasmazones-settings"), QStringLiteral("--page"),
                                 QStringLiteral("second"), QStringLiteral("--setting"), QStringLiteral("gaps")},
                                QStringLiteral("xdg-token-42"));
        QCOMPARE(secondaryResult, Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(opened, QStringList{QStringLiteral("second#gaps")});
        QCOMPARE(tokens, QStringList{QStringLiteral("xdg-token-42")});
    }

    /// The primary handles empty, anchor-only, help/version, and malformed
    /// secondary launches without crashing or misnavigating.
    void hostLaunchController_handlesEmptyAnchorOnlyAndMalformedArgs()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("args.sock"));

        QStringList opened;
        QStringList tokens;
        Facet::HostLaunchController primary(socketPath, [&opened](const QString& address) {
            opened.append(address);
        });
        primary.setActivationHandler([&tokens](const QString& token) {
            tokens.append(token);
        });
        QCOMPARE(primary.acquireOrForward({QStringLiteral("plasmazones-settings")}),
                 Facet::HostLaunchController::AcquireResult::Primary);

        // Plain relaunch with no --page raises the window without changing pages.
        QCOMPARE(runSecondaryForward(socketPath, {QStringLiteral("plasmazones-settings")}, QStringLiteral("tok-plain")),
                 Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(tokens, QStringList{QStringLiteral("tok-plain")});
        QVERIFY(opened.isEmpty());

        // Anchor without --page warns and raises without changing pages.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("it requires --page")));
        QCOMPARE(runSecondaryForward(
                     socketPath,
                     {QStringLiteral("plasmazones-settings"), QStringLiteral("--setting"), QStringLiteral("gaps")},
                     QStringLiteral("tok-anchor")),
                 Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(tokens, (QStringList{QStringLiteral("tok-plain"), QStringLiteral("tok-anchor")}));
        QVERIFY(opened.isEmpty());

        // Forwarded --help, -h, --version, and -v log warnings without acting.
        for (const QString& flag :
             {QStringLiteral("--help"), QStringLiteral("-h"), QStringLiteral("--version"), QStringLiteral("-v")}) {
            QTest::ignoreMessage(QtWarningMsg,
                                 QRegularExpression(QStringLiteral("Ignoring forwarded --help or --version request")));
            QCOMPARE(runSecondaryForward(socketPath, {QStringLiteral("plasmazones-settings"), flag},
                                         QStringLiteral("tok-meta")),
                     Facet::HostLaunchController::AcquireResult::Forwarded);
        }

        // Malformed arguments log a warning and do not navigate or raise.
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Ignoring invalid forwarded settings arguments")));
        QCOMPARE(runSecondaryForward(socketPath,
                                     {QStringLiteral("plasmazones-settings"), QStringLiteral("--unknown-option")},
                                     QStringLiteral("tok-bad")),
                 Facet::HostLaunchController::AcquireResult::Forwarded);

        // Deterministic FIFO sentinel confirms earlier bad requests ran and
        // produced neither navigation nor window activation.
        QCOMPARE(
            runSecondaryForward(socketPath, {QStringLiteral("plasmazones-settings")}, QStringLiteral("tok-after-bad")),
            Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(
            tokens,
            (QStringList{QStringLiteral("tok-plain"), QStringLiteral("tok-anchor"), QStringLiteral("tok-after-bad")}));
        QVERIFY(opened.isEmpty());
    }

    /// Activations that arrive before setNavigator() stay parked and deliver
    /// once the caller attaches a navigator.
    void hostLaunchController_deliversParkedActivationWhenNavigatorAttaches()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("parked.sock"));

        QStringList opened;
        QStringList tokens;
        Facet::HostLaunchController primary(socketPath);
        primary.setActivationHandler([&tokens](const QString& token) {
            tokens.append(token);
        });
        QCOMPARE(primary.acquireOrForward({QStringLiteral("plasmazones-settings")}),
                 Facet::HostLaunchController::AcquireResult::Primary);

        QCOMPARE(runSecondaryForward(socketPath,
                                     {QStringLiteral("plasmazones-settings"), QStringLiteral("--page"),
                                      QStringLiteral("second"), QStringLiteral("--setting"), QStringLiteral("gaps")},
                                     QStringLiteral("tok-parked")),
                 Facet::HostLaunchController::AcquireResult::Forwarded);
        QCoreApplication::processEvents();
        QVERIFY(opened.isEmpty());
        QVERIFY(tokens.isEmpty());

        primary.setNavigator([&opened](const QString& address) {
            opened.append(address);
        });
        QCOMPARE(opened, QStringList{QStringLiteral("second#gaps")});
        QCOMPARE(tokens, QStringList{QStringLiteral("tok-parked")});
    }

    /// acquireOrForward() retries when another process holds the lock without
    /// a socket. It returns Primary after the lock releases, or Failed while
    /// the holder stays unreachable.
    void hostLaunchController_retriesOnExitingPrimaryAndFailsWhenHeld()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // Exiting holder releases the lock while activate() times out.
        const QString retrySocket = dir.filePath(QStringLiteral("retry.sock"));
        const int retryFd = holdLockFile(retrySocket + QStringLiteral(".lock"));
        QVERIFY(retryFd >= 0);
        const std::unique_ptr<QThread> releaser(QThread::create([retryFd]() {
            QThread::msleep(200);
            ::close(retryFd);
        }));
        releaser->start();
        const auto joinReleaser = qScopeGuard([&releaser]() {
            releaser->wait();
        });
        Facet::HostLaunchController recovered(retrySocket);
        QCOMPARE(recovered.acquireOrForward({QStringLiteral("plasmazones-settings")}, QString(), 2000),
                 Facet::HostLaunchController::AcquireResult::Primary);

        // Unreachable holder keeps the lock past retryWaitMs.
        const QString heldSocket = dir.filePath(QStringLiteral("held.sock"));
        const int heldFd = holdLockFile(heldSocket + QStringLiteral(".lock"));
        QVERIFY(heldFd >= 0);
        const auto closeHeld = qScopeGuard([heldFd]() {
            ::close(heldFd);
        });
        Facet::HostLaunchController blocked(heldSocket);
        QCOMPARE(blocked.acquireOrForward({QStringLiteral("plasmazones-settings")}, QString(), 50),
                 Facet::HostLaunchController::AcquireResult::Failed);
    }

    /// A second claimInstance() call on the same SettingsHost keeps Primary
    /// ownership and still receives forwarded deep links.
    void claimInstance_twiceKeepsPrimaryAndReceivesDeepLink()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("host.sock"));

        TwoPages pages;
        Facet::SettingsHost host(&pages.app);
        QStringList opened;
        host.setNavigator([&opened](const QString& address) {
            opened.append(address);
        });
        QCOMPARE(host.claimInstance({QStringLiteral("plasmazones-settings")}, QString(), socketPath),
                 Facet::HostLaunchController::AcquireResult::Primary);
        QCOMPARE(host.claimInstance({QStringLiteral("plasmazones-settings")}, QString(), socketPath),
                 Facet::HostLaunchController::AcquireResult::Primary);

        QCOMPARE(
            runSecondaryForward(socketPath,
                                {QStringLiteral("plasmazones-settings"), QStringLiteral("-p"), QStringLiteral("first")},
                                QString()),
            Facet::HostLaunchController::AcquireResult::Forwarded);
        QTRY_COMPARE(opened, QStringList{QStringLiteral("first")});
    }
};

QTEST_GUILESS_MAIN(TestSettingsHost)
#include "test_settings_host.moc"
