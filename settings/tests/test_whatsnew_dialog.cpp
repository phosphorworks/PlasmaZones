// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app/shellqmli18n.h"
#include "appstate/whatsnewhistory.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorPaths/QmlRuntime.h>
#include <PhosphorRegistry/PluginCatalog.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLocale>
#include <QPoint>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <functional>
#include <memory>
#include <utility>

#include <unistd.h>

using namespace PlasmaZones;

namespace {

class ScopedEnvVar
{
public:
    ScopedEnvVar(const char* name, const QByteArray& value)
        : m_name(name)
        , m_hadPrior(qEnvironmentVariableIsSet(name))
        , m_prior(m_hadPrior ? qgetenv(name) : QByteArray())
    {
        qputenv(m_name, value);
    }

    ~ScopedEnvVar()
    {
        if (m_hadPrior) {
            qputenv(m_name, m_prior);
        } else {
            qunsetenv(m_name);
        }
    }

    ScopedEnvVar(const ScopedEnvVar&) = delete;
    ScopedEnvVar& operator=(const ScopedEnvVar&) = delete;

private:
    const char* m_name;
    bool m_hadPrior;
    QByteArray m_prior;
};

struct ScopedXdgGuard
{
    ScopedEnvVar configHome;
    ScopedEnvVar dataHome;
    ScopedEnvVar stateHome;

    explicit ScopedXdgGuard(const QTemporaryDir& dir)
        : configHome("XDG_CONFIG_HOME", dir.filePath(QStringLiteral("config")).toLocal8Bit())
        , dataHome("XDG_DATA_HOME", dir.filePath(QStringLiteral("data")).toLocal8Bit())
        , stateHome("XDG_STATE_HOME", dir.filePath(QStringLiteral("state")).toLocal8Bit())
    {
    }
};

/// Minimal failed-state release notes object for testing the failed UI banner
/// in WhatsNewDialog.qml without needing a corrupt plugin binary.
class FailedWhatsNewStub : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList releases READ releases CONSTANT)
    Q_PROPERTY(bool failed READ failed CONSTANT)
    Q_PROPERTY(bool hasUnseen READ hasUnseen CONSTANT)

public:
    explicit FailedWhatsNewStub(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    QVariantList releases() const
    {
        return {};
    }
    bool failed() const
    {
        return true;
    }
    bool hasUnseen() const
    {
        return false;
    }
    Q_INVOKABLE void prepareForOpen()
    {
    }
    Q_INVOKABLE bool openIssue(const QString&, const QString&) const
    {
        return false;
    }
};

QString stagedPlasmaZonesPluginDir()
{
    static QTemporaryDir staging(QStringLiteral(P_MODULE_STAGING_DIR "/whatsnew-plugins-XXXXXX"));
    static const QString dir = [] {
        QDir().mkpath(QStringLiteral(P_MODULE_STAGING_DIR));
        if (!staging.isValid()) {
            return QString();
        }
        const QString controlDir = staging.filePath(QStringLiteral("control"));
        if (!QDir().mkpath(controlDir)) {
            return QString();
        }
        const QString target = controlDir + QStringLiteral("/plasmazones.so");
        const QString source = QStringLiteral(P_PLASMAZONES_MODULE_PLUGIN);
        if (::link(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) != 0
            && !QFile::copy(source, target)) {
            return QString();
        }
        const QFileDevice::Permissions mode = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
            | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
        QFile::setPermissions(controlDir, mode);
        QFile::setPermissions(target, mode);
        return controlDir;
    }();
    return dir;
}

QQuickItem* findChildItem(QQuickItem* root, const std::function<bool(QQuickItem*)>& pred)
{
    if (!root) {
        return nullptr;
    }
    if (pred(root)) {
        return root;
    }
    const QList<QQuickItem*> children = root->childItems();
    for (QQuickItem* child : children) {
        if (QQuickItem* found = findChildItem(child, pred)) {
            return found;
        }
    }
    return nullptr;
}

QQuickItem* findObjectInPopup(QObject* popup, const QString& objectName)
{
    if (!popup) {
        return nullptr;
    }
    auto* content = popup->property("contentItem").value<QQuickItem*>();
    if (!content) {
        return nullptr;
    }
    return findChildItem(content, [&objectName](QQuickItem* item) {
        return item->objectName() == objectName;
    });
}

QQuickItem* findSearchField(QQuickItem* releaseNotes)
{
    return findChildItem(releaseNotes, [](QQuickItem* item) {
        return item->inherits("QQuickTextInput");
    });
}

QQuickItem* findVisibleClearButton(QQuickItem* searchField)
{
    return findChildItem(searchField, [](QQuickItem* item) {
        return item->inherits("QQuickAbstractButton") && item->isVisible();
    });
}

QString formatWarnings(const QList<QQmlError>& warnings)
{
    QStringList out;
    out.reserve(warnings.size());
    for (const QQmlError& err : warnings) {
        out.append(err.toString());
    }
    return out.join(QLatin1Char('\n'));
}

void setUpTestEngine(QQmlEngine& engine, QList<QQmlError>& qmlWarnings, QObject* whatsNew)
{
    engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&qmlWarnings](const QList<QQmlError>& warnings) {
        qmlWarnings.append(warnings);
    });

    if (auto* theme = engine.singletonInstance<QObject*>("Phosphor.Design", "Theme")) {
        theme->setProperty("scheme", QStringLiteral("system"));
        theme->setProperty("material", QStringLiteral("solid"));
    }

    auto* localizedContext = new Facet::ShellLocalizedContext(&engine);
    engine.rootContext()->setContextObject(localizedContext);
    engine.rootContext()->setContextProperty(QStringLiteral("testWhatsNew"), whatsNew);
    engine.rootContext()->setContextProperty(
        QStringLiteral("testDialogUrl"),
        QUrl::fromLocalFile(QStringLiteral(P_SOURCE_DIR "/settings/qml/dialogs/WhatsNewDialog.qml")));
}

} // namespace

class TestWhatsNewDialog : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        qputenv("PHOSPHOR_PLACEMENT_SOCKET", "/nonexistent/phosphor-placement-whatsnew-test.sock");
    }

    void loadsRendersAndHandlesKeysClicksIssuesAndBadges()
    {
        const QString pluginDir = stagedPlasmaZonesPluginDir();
        QVERIFY(!pluginDir.isEmpty());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const ScopedXdgGuard xdgGuard(dir);
        const QString stateRoot = dir.filePath(QStringLiteral("state"));
        const QString statePath = stateRoot + QStringLiteral("/phosphor-works/plasmazones/whatsnew.json");
        QVERIFY(QDir().mkpath(QFileInfo(statePath).absolutePath()));
        {
            QFile stateFile(statePath);
            QVERIFY(stateFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
            stateFile.write(R"({"lastSeenVersion":"3.6.3","lastNotifiedVersion":"3.6.3"})");
        }

        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(dir.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale::c());
        modules.start();
        QVERIFY(modules.isPrepared(QStringLiteral("plasmazones")));

        // Declare openedUrls before whatsNew so the opener lambda never outlives it.
        QList<QUrl> openedUrls;
        WhatsNew whatsNew(&modules, {}, stateRoot);
        QVERIFY(!whatsNew.failed());
        QVERIFY(whatsNew.hasUnseen());
        QVERIFY(whatsNew.isModuleUnseen(QStringLiteral("plasmazones")));
        whatsNew.setUrlOpener([&openedUrls](const QUrl& url) {
            openedUrls.append(url);
            return true;
        });

        // Declare qmlWarnings before engine so it outlives engine teardown.
        QList<QQmlError> qmlWarnings;
        QQmlEngine engine;
        setUpTestEngine(engine, qmlWarnings, &whatsNew);

        const QByteArray hostQml = QByteArrayLiteral(R"(
            import QtQuick
            import QtQuick.Controls
            import Phosphor.Design as PhosphorDesign
            ApplicationWindow {
                id: win
                width: 800
                height: 640
                visible: true

                Button {
                    id: triggerButton
                    objectName: "hostTrigger"
                    text: "What is new"
                    focus: true
                    onClicked: loader.item.open()
                }

                PhosphorDesign.Badge {
                    id: aboutUnseenBadge
                    objectName: "aboutUnseenBadge"
                    // Mirrors AboutPage.qml: read hasUnseen first so QML tracks
                    // hasUnseenChanged before calling the Q_INVOKABLE.
                    visible: testWhatsNew.hasUnseen && testWhatsNew.isModuleUnseen("plasmazones")
                    shown: visible
                }

                PhosphorDesign.Badge {
                    id: otherModuleUnseenBadge
                    objectName: "otherModuleUnseenBadge"
                    visible: testWhatsNew.hasUnseen && testWhatsNew.isModuleUnseen("other-module")
                    shown: visible
                }

                Loader {
                    id: sidebarBadgeLoader
                    objectName: "sidebarBadgeLoader"
                    property QtObject modelData: QtObject {
                        readonly property string pageId: "plasmazones:about"
                    }
                    sourceComponent: testWhatsNew.hasUnseen ? unseenAboutBadge : null
                }

                Component {
                    id: unseenAboutBadge
                    PhosphorDesign.Badge {
                        objectName: "sidebarUnseenBadge"
                        readonly property string _pageId: (parent !== null && parent.modelData !== undefined && parent.modelData !== null && parent.modelData.pageId) ? parent.modelData.pageId : ""
                        readonly property int _colon: _pageId.indexOf(":")
                        readonly property bool isAbout: _colon > 0 && _pageId.slice(_colon + 1) === "about"
                        readonly property string _moduleId: isAbout ? _pageId.slice(0, _colon) : ""
                        visible: isAbout && testWhatsNew.hasUnseen && testWhatsNew.isModuleUnseen(_moduleId)
                        shown: visible
                        implicitWidth: visible ? PhosphorDesign.Metrics.space8 : 0
                        implicitHeight: visible ? PhosphorDesign.Metrics.space8 : 0
                    }
                }

                Loader {
                    id: loader
                    objectName: "dialogLoader"
                    Component.onCompleted: setSource(testDialogUrl, {
                        "whatsNew": testWhatsNew
                    })
                }
            }
        )");

        QQmlComponent component(&engine);
        component.setData(hostQml, QUrl(QStringLiteral("qrc:/test/Host.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));

        std::unique_ptr<QObject> rootObj(component.create());
        QVERIFY(rootObj != nullptr);
        auto* window = qobject_cast<QQuickWindow*>(rootObj.get());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto* hostTrigger = findChildItem(window->contentItem(), [](QQuickItem* item) {
            return item->objectName() == QLatin1String("hostTrigger");
        });
        auto* aboutBadge = findChildItem(window->contentItem(), [](QQuickItem* item) {
            return item->objectName() == QLatin1String("aboutUnseenBadge");
        });
        auto* otherModuleBadge = findChildItem(window->contentItem(), [](QQuickItem* item) {
            return item->objectName() == QLatin1String("otherModuleUnseenBadge");
        });
        auto* sidebarLoader = rootObj->findChild<QObject*>(QStringLiteral("sidebarBadgeLoader"));
        QVERIFY(hostTrigger != nullptr);
        QVERIFY(aboutBadge != nullptr);
        QVERIFY(otherModuleBadge != nullptr);
        QVERIFY(sidebarLoader != nullptr);

        // Give hostTrigger active focus before opening so we can verify focus restoration.
        hostTrigger->forceActiveFocus();
        QTRY_VERIFY(hostTrigger->hasActiveFocus());

        // Both About badge (using hasUnseen && isModuleUnseen("plasmazones")) and
        // sidebar delegate badge start visible while unseen; unrelated modules stay hidden.
        QVERIFY(aboutBadge->isVisible());
        QVERIFY(aboutBadge->property("shown").toBool());
        QVERIFY(!otherModuleBadge->isVisible());
        auto* sidebarBadge = sidebarLoader->property("item").value<QQuickItem*>();
        QVERIFY(sidebarBadge != nullptr);
        QVERIFY(sidebarBadge->isVisible());

        auto* loader = rootObj->findChild<QObject*>(QStringLiteral("dialogLoader"));
        QVERIFY(loader != nullptr);
        QObject* dialog = loader->property("item").value<QObject*>();
        QVERIFY(dialog != nullptr);

        // Open the dialog: prepareForOpen() clears hasUnseen and hides both badges live
        // while keeping the open snapshot's unseen flags intact.
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(!whatsNew.hasUnseen());
        QVERIFY(!whatsNew.isModuleUnseen(QStringLiteral("plasmazones")));
        QVERIFY(!aboutBadge->isVisible());
        QVERIFY(!aboutBadge->property("shown").toBool());
        QVERIFY(sidebarLoader->property("item").value<QQuickItem*>() == nullptr);

        QQuickItem* card = findObjectInPopup(dialog, QStringLiteral("whatsNewCard"));
        QQuickItem* releaseNotes = findObjectInPopup(dialog, QStringLiteral("whatsNewReleaseNotes"));
        QVERIFY(card != nullptr);
        QVERIFY(releaseNotes != nullptr);
        QVERIFY(releaseNotes->property("releases").toList().size() > 3);
        QVERIFY(releaseNotes->property("releases").toList().first().toMap().value(QStringLiteral("unseen")).toBool());

        // Clicking inside DialogCard (on its title area) must NOT dismiss.
        const QPointF cardTitleScene = card->mapToScene(QPointF(card->width() * 0.5, 16.0));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, cardTitleScene.toPoint());
        QCoreApplication::processEvents();
        QVERIFY(dialog->property("visible").toBool());

        // Typing into SearchField and pressing Return/Enter must NOT close the dialog.
        QQuickItem* searchField = findSearchField(releaseNotes);
        QVERIFY(searchField != nullptr);
        searchField->forceActiveFocus();
        QTRY_VERIFY(searchField->hasActiveFocus());
        searchField->setProperty("text", QStringLiteral("163"));
        QCoreApplication::processEvents();

        QTest::keyClick(window, Qt::Key_Return);
        QCoreApplication::processEvents();
        QVERIFY(dialog->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_Enter);
        QCoreApplication::processEvents();
        QVERIFY(dialog->property("visible").toBool());

        // Pressing Return on a focused issueLink (#163) activates the issue URL
        // without closing the dialog.
        QQuickItem* issueLink = nullptr;
        QTRY_VERIFY((issueLink = findChildItem(releaseNotes,
                                               [](QQuickItem* item) {
                                                   return item->objectName() == QLatin1String("issueLink")
                                                       && item->isVisible();
                                               }))
                    != nullptr);
        issueLink->forceActiveFocus();
        QTRY_VERIFY(issueLink->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Return);
        QCoreApplication::processEvents();
        QCOMPARE(openedUrls,
                 QList<QUrl>{QUrl(QStringLiteral("https://github.com/phosphorworks/PlasmaZones/issues/163"))});
        QVERIFY(dialog->property("visible").toBool());

        // Focus SearchField's clearButton and keyboard-activate it so it hides while focused.
        // Escape must still close the dialog via FocusScope.
        QQuickItem* clearButton = findVisibleClearButton(searchField);
        QVERIFY(clearButton != nullptr);
        clearButton->forceActiveFocus();
        QTRY_VERIFY(clearButton->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(!clearButton->isVisible());
        QCOMPARE(searchField->property("text").toString(), QString());
        QVERIFY(dialog->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());

        // Focus restores back to the previously focused host control on close.
        QTRY_VERIFY(hostTrigger->hasActiveFocus());

        // Re-open, type into SearchField: first Escape clears text without closing,
        // second Escape closes.
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        searchField->forceActiveFocus();
        QTRY_VERIFY(searchField->hasActiveFocus());
        searchField->setProperty("text", QStringLiteral("3.6.2"));
        QCoreApplication::processEvents();
        QTest::keyClick(window, Qt::Key_Escape);
        QCoreApplication::processEvents();
        QCOMPARE(searchField->property("text").toString(), QString());
        QVERIFY(dialog->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());

        // Pressing Return on DialogCard closes the close-only dialog.
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(card->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!dialog->property("visible").toBool());

        // Pressing Return on the focused Close button closes the dialog.
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QQuickItem* acceptButton = findObjectInPopup(dialog, QStringLiteral("accept"));
        QVERIFY(acceptButton != nullptr);
        acceptButton->forceActiveFocus();
        QTRY_VERIFY(acceptButton->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!dialog->property("visible").toBool());

        // Clicking outside the card dismisses via Popup.CloseOnPressOutside.
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, QPoint(4, 4));
        QTRY_VERIFY(!dialog->property("visible").toBool());

        rootObj.reset();
        QCoreApplication::processEvents();
        QVERIFY2(qmlWarnings.isEmpty(), qPrintable(formatWarnings(qmlWarnings)));
    }

    void failedStateShowsBannerAndHidesReleaseList()
    {
        FailedWhatsNewStub failedStub;

        QList<QQmlError> qmlWarnings;
        QQmlEngine engine;
        setUpTestEngine(engine, qmlWarnings, &failedStub);

        const QByteArray hostQml = QByteArrayLiteral(R"(
            import QtQuick
            import QtQuick.Controls
            ApplicationWindow {
                width: 800
                height: 640
                visible: true
                Loader {
                    objectName: "dialogLoader"
                    Component.onCompleted: setSource(testDialogUrl, {
                        "whatsNew": testWhatsNew
                    })
                }
            }
        )");

        QQmlComponent component(&engine);
        component.setData(hostQml, QUrl(QStringLiteral("qrc:/test/FailedHost.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));

        std::unique_ptr<QObject> rootObj(component.create());
        QVERIFY(rootObj != nullptr);
        auto* window = qobject_cast<QQuickWindow*>(rootObj.get());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto* loader = rootObj->findChild<QObject*>(QStringLiteral("dialogLoader"));
        QVERIFY(loader != nullptr);
        QObject* dialog = loader->property("item").value<QObject*>();
        QVERIFY(dialog != nullptr);

        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());

        QQuickItem* failedBanner = findObjectInPopup(dialog, QStringLiteral("failedBanner"));
        QQuickItem* releaseList = findObjectInPopup(dialog, QStringLiteral("releaseList"));
        QQuickItem* releaseNotes = findObjectInPopup(dialog, QStringLiteral("whatsNewReleaseNotes"));
        QVERIFY(failedBanner != nullptr);
        QVERIFY(releaseList != nullptr);
        QVERIFY(releaseNotes != nullptr);
        QVERIFY(failedBanner->isVisible());
        QVERIFY(!releaseList->isVisible());
        QVERIFY(releaseNotes->height() < 200.0);

        rootObj.reset();
        QCoreApplication::processEvents();
        QVERIFY2(qmlWarnings.isEmpty(), qPrintable(formatWarnings(qmlWarnings)));
    }

    void clampsGracefullyInShortAndZeroSizedHostWindows()
    {
        const QString pluginDir = stagedPlasmaZonesPluginDir();
        QVERIFY(!pluginDir.isEmpty());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const ScopedXdgGuard xdgGuard(dir);
        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(dir.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale::c());
        modules.start();
        QVERIFY(modules.isPrepared(QStringLiteral("plasmazones")));

        WhatsNew whatsNew(&modules, {}, dir.filePath(QStringLiteral("state")));
        QVERIFY(!whatsNew.failed());

        QList<QQmlError> qmlWarnings;
        QQmlEngine engine;
        setUpTestEngine(engine, qmlWarnings, &whatsNew);

        const QByteArray hostQml = QByteArrayLiteral(R"(
            import QtQuick
            import QtQuick.Controls
            ApplicationWindow {
                width: 320
                height: 200
                visible: true
                Loader {
                    objectName: "dialogLoader"
                    Component.onCompleted: setSource(testDialogUrl, {
                        "whatsNew": testWhatsNew
                    })
                }
            }
        )");

        QQmlComponent component(&engine);
        component.setData(hostQml, QUrl(QStringLiteral("qrc:/test/ShortHost.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));

        std::unique_ptr<QObject> rootObj(component.create());
        QVERIFY(rootObj != nullptr);
        auto* window = qobject_cast<QQuickWindow*>(rootObj.get());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto* loader = rootObj->findChild<QObject*>(QStringLiteral("dialogLoader"));
        QVERIFY(loader != nullptr);
        QObject* dialog = loader->property("item").value<QObject*>();
        QVERIFY(dialog != nullptr);

        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());

        QQuickItem* card = findObjectInPopup(dialog, QStringLiteral("whatsNewCard"));
        QQuickItem* releaseNotes = findObjectInPopup(dialog, QStringLiteral("whatsNewReleaseNotes"));
        QVERIFY(card != nullptr);
        QVERIFY(releaseNotes != nullptr);

        // Short 320x200 window: dialog and card clamp cleanly with clipping enabled.
        QVERIFY(dialog->property("width").toReal() <= 320.0);
        QVERIFY(dialog->property("height").toReal() <= 200.0);
        QVERIFY(card->height() <= dialog->property("height").toReal() + 0.5);
        QVERIFY(card->clip());
        QVERIFY(releaseNotes->clip());
        QVERIFY(releaseNotes->height() >= 0.0);

        // Zero-sized 0x0 window: clamps to 0 without negative dimensions or warnings.
        window->resize(0, 0);
        QTRY_COMPARE(dialog->property("width").toReal(), 0.0);
        QCOMPARE(dialog->property("height").toReal(), 0.0);
        QCOMPARE(card->height(), 0.0);
        QCOMPARE(releaseNotes->height(), 0.0);

        rootObj.reset();
        QCoreApplication::processEvents();
        QVERIFY2(qmlWarnings.isEmpty(), qPrintable(formatWarnings(qmlWarnings)));
    }
};

int main(int argc, char* argv[])
{
    PhosphorPaths::applyQmlRuntimeFixes();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QGuiApplication app(argc, argv);
    TestWhatsNewDialog tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "test_whatsnew_dialog.moc"
