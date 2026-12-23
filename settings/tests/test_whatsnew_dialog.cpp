// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "appstate/whatsnewhistory.h"
#include "phosphor_qml_i18n.h"

#include <PhosphorFsLoader/ReleaseNotes.h>
#include <PhosphorPaths/QmlRuntime.h>

#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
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

using namespace PlasmaZones;

namespace {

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

void setUpTestEngine(QQmlEngine& engine, QList<QQmlError>& qmlWarnings, WhatsNew& whatsNew)
{
    engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&qmlWarnings](const QList<QQmlError>& warnings) {
        qmlWarnings.append(warnings);
    });

    if (auto* theme = engine.singletonInstance<QObject*>("Phosphor.Design", "Theme")) {
        theme->setProperty("scheme", QStringLiteral("system"));
        theme->setProperty("material", QStringLiteral("solid"));
    }

    auto* localizedContext = new PhosphorLocalizedContext(&engine);
    engine.rootContext()->setContextObject(localizedContext);
    engine.rootContext()->setContextProperty(QStringLiteral("testWhatsNew"), &whatsNew);
    engine.rootContext()->setContextProperty(
        QStringLiteral("testDialogUrl"),
        QUrl::fromLocalFile(QStringLiteral(P_SOURCE_DIR "/settings/qml/dialogs/WhatsNewDialog.qml")));
}

} // namespace

class TestWhatsNewDialog : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void loadsRendersAndHandlesKeysClicksIssuesAndBadges()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString statePath = dir.filePath(QStringLiteral("whatsnew.json"));
        {
            QFile stateFile(statePath);
            QVERIFY(stateFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
            stateFile.write(R"({"lastSeenVersion":"3.6.3","lastNotifiedVersion":"3.6.3"})");
        }

        // Declare openedUrls before whatsNew so the opener lambda never outlives it.
        QList<QUrl> openedUrls;
        WhatsNew whatsNew(PhosphorFsLoader::ReleaseNotesStoreOptions{
            .stateFilePath = statePath,
            .releaseFilePath = QStringLiteral(P_SOURCE_DIR "/plasmazones/data/whatsnew.json"),
            .appVersion = QStringLiteral("3.7.0"),
        });
        QVERIFY(!whatsNew.failed());
        QVERIFY(whatsNew.hasUnseen());
        whatsNew.setUrlOpener([&openedUrls](const QUrl& url) {
            openedUrls.append(url);
            return true;
        });

        // Declare qmlWarnings before engine so it outlives engine teardown.
        QList<QQmlError> qmlWarnings;
        QQmlEngine engine;
        setUpTestEngine(engine, qmlWarnings, whatsNew);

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
                    visible: testWhatsNew.hasUnseen
                    shown: testWhatsNew.hasUnseen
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
                        readonly property bool isAbout: parent !== null && parent.modelData !== undefined && parent.modelData !== null && parent.modelData.pageId === "plasmazones:about"
                        visible: isAbout && testWhatsNew.hasUnseen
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
        auto* sidebarLoader = rootObj->findChild<QObject*>(QStringLiteral("sidebarBadgeLoader"));
        QVERIFY(hostTrigger != nullptr);
        QVERIFY(aboutBadge != nullptr);
        QVERIFY(sidebarLoader != nullptr);

        // Give hostTrigger active focus before opening so we can verify focus restoration.
        hostTrigger->forceActiveFocus();
        QTRY_VERIFY(hostTrigger->hasActiveFocus());

        // Both About badge and sidebar delegate badge start visible while unseen.
        QVERIFY(aboutBadge->isVisible());
        QVERIFY(aboutBadge->property("shown").toBool());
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
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        WhatsNew whatsNew(PhosphorFsLoader::ReleaseNotesStoreOptions{
            .stateFilePath = dir.filePath(QStringLiteral("whatsnew.json")),
            .releaseFilePath = dir.filePath(QStringLiteral("missing-whatsnew.json")),
            .appVersion = QStringLiteral("3.7.0"),
        });
        QVERIFY(whatsNew.failed());

        QList<QQmlError> qmlWarnings;
        QQmlEngine engine;
        setUpTestEngine(engine, qmlWarnings, whatsNew);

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
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        WhatsNew whatsNew(PhosphorFsLoader::ReleaseNotesStoreOptions{
            .stateFilePath = dir.filePath(QStringLiteral("whatsnew.json")),
            .releaseFilePath = QStringLiteral(P_SOURCE_DIR "/plasmazones/data/whatsnew.json"),
            .appVersion = QStringLiteral("3.7.0"),
        });
        QVERIFY(!whatsNew.failed());

        QList<QQmlError> qmlWarnings;
        QQmlEngine engine;
        setUpTestEngine(engine, qmlWarnings, whatsNew);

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
