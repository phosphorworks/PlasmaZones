// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QGuiApplication>
#include "common/engineruntimenamespace.h"
#include <QQmlComponent>
#include <QCoreApplication>
#include <QQmlEngine>
#include <QTest>

#include <QtPlugin>

Q_IMPORT_PLUGIN(org_phosphor_zonerenderingPlugin)
Q_IMPORT_PLUGIN(Phosphor_ComponentsPlugin)
Q_IMPORT_PLUGIN(Phosphor_DesignPlugin)

/**
 * @brief Every type in Phosphor.Components, and ZoneShaderRenderer from
 *        org.phosphor.zonerendering, must instantiate through PlasmaZones' own
 *        static plugin links.
 *
 * "X is not a type" at runtime hides the nested cause (a bad property in the
 * file, a broken singleton it references, a missing dependent import). This
 * pins component CREATION for each public type of the two modules, so a
 * load regression fails here with the real nested error message instead of
 * silently breaking every settings page / popup that consumes the type.
 *
 * One slot steps outside those modules: it instantiates SurfaceDecoration
 * from org.phosphor.surface through the same STATIC plugin link the daemon and
 * the settings app use, so a dropped PhosphorSurfaceQuickQmlplugin link fails
 * here rather than as "SurfaceDecoration is not a type" on the first OSD show.
 */
class TestSharedModuleLoad : public QObject
{
    Q_OBJECT

private:
    QQmlEngine m_engine;

    void loadType(const QString& name, const QString& extraProps = QString())
    {
        QQmlComponent comp(&m_engine);
        comp.setData(
            QStringLiteral("import QtQuick\nimport org.phosphor.zonerendering\nimport Phosphor.Components\n%1 { %2 }\n")
                .arg(name, extraProps)
                .toUtf8(),
            QUrl(QStringLiteral("inline://%1.qml").arg(name)));
        // Module types with singleton/animation dependencies compile
        // ASYNCHRONOUSLY — creation before Ready returns null with no error.
        // Spin the event loop until the loader settles.
        QTRY_VERIFY_WITH_TIMEOUT(comp.status() != QQmlComponent::Loading, 5000);
        if (comp.status() != QQmlComponent::Ready) {
            qWarning() << name << "status:" << comp.status() << "errors:" << comp.errorString();
        }
        QVERIFY2(!comp.isError(), qPrintable(name));
        std::unique_ptr<QObject> obj(comp.create());
        if (!obj) {
            // Creation-time errors (broken bindings to missing context,
            // failed sub-component instantiation) only surface on the
            // component AFTER create() — print them so the canary names
            // the real nested cause instead of a bare null.
            qWarning() << name << "creation errors:" << comp.errorString();
        }
        QVERIFY2(obj != nullptr, qPrintable(name));
    }

private Q_SLOTS:
    void initTestCase()
    {
        // The apps resolve dynamic QML modules (org.phosphor.animation) via
        // their deployed import path; the test binary lives in build/bin, so
        // ../qml is the build tree's QML module root.
        m_engine.addImportPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../qml"));
    }
    void loadsLayoutCard()
    {
        loadType(QStringLiteral("LayoutCard"), QStringLiteral("previewWidth: 160; previewHeight: 90"));
    }
    void loadsZonePreview()
    {
        loadType(QStringLiteral("ZonePreview"), QStringLiteral("zones: []"));
    }
    void loadsPopupFrame()
    {
        loadType(QStringLiteral("PopupFrame"));
    }
    void loadsCategoryBadge()
    {
        loadType(QStringLiteral("CategoryBadge"));
    }
    void loadsAspectRatioBadge()
    {
        loadType(QStringLiteral("AspectRatioBadge"));
    }
    void loadsCapabilityBadgeRow()
    {
        loadType(QStringLiteral("CapabilityBadgeRow"));
    }
    void loadsShaderErrorBanner()
    {
        loadType(QStringLiteral("ShaderErrorBanner"));
    }
    void loadsShaderPreviewPlaceholder()
    {
        loadType(QStringLiteral("ShaderPreviewPlaceholder"));
    }
    void loadsStripEmptyState()
    {
        loadType(QStringLiteral("StripEmptyState"), QStringLiteral("caption: \"no windows\""));
    }
    void loadsAxisChevron()
    {
        // Every property is required, so an omission here fails creation
        // rather than silently defaulting.
        loadType(QStringLiteral("AxisChevron"),
                 QStringLiteral("direction: 0; arm: 6; thickness: 1.4; strokeColor: \"white\""));
    }
    void loadsParameterEditor()
    {
        loadType(QStringLiteral("ParameterEditor"), QStringLiteral("parameters: []; currentValues: ({})"));
    }
    void loadsShaderParamsEditor()
    {
        loadType(QStringLiteral("ShaderParamsEditor"), QStringLiteral("parameters: []; currentValues: ({})"));
    }
    void loadsParameterRow()
    {
        loadType(QStringLiteral("ParameterRow"), QStringLiteral("paramData: ({}); currentValues: ({})"));
    }
    void loadsParameterSection()
    {
        loadType(QStringLiteral("ParameterSection"), QStringLiteral("title: \"section\""));
    }
    void loadsCategoryMenuButton()
    {
        loadType(QStringLiteral("CategoryMenuButton"), QStringLiteral("items: []"));
    }
    void loadsZoneShaderRenderer()
    {
        // config is nullable by design (safeConfig falls back to {}).
        loadType(QStringLiteral("ZoneShaderRenderer"), QStringLiteral("config: null"));
    }
    void loadsDecorationPreviewCard()
    {
        loadType(QStringLiteral("DecorationPreviewCard"));
    }
    void loadsSurfaceDecorationThroughPluginLink()
    {
        QQmlComponent comp(&m_engine);
        comp.setData(QByteArrayLiteral("import QtQuick\nimport org.phosphor.surface\n"
                                       "SurfaceDecoration { decorationChain: []; decorationOuterPadding: 0 }\n"),
                     QUrl(QStringLiteral("inline://SurfaceDecorationPluginLink.qml")));
        QTRY_VERIFY_WITH_TIMEOUT(comp.status() != QQmlComponent::Loading, 5000);
        if (comp.status() != QQmlComponent::Ready) {
            qWarning() << "SurfaceDecoration status:" << comp.status() << "errors:" << comp.errorString();
        }
        QVERIFY2(!comp.isError(), qPrintable(comp.errorString()));
        std::unique_ptr<QObject> obj(comp.create());
        if (!obj) {
            qWarning() << "SurfaceDecoration creation errors:" << comp.errorString();
        }
        QVERIFY(obj != nullptr);
        QVERIFY(obj->inherits("QQuickItem"));
        QVERIFY(obj->property("decorationChain").isValid());
    }
    void singletonResolves()
    {
        QQmlComponent comp(&m_engine);
        comp.setData(QByteArrayLiteral("import QtQuick\nimport Phosphor.Components\n"
                                       "Item { property color c: ZoneColorDefaults.previewActiveZoneColor }\n"),
                     QUrl(QStringLiteral("inline://singleton.qml")));
        QTRY_VERIFY_WITH_TIMEOUT(comp.status() != QQmlComponent::Loading, 5000);
        if (comp.status() != QQmlComponent::Ready) {
            qWarning() << "singleton status:" << comp.status() << "errors:" << comp.errorString();
        }
        QVERIFY(!comp.isError());
        std::unique_ptr<QObject> obj(comp.create());
        QVERIFY(obj != nullptr);
        QVERIFY(obj->property("c").isValid());
    }
};

QTEST_MAIN(TestSharedModuleLoad)
#include "test_shared_module_load.moc"
