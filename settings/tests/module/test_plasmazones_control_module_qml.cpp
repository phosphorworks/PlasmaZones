// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// End-to-end offscreen verification for all 6 ported QML files of the
// `plasmazones.so` control module (Phosphor.Design + Phosphor.Settings +
// Phosphor.Style, zero Kirigami, zero QtQuick.Controls, zero
// PhosphorMotionAnimation, zero %n plural forms):
//   * Static source import purity across all 6 QML files
//   * Zero-warning loading of all 6 QML files over real module controllers and
//     domains under QTest::failOnWarning (including Binding loop)
//   * DaemonHeaderControl: running/stopped dot Theme.success/Theme.danger,
//     start toggle, stop confirmation T.Popup + DialogCard on root._overlay,
//     Cancel/Escape + focus restore, Return safe default + single-submit guard,
//     and holdHistoryInput/releaseHistoryInput balance
//   * RenderingSection: GPU combo binding, selection, daemonRunning refusal
//     revert, availableGpus model-refresh re-sync, notice visibility, and
//     search anchor `plasmazones:gpuDevice`
//   * KWinConsentSection: sectionShown contract and consent() banner action
//   * KWinDesktopShortcutsSection: rebindKWinShortcuts switch toggle + refusal
//   * FocusedModeSection: focusedMode combo binding, selection, refusal revert,
//     and search anchor `plasmazones:animationFocusedMode`
//   * AboutPage: version, license, credits, all 5 external links, invalid URL
//     toast guard, What's New row + unseen badge + showWhatsNew()
//   * Offscreen software renders (`PHASE57_PZ_SHOT_DIR`) for dark and light
//     themes (`about-dark.png`, `about-light.png`, `sections-dark.png`,
//     `sections-light.png`)

#include "PlasmaZonesModuleHarness.h"

#include <PhosphorControl/PageController.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/StagingDomain.h>

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImage>
#include <QMetaObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <memory>
#include <utility>

using PlasmaZones::TestHelpers::PlasmaZonesModuleHarness;

namespace {

bool imageHasVisualVariance(const QImage& image)
{
    if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
        return false;
    }
    const QImage rgba = image.convertToFormat(QImage::Format_ARGB32);
    const QRgb first = rgba.pixel(0, 0);
    int distinct = 0;
    const int stepX = qMax(1, rgba.width() / 64);
    const int stepY = qMax(1, rgba.height() / 64);
    for (int y = 0; y < rgba.height(); y += stepY) {
        for (int x = 0; x < rgba.width(); x += stepX) {
            if (rgba.pixel(x, y) != first) {
                ++distinct;
                if (distinct >= 12) {
                    return true;
                }
            }
        }
    }
    return false;
}

QQuickItem* findVisualChild(QQuickItem* node, const QString& objectName)
{
    if (node == nullptr) {
        return nullptr;
    }
    if (node->objectName() == objectName) {
        return node;
    }
    for (QQuickItem* child : node->childItems()) {
        if (QQuickItem* found = findVisualChild(child, objectName)) {
            return found;
        }
    }
    return nullptr;
}

QObject* findObjectByName(QObject* root, const QString& objectName)
{
    if (root == nullptr) {
        return nullptr;
    }
    if (root->objectName() == objectName) {
        return root;
    }
    if (auto* found = root->findChild<QObject*>(objectName)) {
        return found;
    }
    if (auto* item = qobject_cast<QQuickItem*>(root)) {
        return findVisualChild(item, objectName);
    }
    return nullptr;
}

QUrl moduleQmlUrl(const QString& fileName)
{
    return QUrl(QStringLiteral("qrc:/qt/qml/org/plasmazones/controlmodule/qml/") + fileName);
}

QString readQmlSource(const QString& fileName)
{
    QFile file(QStringLiteral(P_SOURCE_DIR "/settings/modules/plasmazones/qml/") + fileName);
    if (!file.open(QIODevice::ReadOnly)) {
        return QString();
    }
    return QString::fromUtf8(file.readAll());
}

} // namespace

class MockDaemonController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running WRITE setRunning NOTIFY runningChanged)
    Q_PROPERTY(bool busy READ busy WRITE setBusy NOTIFY busyChanged)
    Q_PROPERTY(bool workspacesAvailable READ workspacesAvailable WRITE setWorkspacesAvailable NOTIFY
                   workspacesAvailableChanged)

public:
    explicit MockDaemonController(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    bool running() const
    {
        return m_running;
    }

    void setRunning(bool value)
    {
        if (m_running == value) {
            return;
        }
        m_running = value;
        Q_EMIT runningChanged();
    }

    bool busy() const
    {
        return m_busy;
    }

    void setBusy(bool value)
    {
        if (m_busy == value) {
            return;
        }
        m_busy = value;
        Q_EMIT busyChanged();
    }

    bool workspacesAvailable() const
    {
        return m_workspacesAvailable;
    }

    void setWorkspacesAvailable(bool value)
    {
        if (m_workspacesAvailable == value) {
            return;
        }
        m_workspacesAvailable = value;
        Q_EMIT workspacesAvailableChanged();
    }

    Q_INVOKABLE void setEnabled(bool enabled)
    {
        m_setEnabledCalls.append(enabled);
    }

    QList<bool> setEnabledCalls() const
    {
        return m_setEnabledCalls;
    }

Q_SIGNALS:
    void runningChanged();
    void busyChanged();
    void workspacesAvailableChanged();

private:
    bool m_running = false;
    bool m_busy = false;
    bool m_workspacesAvailable = true;
    QList<bool> m_setEnabledCalls;
};

class MockRenderingDomain : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY valuesChanged)
    Q_PROPERTY(QVariantList availableGpus READ availableGpus NOTIFY availableGpusChanged)
    Q_PROPERTY(bool daemonRunning READ daemonRunning WRITE setDaemonRunning NOTIFY daemonRunningChanged)
    Q_PROPERTY(QString startupGpuDevice READ startupGpuDevice WRITE setStartupGpuDevice NOTIFY startupGpuDeviceChanged)

public:
    explicit MockRenderingDomain(QObject* parent = nullptr)
        : QObject(parent)
    {
        m_values.insert(QStringLiteral("gpuDevice"), QStringLiteral("auto"));
        m_availableGpus = {
            QVariantMap{{QStringLiteral("text"), QStringLiteral("Automatic")},
                        {QStringLiteral("value"), QStringLiteral("auto")}},
            QVariantMap{{QStringLiteral("text"), QStringLiteral("AMD Radeon RX 9070 XT")},
                        {QStringLiteral("value"), QStringLiteral("1002:7550")}},
            QVariantMap{{QStringLiteral("text"), QStringLiteral("Intel Arc Graphics")},
                        {QStringLiteral("value"), QStringLiteral("8086:7d55")}},
        };
    }

    QVariantMap values() const
    {
        return m_values;
    }

    QVariantList availableGpus() const
    {
        return m_availableGpus;
    }

    void setAvailableGpus(const QVariantList& gpus)
    {
        m_availableGpus = gpus;
        Q_EMIT availableGpusChanged();
    }

    bool daemonRunning() const
    {
        return m_daemonRunning;
    }

    void setDaemonRunning(bool running)
    {
        if (m_daemonRunning == running) {
            return;
        }
        m_daemonRunning = running;
        Q_EMIT daemonRunningChanged();
    }

    QString startupGpuDevice() const
    {
        return m_startupGpuDevice;
    }

    void setStartupGpuDevice(const QString& device)
    {
        if (m_startupGpuDevice == device) {
            return;
        }
        m_startupGpuDevice = device;
        Q_EMIT startupGpuDeviceChanged();
    }

    void setRefuseChanges(bool refuse)
    {
        m_refuseChanges = refuse;
    }

    Q_INVOKABLE void setValue(const QString& name, const QVariant& value)
    {
        if (m_refuseChanges || m_daemonRunning) {
            return;
        }
        m_values.insert(name, value);
        Q_EMIT valuesChanged();
    }

Q_SIGNALS:
    void valuesChanged();
    void availableGpusChanged();
    void daemonRunningChanged();
    void startupGpuDeviceChanged();

private:
    QVariantMap m_values;
    QVariantList m_availableGpus;
    bool m_daemonRunning = false;
    QString m_startupGpuDevice = QStringLiteral("auto");
    bool m_refuseChanges = false;
};

class MockKWinConsentDomain : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool shown READ shown WRITE setShown NOTIFY shownChanged)

public:
    explicit MockKWinConsentDomain(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    bool shown() const
    {
        return m_shown;
    }

    void setShown(bool value)
    {
        if (m_shown == value) {
            return;
        }
        m_shown = value;
        Q_EMIT shownChanged();
    }

    Q_INVOKABLE void consent()
    {
        ++m_consentCalls;
        setShown(false);
    }

    int consentCalls() const
    {
        return m_consentCalls;
    }

Q_SIGNALS:
    void shownChanged();

private:
    bool m_shown = true;
    int m_consentCalls = 0;
};

class MockRebindDomain : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY valuesChanged)

public:
    explicit MockRebindDomain(QObject* parent = nullptr)
        : QObject(parent)
    {
        m_values.insert(QStringLiteral("rebindKWinShortcuts"), true);
    }

    QVariantMap values() const
    {
        return m_values;
    }

    void setRefuseChanges(bool refuse)
    {
        m_refuseChanges = refuse;
    }

    Q_INVOKABLE void setValue(const QString& name, const QVariant& value)
    {
        if (m_refuseChanges) {
            return;
        }
        m_values.insert(name, value);
        Q_EMIT valuesChanged();
    }

Q_SIGNALS:
    void valuesChanged();

private:
    QVariantMap m_values;
    bool m_refuseChanges = false;
};

class MockFocusedModeDomain : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY valuesChanged)
    Q_PROPERTY(QVariantList options READ options CONSTANT)

public:
    explicit MockFocusedModeDomain(QObject* parent = nullptr)
        : QObject(parent)
    {
        m_values.insert(QStringLiteral("focusedMode"), QStringLiteral("always"));
        m_options = {
            QVariantMap{{QStringLiteral("text"), QStringLiteral("Every focus change")},
                        {QStringLiteral("value"), QStringLiteral("always")}},
            QVariantMap{{QStringLiteral("text"), QStringLiteral("When raised over another window")},
                        {QStringLiteral("value"), QStringLiteral("covered")}},
            QVariantMap{{QStringLiteral("text"), QStringLiteral("Only uncovered part")},
                        {QStringLiteral("value"), QStringLiteral("revealed")}},
        };
    }

    QVariantMap values() const
    {
        return m_values;
    }

    QVariantList options() const
    {
        return m_options;
    }

    void setRefuseChanges(bool refuse)
    {
        m_refuseChanges = refuse;
    }

    Q_INVOKABLE void setValue(const QString& name, const QVariant& value)
    {
        if (m_refuseChanges) {
            return;
        }
        m_values.insert(name, value);
        Q_EMIT valuesChanged();
    }

Q_SIGNALS:
    void valuesChanged();

private:
    QVariantMap m_values;
    QVariantList m_options;
    bool m_refuseChanges = false;
};

class MockWhatsNew : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool hasUnseen READ hasUnseen WRITE setHasUnseen NOTIFY unseenChanged)

public:
    explicit MockWhatsNew(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    bool hasUnseen() const
    {
        return m_hasUnseen;
    }

    void setHasUnseen(bool value)
    {
        if (m_hasUnseen == value) {
            return;
        }
        m_hasUnseen = value;
        Q_EMIT unseenChanged();
    }

    Q_INVOKABLE bool isModuleUnseen(const QString& id) const
    {
        return m_hasUnseen && id == QLatin1String("plasmazones");
    }

Q_SIGNALS:
    void unseenChanged();

private:
    bool m_hasUnseen = true;
};

class TestPlasmaZonesControlModuleQml : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// The sidebar draws the symbols of Phosphor.Design only. A name that it does not know leaves an
    /// empty space in front of the page.
    void moduleMetadata_iconsAreInPhosphorDesign()
    {
        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));
        QObject* icons = engine.singletonInstance<QObject*>("Phosphor.Design", "Icons");
        QVERIFY(icons != nullptr);
        QFile file(QStringLiteral(P_SOURCE_DIR "/settings/modules/plasmazones/plasmazones-module.json"));
        QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.errorString()));
        const QJsonObject metadata = QJsonDocument::fromJson(file.readAll()).object();
        QJsonArray entries = metadata.value(QLatin1String("Pages")).toArray();
        QVERIFY(!entries.isEmpty());
        entries.append(metadata);
        for (const QString& list : {QStringLiteral("Categories"), QStringLiteral("Extensions")}) {
            const QJsonArray optional = metadata.value(list).toArray();
            for (const QJsonValue& entry : optional) {
                if (entry.toObject().contains(QLatin1String("Icon"))) {
                    entries.append(entry);
                }
            }
        }
        QStringList unknown;
        for (const QJsonValue& entry : std::as_const(entries)) {
            const QString icon = entry.toObject().value(QLatin1String("Icon")).toString();
            bool isKnown = false;
            QVERIFY(QMetaObject::invokeMethod(icons, "has", Q_RETURN_ARG(bool, isKnown), Q_ARG(QString, icon)));
            if (!isKnown) {
                unknown.append(entry.toObject().value(QLatin1String("Id")).toString() + QLatin1String(": ") + icon);
            }
        }
        QCOMPARE(unknown, QStringList());
    }

    void initTestCase()
    {
        QQuickStyle::setStyle(QStringLiteral("Phosphor.Style"));
    }

    void init()
    {
        QTest::failOnWarning(
            QRegularExpression(QStringLiteral("(\\.(qml|js)|<Unknown File>):\\d+|should be coerced|Binding loop")));
    }

    /// All 6 QML files of `plasmazones.so` must have zero Kirigami, zero
    /// QtQuick.Controls, zero PhosphorMotionAnimation, and zero %n plurals.
    void qmlSources_haveZeroKirigamiZeroControlsZeroMotionAndZeroPercentN()
    {
        const QStringList files{
            QStringLiteral("AboutPage.qml"),
            QStringLiteral("DaemonHeaderControl.qml"),
            QStringLiteral("FocusedModeSection.qml"),
            QStringLiteral("KWinConsentSection.qml"),
            QStringLiteral("KWinDesktopShortcutsSection.qml"),
            QStringLiteral("RenderingSection.qml"),
        };
        const QRegularExpression controlsRe(QStringLiteral(R"(\bimport\s+QtQuick\.Controls\b)"));
        const QRegularExpression percentNRe(QStringLiteral(R"(\b(qsTr|i18n|i18nc|i18np|i18ncp)\s*\([^)]*%n)"));

        for (const QString& file : files) {
            const QString src = readQmlSource(file);
            QVERIFY2(!src.isEmpty(), qPrintable(file));
            QVERIFY2(!src.contains(QLatin1String("org.kde.kirigami")), qPrintable(file));
            QVERIFY2(!src.contains(QLatin1String("Kirigami.")), qPrintable(file));
            QVERIFY2(!controlsRe.match(src).hasMatch(), qPrintable(file));
            QVERIFY2(!src.contains(QLatin1String("PhosphorMotionAnimation")), qPrintable(file));
            QVERIFY2(!src.contains(QLatin1String("org.phosphor.animation")), qPrintable(file));
            QVERIFY2(!percentNRe.match(src).hasMatch(), qPrintable(file));
        }
    }

    /// All 6 QML files load cleanly over the real controllers and domains of
    /// the built `plasmazones.so` plugin with zero QML warnings.
    void allSixQmlFiles_loadOverRealModuleObjectsWithZeroWarnings()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));

        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));

        const auto loadAndVerify = [&](const QUrl& url, const QVariantMap& props) {
            QQmlComponent winComp(&engine);
            winComp.setData(QByteArrayLiteral(R"(
                import QtQuick
                import Phosphor.Design
                import Phosphor.Style as Style
                Style.ApplicationWindow {
                    width: 680
                    height: 480
                    visible: true
                    color: Theme.surface
                }
            )"),
                            QUrl(QStringLiteral("qrc:/test/RealLoadHost.qml")));
            QVERIFY2(winComp.isReady(), qPrintable(winComp.errorString()));
            std::unique_ptr<QObject> winObj(winComp.create());
            auto* window = qobject_cast<QQuickWindow*>(winObj.get());
            QVERIFY2(window != nullptr, qPrintable(url.toString()));
            QVERIFY2(QTest::qWaitForWindowExposed(window), qPrintable(url.toString()));

            QQmlComponent comp(&engine, url);
            QVERIFY2(comp.isReady(), qPrintable(url.toString() + QStringLiteral(": ") + comp.errorString()));
            std::unique_ptr<QObject> obj(comp.createWithInitialProperties(props));
            QVERIFY2(obj != nullptr, qPrintable(url.toString() + QStringLiteral(": ") + comp.errorString()));
            auto* item = qobject_cast<QQuickItem*>(obj.get());
            QVERIFY2(item != nullptr, qPrintable(url.toString()));
            item->setParentItem(window->contentItem());
            item->setWidth(640.0);
            QTRY_VERIFY2(item->implicitHeight() > 0.0, qPrintable(url.toString()));
        };

        // AboutPage
        const QString aboutPageId = QStringLiteral("plasmazones:about");
        QObject* aboutController = harness.app.registry()->controller(aboutPageId);
        QVERIFY(aboutController != nullptr);
        loadAndVerify(harness.app.registry()->entry(aboutPageId).qmlSource,
                      {{QStringLiteral("controller"), QVariant::fromValue(aboutController)},
                       {QStringLiteral("settingsApp"), QVariant::fromValue<QObject*>(&harness.app)}});
        if (QTest::currentTestFailed()) {
            return;
        }

        // DaemonHeaderControl
        const auto controls = harness.host->headerControls(QStringLiteral("plasmazones"));
        QCOMPARE(controls.size(), 1);
        loadAndVerify(controls.constFirst().qmlSource,
                      {{QStringLiteral("headerObject"), QVariant::fromValue<QObject*>(controls.constFirst().object)},
                       {QStringLiteral("settingsApp"), QVariant::fromValue<QObject*>(&harness.app)}});
        if (QTest::currentTestFailed()) {
            return;
        }

        // All 4 extension sections
        const auto extensions = harness.host->moduleExtensions(QStringLiteral("plasmazones"));
        QCOMPARE(extensions.size(), 4);
        for (const auto& ext : extensions) {
            QVERIFY(ext.qmlSource.isValid());
            QVERIFY(ext.domain != nullptr);
            loadAndVerify(ext.qmlSource, {{QStringLiteral("domain"), QVariant::fromValue<QObject*>(ext.domain)}});
            if (QTest::currentTestFailed()) {
                return;
            }
        }
    }

    /// DaemonHeaderControl: running/stopped dot color, toggle start, stop
    /// confirmation popup open/cancel/accept, Return safe default, single-submit
    /// guard, holdHistoryInput balance, and focus restoration.
    void daemonHeaderControl_toggleDialogFocusAndSingleSubmit()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));

        MockDaemonController daemon;
        daemon.setRunning(false);

        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));

        QQmlComponent hostComp(&engine);
        const QByteArray hostQml = QByteArrayLiteral(R"(
            import QtQuick
            import Phosphor.Design
            import Phosphor.Style as Style
            Style.ApplicationWindow {
                id: win
                required property QtObject daemon
                required property url controlSource
                property int holdCount: 0
                property int releaseCount: 0
                property color themeSuccess: Theme.success
                property color themeDanger: Theme.danger
                property alias headerItem: loader.item

                function holdHistoryInput(owner) { holdCount += 1; }
                function releaseHistoryInput(owner) { releaseCount += 1; }

                width: 640
                height: 400
                visible: true
                color: Theme.surface

                Component.onCompleted: {
                    Motion.reduced = true;
                    Theme.followDesktop = false;
                    Theme.scheme = "dark";
                }

                Loader {
                    id: loader
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: Metrics.space16
                    Component.onCompleted: {
                        setSource(win.controlSource, {
                            "headerObject": win.daemon
                        });
                    }
                }
            }
        )");
        hostComp.setData(hostQml, QUrl(QStringLiteral("qrc:/test/DaemonHeaderHost.qml")));
        QVERIFY2(hostComp.isReady(), qPrintable(hostComp.errorString()));

        std::unique_ptr<QObject> winObj(hostComp.createWithInitialProperties(
            {{QStringLiteral("daemon"), QVariant::fromValue<QObject*>(&daemon)},
             {QStringLiteral("controlSource"), moduleQmlUrl(QStringLiteral("DaemonHeaderControl.qml"))}}));
        QVERIFY2(winObj != nullptr, qPrintable(hostComp.errorString()));

        auto* window = qobject_cast<QQuickWindow*>(winObj.get());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QQuickItem* headerItem = nullptr;
        QTRY_VERIFY((headerItem = winObj->property("headerItem").value<QQuickItem*>()) != nullptr);

        auto* dot = findVisualChild(headerItem, QStringLiteral("daemonStatusDot"));
        auto* label = findVisualChild(headerItem, QStringLiteral("daemonStatusLabel"));
        auto* toggle = findVisualChild(headerItem, QStringLiteral("daemonToggleSwitch"));
        QObject* popup = findObjectByName(headerItem, QStringLiteral("daemonStopConfirmPopup"));
        QVERIFY(dot != nullptr);
        QVERIFY(label != nullptr);
        QVERIFY(toggle != nullptr);
        QVERIFY(popup != nullptr);

        const QColor themeSuccess = winObj->property("themeSuccess").value<QColor>();
        const QColor themeDanger = winObj->property("themeDanger").value<QColor>();

        // Initially stopped: danger dot, "Stopped", unchecked switch.
        QCOMPARE(dot->property("color").value<QColor>(), themeDanger);
        QCOMPARE(label->property("text").toString(), QStringLiteral("Stopped"));
        QCOMPARE(toggle->property("checked").toBool(), false);

        // Toggling on while stopped calls setEnabled(true) immediately without
        // opening the confirmation popup and keeps switch synced to daemon.
        toggle->setProperty("checked", true);
        QVERIFY(QMetaObject::invokeMethod(toggle, "toggled"));
        QCOMPARE(daemon.setEnabledCalls(), QList<bool>{true});
        QCOMPARE(popup->property("opened").toBool(), false);
        QCOMPARE(toggle->property("checked").toBool(), false);

        // Simulate daemon becoming running: success dot, "Running", checked switch.
        daemon.setRunning(true);
        QCOMPARE(dot->property("color").value<QColor>(), themeSuccess);
        QCOMPARE(label->property("text").toString(), QStringLiteral("Running"));
        QCOMPARE(toggle->property("checked").toBool(), true);

        // Toggling off while running opens the confirmation popup, holds history
        // input, and keeps the switch visually checked while waiting.
        toggle->setProperty("checked", false);
        QVERIFY(QMetaObject::invokeMethod(toggle, "toggled"));
        QTRY_COMPARE(popup->property("opened").toBool(), true);
        QCOMPARE(toggle->property("checked").toBool(), true);
        QCOMPARE(daemon.setEnabledCalls(), QList<bool>{true});
        QCOMPARE(winObj->property("holdCount").toInt(), 1);
        QCOMPARE(winObj->property("releaseCount").toInt(), 0);

        // Pressing Return on the dialog card triggers the safe default (Cancel),
        // closes the popup, does NOT call setEnabled(false), releases history
        // input, and restores focus to the toggle switch.
        auto* card = qobject_cast<QQuickItem*>(popup->property("contentItem").value<QObject*>());
        QVERIFY(card != nullptr);
        QTRY_VERIFY(card->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(popup->property("opened").toBool(), false);
        QCOMPARE(daemon.setEnabledCalls(), QList<bool>{true});
        QCOMPARE(winObj->property("releaseCount").toInt(), 1);
        QTRY_VERIFY(toggle->hasActiveFocus());

        // Reopen and accept (twice in a row to verify single-submit guard).
        toggle->setProperty("checked", false);
        QVERIFY(QMetaObject::invokeMethod(toggle, "toggled"));
        QTRY_COMPARE(popup->property("opened").toBool(), true);
        QCOMPARE(winObj->property("holdCount").toInt(), 2);

        QVERIFY(QMetaObject::invokeMethod(card, "accepted"));
        QVERIFY(QMetaObject::invokeMethod(card, "accepted"));
        QTRY_COMPARE(popup->property("opened").toBool(), false);
        QCOMPARE(daemon.setEnabledCalls(), (QList<bool>{true, false}));
        QCOMPARE(winObj->property("releaseCount").toInt(), 2);
        QTRY_VERIFY(toggle->hasActiveFocus());
    }

    /// RenderingSection: GPU combo binding, selection, daemonRunning refusal
    /// revert, availableGpus model refresh re-sync, notice visibility, and
    /// search anchor registration.
    void renderingSection_comboBindingModelRefreshAndAnchor()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));

        MockRenderingDomain domain;
        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));

        QQmlComponent hostComp(&engine);
        const QByteArray hostQml = QByteArrayLiteral(R"(
            import QtQuick
            import Phosphor.Design
            import Phosphor.Settings
            import Phosphor.Style as Style
            Style.ApplicationWindow {
                id: win
                required property QtObject domain
                required property url sectionSource
                property alias scrollerItem: scroller
                property alias sectionItem: loader.item

                width: 720
                height: 400
                visible: true
                color: Theme.surface

                Component.onCompleted: {
                    Motion.reduced = true;
                    Theme.followDesktop = false;
                    Theme.scheme = "dark";
                }

                SettingsFlickable {
                    id: scroller
                    anchors.fill: parent
                    contentWidth: width
                    naturalContentHeight: loader.implicitHeight + 2 * Metrics.pageMargin

                    Loader {
                        id: loader
                        x: scroller.centeredContentX
                        y: Metrics.space8
                        width: scroller.centeredContentWidth
                        Component.onCompleted: {
                            setSource(win.sectionSource, {
                                "domain": win.domain
                            });
                        }
                    }
                }
            }
        )");
        hostComp.setData(hostQml, QUrl(QStringLiteral("qrc:/test/RenderingSectionHost.qml")));
        QVERIFY2(hostComp.isReady(), qPrintable(hostComp.errorString()));

        std::unique_ptr<QObject> winObj(hostComp.createWithInitialProperties(
            {{QStringLiteral("domain"), QVariant::fromValue<QObject*>(&domain)},
             {QStringLiteral("sectionSource"), moduleQmlUrl(QStringLiteral("RenderingSection.qml"))}}));
        QVERIFY2(winObj != nullptr, qPrintable(hostComp.errorString()));

        auto* window = qobject_cast<QQuickWindow*>(winObj.get());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QQuickItem* section = nullptr;
        QTRY_VERIFY((section = winObj->property("sectionItem").value<QQuickItem*>()) != nullptr);
        auto* scroller = winObj->property("scrollerItem").value<QQuickItem*>();
        QVERIFY(scroller != nullptr);

        // Search anchor `plasmazones:gpuDevice` registers on SettingsFlickable.
        QTRY_VERIFY(scroller->property("_searchAnchors").toMap().contains(QStringLiteral("plasmazones:gpuDevice")));

        auto* combo = findVisualChild(section, QStringLiteral("gpuDeviceCombo"));
        auto* notice = findVisualChild(section, QStringLiteral("renderingNotice"));
        QVERIFY(combo != nullptr);
        QVERIFY(notice != nullptr);

        QCOMPARE(combo->property("count").toInt(), 3);
        QCOMPARE(combo->property("currentIndex").toInt(), 0);
        QCOMPARE(combo->isEnabled(), true);
        QCOMPARE(notice->isVisible(), false);

        // Wider popup right-aligns to the combo and stays within the 720 px window.
        QObject* popup = combo->property("popup").value<QObject*>();
        QVERIFY(popup != nullptr);
        QVERIFY(QMetaObject::invokeMethod(popup, "open"));
        QTRY_COMPARE(popup->property("opened").toBool(), true);
        auto* popupBg = popup->property("background").value<QQuickItem*>();
        QVERIFY(popupBg != nullptr);
        QVERIFY2(popupBg->width() >= 320.0,
                 qPrintable(QStringLiteral("Expected popup width >= 320, got %1").arg(popupBg->width())));
        const qreal popupLeft = popupBg->mapToScene(QPointF(0.0, 0.0)).x();
        const qreal popupRight = popupBg->mapToScene(QPointF(popupBg->width(), 0.0)).x();
        const qreal comboRight = combo->mapToScene(QPointF(combo->width(), 0.0)).x();
        QVERIFY2(popupLeft >= 0.0, qPrintable(QStringLiteral("Popup overflows left edge: %1").arg(popupLeft)));
        QVERIFY2(
            popupRight <= window->width(),
            qPrintable(QStringLiteral("Popup overflows right edge: %1 > %2").arg(popupRight).arg(window->width())));
        QVERIFY2(qAbs(popupRight - comboRight) <= 1.0,
                 qPrintable(QStringLiteral("Popup right edge %1 does not match combo right edge %2")
                                .arg(popupRight)
                                .arg(comboRight)));
        QVERIFY(QMetaObject::invokeMethod(popup, "close"));
        QTRY_COMPARE(popup->property("opened").toBool(), false);

        // Pick index 1 (AMD Radeon RX 9070 XT) -> updates domain and shows restart notice.
        combo->setProperty("currentIndex", 1);
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 1)));
        QCOMPARE(domain.values().value(QStringLiteral("gpuDevice")).toString(), QStringLiteral("1002:7550"));
        QCOMPARE(combo->property("currentIndex").toInt(), 1);
        QCOMPARE(notice->isVisible(), true);
        QVERIFY(notice->property("text").toString().contains(QLatin1String("next time the daemon starts")));

        // Model refresh inserting a row before 1002:7550 re-syncs currentIndex.
        domain.setAvailableGpus({
            QVariantMap{{QStringLiteral("text"), QStringLiteral("Automatic")},
                        {QStringLiteral("value"), QStringLiteral("auto")}},
            QVariantMap{{QStringLiteral("text"), QStringLiteral("NVIDIA RTX 4090")},
                        {QStringLiteral("value"), QStringLiteral("10de:2684")}},
            QVariantMap{{QStringLiteral("text"), QStringLiteral("AMD Radeon RX 9070 XT")},
                        {QStringLiteral("value"), QStringLiteral("1002:7550")}},
            QVariantMap{{QStringLiteral("text"), QStringLiteral("Intel Arc Graphics")},
                        {QStringLiteral("value"), QStringLiteral("8086:7d55")}},
        });
        QTRY_COMPARE(combo->property("count").toInt(), 4);
        QTRY_COMPARE(combo->property("currentIndex").toInt(), 2);

        // While daemonRunning is true, combo is disabled, notice changes, and
        // an activation attempt reverts to the stored GPU.
        domain.setDaemonRunning(true);
        QCOMPARE(combo->isEnabled(), false);
        QVERIFY(notice->property("text").toString().contains(QLatin1String("Stop the daemon")));
        combo->setProperty("currentIndex", 0);
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 0)));
        QCOMPARE(domain.values().value(QStringLiteral("gpuDevice")).toString(), QStringLiteral("1002:7550"));
        QCOMPARE(combo->property("currentIndex").toInt(), 2);
    }

    /// KWinConsentSection, KWinDesktopShortcutsSection, and FocusedModeSection
    /// interactive contracts and search anchor registration.
    void kwinConsentShortcutsAndFocusedModeSections_interactiveContracts()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));

        MockKWinConsentDomain consentDomain;
        MockRebindDomain rebindDomain;
        MockFocusedModeDomain focusedDomain;

        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));

        QQmlComponent hostComp(&engine);
        const QByteArray hostQml = QByteArrayLiteral(R"(
            import QtQuick
            import Phosphor.Design
            import Phosphor.Settings
            import Phosphor.Style as Style
            Style.ApplicationWindow {
                id: win
                required property QtObject consentDomain
                required property QtObject rebindDomain
                required property QtObject focusedDomain
                required property url consentUrl
                required property url rebindUrl
                required property url focusedUrl
                property alias scrollerItem: scroller
                property alias consentItem: consentLoader.item
                property alias rebindItem: rebindLoader.item
                property alias focusedItem: focusedLoader.item

                width: 760
                height: 680
                visible: true
                color: Theme.surface

                Component.onCompleted: {
                    Motion.reduced = true;
                    Theme.followDesktop = false;
                    Theme.scheme = "dark";
                }

                SettingsFlickable {
                    id: scroller
                    anchors.fill: parent
                    contentWidth: width
                    naturalContentHeight: col.implicitHeight + 2 * Metrics.pageMargin

                    Column {
                        id: col
                        x: scroller.centeredContentX
                        y: Metrics.space8
                        width: scroller.centeredContentWidth
                        spacing: Metrics.gapSection

                        Loader {
                            id: consentLoader
                            width: parent.width
                            Component.onCompleted: setSource(win.consentUrl, { "domain": win.consentDomain })
                        }
                        Loader {
                            id: rebindLoader
                            width: parent.width
                            Component.onCompleted: setSource(win.rebindUrl, { "domain": win.rebindDomain })
                        }
                        Loader {
                            id: focusedLoader
                            width: parent.width
                            Component.onCompleted: setSource(win.focusedUrl, { "domain": win.focusedDomain })
                        }
                    }
                }
            }
        )");
        hostComp.setData(hostQml, QUrl(QStringLiteral("qrc:/test/SectionsInteractiveHost.qml")));
        QVERIFY2(hostComp.isReady(), qPrintable(hostComp.errorString()));

        std::unique_ptr<QObject> winObj(hostComp.createWithInitialProperties(
            {{QStringLiteral("consentDomain"), QVariant::fromValue<QObject*>(&consentDomain)},
             {QStringLiteral("rebindDomain"), QVariant::fromValue<QObject*>(&rebindDomain)},
             {QStringLiteral("focusedDomain"), QVariant::fromValue<QObject*>(&focusedDomain)},
             {QStringLiteral("consentUrl"), moduleQmlUrl(QStringLiteral("KWinConsentSection.qml"))},
             {QStringLiteral("rebindUrl"), moduleQmlUrl(QStringLiteral("KWinDesktopShortcutsSection.qml"))},
             {QStringLiteral("focusedUrl"), moduleQmlUrl(QStringLiteral("FocusedModeSection.qml"))}}));
        QVERIFY2(winObj != nullptr, qPrintable(hostComp.errorString()));

        auto* window = qobject_cast<QQuickWindow*>(winObj.get());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QQuickItem* consentItem = nullptr;
        QQuickItem* rebindItem = nullptr;
        QQuickItem* focusedItem = nullptr;
        QTRY_VERIFY((consentItem = winObj->property("consentItem").value<QQuickItem*>()) != nullptr);
        QTRY_VERIFY((rebindItem = winObj->property("rebindItem").value<QQuickItem*>()) != nullptr);
        QTRY_VERIFY((focusedItem = winObj->property("focusedItem").value<QQuickItem*>()) != nullptr);

        // KWinConsentSection: sectionShown follows domain.shown, button invokes consent().
        QCOMPARE(consentItem->property("sectionShown").toBool(), true);
        auto* consentBtn = findVisualChild(consentItem, QStringLiteral("kwinConsentButton"));
        QVERIFY(consentBtn != nullptr);
        QVERIFY(QMetaObject::invokeMethod(consentBtn, "clicked"));
        QCOMPARE(consentDomain.consentCalls(), 1);
        QCOMPARE(consentItem->property("sectionShown").toBool(), false);

        // KWinDesktopShortcutsSection: switch binds to domain, toggles, and
        // reverts when domain refuses change.
        auto* rebindSwitch = findVisualChild(rebindItem, QStringLiteral("rebindKWinShortcutsSwitch"));
        QVERIFY(rebindSwitch != nullptr);
        QCOMPARE(rebindSwitch->property("checked").toBool(), true);
        rebindSwitch->setProperty("checked", false);
        QVERIFY(QMetaObject::invokeMethod(rebindSwitch, "toggled"));
        QCOMPARE(rebindDomain.values().value(QStringLiteral("rebindKWinShortcuts")).toBool(), false);
        QCOMPARE(rebindSwitch->property("checked").toBool(), false);

        rebindDomain.setRefuseChanges(true);
        rebindSwitch->setProperty("checked", true);
        QVERIFY(QMetaObject::invokeMethod(rebindSwitch, "toggled"));
        QCOMPARE(rebindDomain.values().value(QStringLiteral("rebindKWinShortcuts")).toBool(), false);
        QCOMPARE(rebindSwitch->property("checked").toBool(), false);

        // FocusedModeSection: search anchor registered, combo selects option and
        // reverts when domain refuses change.
        auto* scroller = winObj->property("scrollerItem").value<QQuickItem*>();
        QVERIFY(scroller != nullptr);
        QTRY_VERIFY(
            scroller->property("_searchAnchors").toMap().contains(QStringLiteral("plasmazones:animationFocusedMode")));

        auto* focusedCombo = findVisualChild(focusedItem, QStringLiteral("focusedModeCombo"));
        QVERIFY(focusedCombo != nullptr);
        QCOMPARE(focusedCombo->property("count").toInt(), 3);
        QCOMPARE(focusedCombo->property("currentIndex").toInt(), 0);

        // Wider focusedMode popup right-aligns and stays within the window bounds.
        QObject* focusedPopup = focusedCombo->property("popup").value<QObject*>();
        QVERIFY(focusedPopup != nullptr);
        QVERIFY(QMetaObject::invokeMethod(focusedPopup, "open"));
        QTRY_COMPARE(focusedPopup->property("opened").toBool(), true);
        auto* focusedPopupBg = focusedPopup->property("background").value<QQuickItem*>();
        QVERIFY(focusedPopupBg != nullptr);
        QVERIFY2(focusedPopupBg->width() >= 300.0,
                 qPrintable(QStringLiteral("Expected popup width >= 300, got %1").arg(focusedPopupBg->width())));
        const qreal focusedPopupLeft = focusedPopupBg->mapToScene(QPointF(0.0, 0.0)).x();
        const qreal focusedPopupRight = focusedPopupBg->mapToScene(QPointF(focusedPopupBg->width(), 0.0)).x();
        QVERIFY2(focusedPopupLeft >= 0.0,
                 qPrintable(QStringLiteral("Focused popup overflows left edge: %1").arg(focusedPopupLeft)));
        QVERIFY2(focusedPopupRight <= window->width(),
                 qPrintable(QStringLiteral("Focused popup overflows right edge: %1 > %2")
                                .arg(focusedPopupRight)
                                .arg(window->width())));
        QVERIFY(QMetaObject::invokeMethod(focusedPopup, "close"));
        QTRY_COMPARE(focusedPopup->property("opened").toBool(), false);

        focusedCombo->setProperty("currentIndex", 2);
        QVERIFY(QMetaObject::invokeMethod(focusedCombo, "activated", Q_ARG(int, 2)));
        QCOMPARE(focusedDomain.values().value(QStringLiteral("focusedMode")).toString(), QStringLiteral("revealed"));
        QCOMPARE(focusedCombo->property("currentIndex").toInt(), 2);

        focusedDomain.setRefuseChanges(true);
        focusedCombo->setProperty("currentIndex", 1);
        QVERIFY(QMetaObject::invokeMethod(focusedCombo, "activated", Q_ARG(int, 1)));
        QCOMPARE(focusedDomain.values().value(QStringLiteral("focusedMode")).toString(), QStringLiteral("revealed"));
        QCOMPARE(focusedCombo->property("currentIndex").toInt(), 2);
    }

    /// AboutPage: version, license, Kirigami-free credits, all 5 external links
    /// via linkActivated, What's New unseen badge + button, and non-http(s) guard.
    void aboutPage_linksVersionCreditsAndWhatsNew()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));

        const QString aboutPageId = QStringLiteral("plasmazones:about");
        QObject* aboutController = harness.app.registry()->controller(aboutPageId);
        QVERIFY(aboutController != nullptr);
        const QString expectedVersion = aboutController->property("version").toString();
        QVERIFY(!expectedVersion.isEmpty());

        MockWhatsNew whatsNew;
        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));

        QQmlComponent hostComp(&engine);
        const QByteArray hostQml = QByteArrayLiteral(R"(
            import QtQuick
            import Phosphor.Design
            import Phosphor.Style as Style
            Style.ApplicationWindow {
                id: win
                required property QtObject pageController
                required property QtObject settingsApp
                required property QtObject whatsNew
                required property url pageSource
                property int whatsNewCalls: 0
                property string lastToast: ""
                property alias pageItem: loader.item

                function showWhatsNew() { whatsNewCalls += 1; }
                function showToast(msg) { lastToast = msg; }

                width: 760
                height: 920
                visible: true
                color: Theme.surface

                Component.onCompleted: {
                    Motion.reduced = true;
                    Theme.followDesktop = false;
                    Theme.scheme = "dark";
                }

                Loader {
                    id: loader
                    anchors.fill: parent
                    anchors.margins: Metrics.space24
                    Component.onCompleted: {
                        setSource(win.pageSource, {
                            "controller": win.pageController,
                            "settingsApp": win.settingsApp,
                            "openLinksExternally": false
                        });
                    }
                }
            }
        )");
        hostComp.setData(hostQml, QUrl(QStringLiteral("qrc:/test/AboutPageHost.qml")));
        QVERIFY2(hostComp.isReady(), qPrintable(hostComp.errorString()));

        std::unique_ptr<QObject> winObj(hostComp.createWithInitialProperties(
            {{QStringLiteral("pageController"), QVariant::fromValue(aboutController)},
             {QStringLiteral("settingsApp"), QVariant::fromValue<QObject*>(&harness.app)},
             {QStringLiteral("whatsNew"), QVariant::fromValue<QObject*>(&whatsNew)},
             {QStringLiteral("pageSource"), harness.app.registry()->entry(aboutPageId).qmlSource}}));
        QVERIFY2(winObj != nullptr, qPrintable(hostComp.errorString()));

        auto* window = qobject_cast<QQuickWindow*>(winObj.get());
        QVERIFY(window != nullptr);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QQuickItem* page = nullptr;
        QTRY_VERIFY((page = winObj->property("pageItem").value<QQuickItem*>()) != nullptr);

        QCOMPARE(page->property("appVersion").toString(), QStringLiteral("Version ") + expectedVersion);
        QCOMPARE(page->property("license").toString(), QStringLiteral("GPL-3.0-or-later"));

        auto* creditsStack = findVisualChild(page, QStringLiteral("creditsStack"));
        QVERIFY(creditsStack != nullptr);
        QVERIFY(!creditsStack->property("text").toString().contains(QLatin1String("Kirigami")));

        // Verify all 5 external link buttons emit linkActivated with exact URLs.
        QSignalSpy linkSpy(page, SIGNAL(linkActivated(QString, QString)));
        QVERIFY(linkSpy.isValid());

        const QList<QPair<QString, QString>> expectedLinks{
            {QStringLiteral("linkRowGithubButton"), QStringLiteral("https://github.com/phosphorworks/PlasmaZones")},
            {QStringLiteral("linkRowIssuesButton"),
             QStringLiteral("https://github.com/phosphorworks/PlasmaZones/issues/new")},
            {QStringLiteral("linkRowDiscordButton"), QStringLiteral("https://discord.gg/9CQzAptdJ5")},
            {QStringLiteral("linkRowDocsButton"), QStringLiteral("https://phosphor-works.org/plasmazones/")},
            {QStringLiteral("linkRowReleasesButton"),
             QStringLiteral("https://github.com/phosphorworks/PlasmaZones/releases")},
        };
        for (const auto& [btnName, url] : expectedLinks) {
            auto* btn = findVisualChild(page, btnName);
            QVERIFY2(btn != nullptr, qPrintable(btnName));
            QVERIFY2(QMetaObject::invokeMethod(btn, "clicked"), qPrintable(btnName));
        }
        QCOMPARE(linkSpy.count(), expectedLinks.size());
        for (int i = 0; i < expectedLinks.size(); ++i) {
            QCOMPARE(linkSpy.at(i).at(1).toString(), expectedLinks.at(i).second);
        }

        // Non-http(s) URL is refused and reports a toast.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("refusing to open non-http\\(s\\) URL")));
        QVERIFY(QMetaObject::invokeMethod(page, "_openSafeLink", Q_ARG(QString, QStringLiteral("bad")),
                                          Q_ARG(QString, QStringLiteral("file:///etc/passwd"))));
        QCOMPARE(linkSpy.count(), expectedLinks.size());
        QCOMPARE(winObj->property("lastToast").toString(), QStringLiteral("Cannot open this link"));

        // What's New row, unseen badge, and showWhatsNew().
        auto* badge = findVisualChild(page, QStringLiteral("whatsNewUnseenBadge"));
        auto* whatsNewBtn = findVisualChild(page, QStringLiteral("whatsNewButton"));
        QVERIFY(badge != nullptr);
        QVERIFY(whatsNewBtn != nullptr);
        QCOMPARE(badge->isVisible(), true);
        QVERIFY(QMetaObject::invokeMethod(whatsNewBtn, "clicked"));
        QCOMPARE(winObj->property("whatsNewCalls").toInt(), 1);

        whatsNew.setHasUnseen(false);
        QCOMPARE(badge->isVisible(), false);
    }

    /// Offscreen software renders for dark and light themes:
    ///   - about-dark.png, about-light.png
    ///   - sections-dark.png, sections-light.png
    void offscreenSoftwareRender_aboutAndSectionsDarkAndLight()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));

        const QString aboutPageId = QStringLiteral("plasmazones:about");
        QObject* aboutController = harness.app.registry()->controller(aboutPageId);
        QVERIFY(aboutController != nullptr);

        MockWhatsNew whatsNew;
        MockDaemonController daemon;
        daemon.setRunning(true);
        MockRenderingDomain renderingDomain;
        renderingDomain.setValue(QStringLiteral("gpuDevice"), QStringLiteral("1002:7550"));
        MockKWinConsentDomain consentDomain;
        consentDomain.setShown(true);
        MockRebindDomain rebindDomain;
        MockFocusedModeDomain focusedDomain;
        focusedDomain.setValue(QStringLiteral("focusedMode"), QStringLiteral("covered"));

        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));

        const QString shotDir = qEnvironmentVariable("PHASE57_PZ_SHOT_DIR");
        if (!shotDir.isEmpty()) {
            QDir().mkpath(shotDir);
        }

        const auto renderAbout = [&](bool dark, const QString& fileName) {
            QQmlComponent comp(&engine);
            const QByteArray qml = QByteArrayLiteral(R"(
                import QtQuick
                import Phosphor.Design
                import Phosphor.Style as Style
                Style.ApplicationWindow {
                    id: win
                    required property bool darkMode
                    required property QtObject pageController
                    required property QtObject settingsApp
                    required property QtObject whatsNew
                    required property url pageSource
                    property alias pageItem: loader.item

                    function showWhatsNew() {}
                    function showToast(msg) {}

                    width: 720
                    height: 980
                    visible: true
                    color: Theme.surface

                    Component.onCompleted: {
                        Motion.reduced = true;
                        Theme.followDesktop = false;
                        Theme.scheme = darkMode ? "dark" : "light";
                    }

                    Loader {
                        id: loader
                        x: Math.round((parent.width - width) / 2)
                        y: Metrics.space24
                        width: Math.min(parent.width - 2 * Metrics.pageMargin, Metrics.pageWidth)
                        height: parent.height - 2 * Metrics.space24
                        Component.onCompleted: {
                            setSource(win.pageSource, {
                                "controller": win.pageController,
                                "settingsApp": win.settingsApp,
                                "openLinksExternally": false
                            });
                        }
                    }
                }
            )");
            comp.setData(qml, QUrl(QStringLiteral("qrc:/test/AboutShotHost.qml")));
            QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));

            std::unique_ptr<QObject> winObj(comp.createWithInitialProperties(
                {{QStringLiteral("darkMode"), dark},
                 {QStringLiteral("pageController"), QVariant::fromValue(aboutController)},
                 {QStringLiteral("settingsApp"), QVariant::fromValue<QObject*>(&harness.app)},
                 {QStringLiteral("whatsNew"), QVariant::fromValue<QObject*>(&whatsNew)},
                 {QStringLiteral("pageSource"), harness.app.registry()->entry(aboutPageId).qmlSource}}));
            QVERIFY2(winObj != nullptr, qPrintable(fileName));

            auto* window = qobject_cast<QQuickWindow*>(winObj.get());
            QVERIFY2(window != nullptr, qPrintable(fileName));
            QVERIFY2(QTest::qWaitForWindowExposed(window), qPrintable(fileName));
            QTRY_VERIFY2(winObj->property("pageItem").value<QQuickItem*>() != nullptr, qPrintable(fileName));
            QCoreApplication::processEvents();

            const QImage img = window->grabWindow();
            QVERIFY2(!img.isNull(), qPrintable(fileName));
            QVERIFY2(imageHasVisualVariance(img), qPrintable(QStringLiteral("Blank render: ") + fileName));
            if (!shotDir.isEmpty()) {
                const QString outPath = shotDir + QLatin1Char('/') + fileName;
                QVERIFY2(img.save(outPath), qPrintable(outPath));
            }
        };

        const auto renderSections = [&](bool dark, const QString& fileName) {
            QQmlComponent comp(&engine);
            const QByteArray qml = QByteArrayLiteral(R"(
                import QtQuick
                import Phosphor.Design
                import Phosphor.Style as Style
                Style.ApplicationWindow {
                    id: win
                    required property bool darkMode
                    required property QtObject daemon
                    required property QtObject renderingDomain
                    required property QtObject consentDomain
                    required property QtObject rebindDomain
                    required property QtObject focusedDomain
                    required property url daemonUrl
                    required property url renderingUrl
                    required property url consentUrl
                    required property url rebindUrl
                    required property url focusedUrl
                    property bool allReady: daemonLoader.status === Loader.Ready
                        && consentLoader.status === Loader.Ready
                        && renderingLoader.status === Loader.Ready
                        && rebindLoader.status === Loader.Ready
                        && focusedLoader.status === Loader.Ready

                    width: 720
                    height: 820
                    visible: true
                    color: Theme.surface

                    Component.onCompleted: {
                        Motion.reduced = true;
                        Theme.followDesktop = false;
                        Theme.scheme = darkMode ? "dark" : "light";
                    }

                    Rectangle {
                        id: headerBar
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: headerRow.implicitHeight + 2 * Metrics.space12
                        color: Theme.sidebar

                        Item {
                            id: headerRow
                            x: Math.round((parent.width - width) / 2)
                            y: Metrics.space12
                            width: Math.min(parent.width - 2 * Metrics.pageMargin, Metrics.pageWidth)
                            implicitHeight: Math.max(headerTitle.implicitHeight, daemonLoader.implicitHeight)

                            Text {
                                id: headerTitle
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                                text: "PlasmaZones"
                                textFormat: Text.PlainText
                                color: Theme.text
                                font.family: Metrics.fontUi
                                font.pixelSize: Metrics.textHeading
                                font.weight: Metrics.weightStrong
                            }

                            Loader {
                                id: daemonLoader
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                Component.onCompleted: setSource(win.daemonUrl, { "headerObject": win.daemon })
                            }
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: Metrics.lineWidth
                            color: Theme.line
                        }
                    }

                    Column {
                        x: Math.round((parent.width - width) / 2)
                        y: headerBar.height + Metrics.space24
                        width: Math.min(parent.width - 2 * Metrics.pageMargin, Metrics.pageWidth)
                        spacing: Metrics.gapSection

                        Loader {
                            id: consentLoader
                            width: parent.width
                            Component.onCompleted: setSource(win.consentUrl, { "domain": win.consentDomain })
                        }

                        Loader {
                            id: renderingLoader
                            width: parent.width
                            Component.onCompleted: setSource(win.renderingUrl, { "domain": win.renderingDomain })
                        }

                        Loader {
                            id: rebindLoader
                            width: parent.width
                            Component.onCompleted: setSource(win.rebindUrl, { "domain": win.rebindDomain })
                        }

                        Loader {
                            id: focusedLoader
                            width: parent.width
                            Component.onCompleted: setSource(win.focusedUrl, { "domain": win.focusedDomain })
                        }
                    }
                }
            )");
            comp.setData(qml, QUrl(QStringLiteral("qrc:/test/SectionsShotHost.qml")));
            QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));

            std::unique_ptr<QObject> winObj(comp.createWithInitialProperties(
                {{QStringLiteral("darkMode"), dark},
                 {QStringLiteral("daemon"), QVariant::fromValue<QObject*>(&daemon)},
                 {QStringLiteral("renderingDomain"), QVariant::fromValue<QObject*>(&renderingDomain)},
                 {QStringLiteral("consentDomain"), QVariant::fromValue<QObject*>(&consentDomain)},
                 {QStringLiteral("rebindDomain"), QVariant::fromValue<QObject*>(&rebindDomain)},
                 {QStringLiteral("focusedDomain"), QVariant::fromValue<QObject*>(&focusedDomain)},
                 {QStringLiteral("daemonUrl"), moduleQmlUrl(QStringLiteral("DaemonHeaderControl.qml"))},
                 {QStringLiteral("renderingUrl"), moduleQmlUrl(QStringLiteral("RenderingSection.qml"))},
                 {QStringLiteral("consentUrl"), moduleQmlUrl(QStringLiteral("KWinConsentSection.qml"))},
                 {QStringLiteral("rebindUrl"), moduleQmlUrl(QStringLiteral("KWinDesktopShortcutsSection.qml"))},
                 {QStringLiteral("focusedUrl"), moduleQmlUrl(QStringLiteral("FocusedModeSection.qml"))}}));
            QVERIFY2(winObj != nullptr, qPrintable(fileName));

            auto* window = qobject_cast<QQuickWindow*>(winObj.get());
            QVERIFY2(window != nullptr, qPrintable(fileName));
            QVERIFY2(QTest::qWaitForWindowExposed(window), qPrintable(fileName));
            QTRY_VERIFY2(winObj->property("allReady").toBool(), qPrintable(fileName));
            QCoreApplication::processEvents();

            const QImage img = window->grabWindow();
            QVERIFY2(!img.isNull(), qPrintable(fileName));
            QVERIFY2(imageHasVisualVariance(img), qPrintable(QStringLiteral("Blank render: ") + fileName));
            if (!shotDir.isEmpty()) {
                const QString outPath = shotDir + QLatin1Char('/') + fileName;
                QVERIFY2(img.save(outPath), qPrintable(outPath));
            }
        };

        renderAbout(true, QStringLiteral("about-dark.png"));
        if (QTest::currentTestFailed()) {
            return;
        }
        renderAbout(false, QStringLiteral("about-light.png"));
        if (QTest::currentTestFailed()) {
            return;
        }
        renderSections(true, QStringLiteral("sections-dark.png"));
        if (QTest::currentTestFailed()) {
            return;
        }
        renderSections(false, QStringLiteral("sections-light.png"));
    }

    void theFocusedAnimationIsOnThePageTransitions_data()
    {
        QTest::addColumn<bool>("dark");
        QTest::newRow("dark") << true;
        QTest::newRow("light") << false;
    }

    /// The real page Transitions of placement shows the section of this module
    /// in the card of the Focused event, and a search result opens it there.
    /// PHASE57_PZ_SHOT_DIR gets a picture of each tab of Transitions and Motion.
    void theFocusedAnimationIsOnThePageTransitions()
    {
        QFETCH(bool, dark);
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));
        const QString shotDir = qEnvironmentVariable("PHASE57_PZ_SHOT_DIR");

        const auto openPage = [&](const QString& pageId) {
            QQmlComponent component(&engine);
            component.setData(R"(
                import QtQuick
                import Phosphor.Design
                import Phosphor.Style as Style
                Style.ApplicationWindow {
                    id: win
                    required property bool darkMode
                    required property QtObject pageController
                    required property QtObject settingsApp
                    required property url pageSource
                    property alias pageItem: loader.item

                    width: 1040
                    height: 900
                    visible: true
                    color: Theme.surface

                    Component.onCompleted: {
                        Motion.reduced = true;
                        Theme.followDesktop = false;
                        Theme.scheme = darkMode ? "dark" : "light";
                    }

                    Loader {
                        id: loader
                        anchors.fill: parent
                        Component.onCompleted: setSource(win.pageSource, {
                            "controller": win.pageController,
                            "settingsApp": win.settingsApp
                        })
                    }
                }
            )",
                              QUrl(QStringLiteral("qrc:/test/AnimationsPageHost.qml")));
            std::unique_ptr<QObject> window(component.createWithInitialProperties(
                {{QStringLiteral("darkMode"), dark},
                 {QStringLiteral("pageController"),
                  QVariant::fromValue<QObject*>(harness.app.registry()->controller(pageId))},
                 {QStringLiteral("settingsApp"), QVariant::fromValue<QObject*>(&harness.app)},
                 {QStringLiteral("pageSource"), harness.app.registry()->entry(pageId).qmlSource}}));
            if (!window) {
                qWarning().noquote() << component.errorString();
            }
            return window;
        };
        const auto shoot = [&](QObject* window, const QString& name) {
            auto* const quickWindow = qobject_cast<QQuickWindow*>(window);
            QTest::qWait(80);
            QImage image = quickWindow->grabWindow();
            QVERIFY2(imageHasVisualVariance(image), qPrintable(name));
            if (!shotDir.isEmpty()) {
                // The cards load one after the other, and the preview of a curve runs. Wait until nothing moves.
                for (int same = 0, step = 0; same < 20 && step < 200; ++step) {
                    QTest::qWait(50);
                    const QImage next = quickWindow->grabWindow();
                    same = next == image ? same + 1 : 0;
                    image = next;
                }
                QVERIFY(QDir().mkpath(shotDir));
                const QString path =
                    QStringLiteral("%1/%2-%3.png").arg(shotDir, name, QLatin1String(dark ? "dark" : "light"));
                QVERIFY2(image.save(path), qPrintable(path));
            }
        };

        const QList<std::pair<QString, QStringList>> pages{
            {QStringLiteral("animations-transitions"),
             {QStringLiteral("windows"), QStringLiteral("osds"), QStringLiteral("overlays"),
              QStringLiteral("workspaces"), QStringLiteral("shell")}},
            {QStringLiteral("animations-motion"),
             {QStringLiteral("windows"), QStringLiteral("dragging"), QStringLiteral("scrolling"),
              QStringLiteral("side-panels"), QStringLiteral("controls"), QStringLiteral("layout-editor")}},
        };
        for (const auto& [name, tabs] : pages) {
            const std::unique_ptr<QObject> window = openPage(QStringLiteral("placement:") + name);
            QVERIFY2(window != nullptr, qPrintable(name));
            QVERIFY(QTest::qWaitForWindowExposed(qobject_cast<QQuickWindow*>(window.get())));
            QQuickItem* page = nullptr;
            QTRY_VERIFY2((page = window->property("pageItem").value<QQuickItem*>()) != nullptr, qPrintable(name));
            for (const QString& tab : tabs) {
                bool selected = false;
                QVERIFY(
                    QMetaObject::invokeMethod(page, "selectTab", Q_RETURN_ARG(bool, selected), Q_ARG(QString, tab)));
                QVERIFY2(selected, qPrintable(tab));
                shoot(window.get(), name + QLatin1Char('-') + tab);
                if (QTest::currentTestFailed()) {
                    return;
                }
            }
            if (name != QLatin1String("animations-transitions")) {
                continue;
            }
            // The last tab shows. The address of the section opens its tab.
            const QString anchor = QStringLiteral("plasmazones:animationFocusedMode");
            QTRY_VERIFY(page->property("_searchAnchors").toMap().contains(anchor));
            QVERIFY(QMetaObject::invokeMethod(page, "revealAnchor", Q_ARG(QVariant, QVariant(anchor))));
            QQuickItem* card = nullptr;
            QTRY_VERIFY((card = findVisualChild(page, QStringLiteral("animationEventCard_window.appearance.focus")))
                        != nullptr);
            QQuickItem* section = nullptr;
            QTRY_VERIFY((section = findVisualChild(card, QStringLiteral("focusedModeSection"))) != nullptr);
            QTRY_VERIFY(section->isVisible() && section->height() > 0);
            // The row has the same two ends as the other rows of the card.
            const QQuickItem* row = findVisualChild(section, QStringLiteral("rowAnimationFocusedMode"));
            const QQuickItem* group = findVisualChild(card, QStringLiteral("eventCardGroup"));
            QVERIFY(row && group);
            const QQuickItem* rows = group->childItems().constFirst();
            QTRY_COMPARE(row->mapRectToItem(rows, row->boundingRect()).left(), 0.0);
            QTRY_COMPARE(row->width(), rows->width());
            shoot(window.get(), name + QStringLiteral("-focused"));
            if (QTest::currentTestFailed()) {
                return;
            }
        }
    }
};

QTEST_MAIN(TestPlasmaZonesControlModuleQml)
#include "test_plasmazones_control_module_qml.moc"
