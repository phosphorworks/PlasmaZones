// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_settings_catalogs.cpp
 * @brief The `control-module-plasmazones` catalog translates the PlasmaZones
 *        control module strings, and module-only strings stay out of the main
 *        `plasmazones` catalog.
 */

#include <QTest>
#include <QTranslator>

namespace {

/// The translation of @p source in @p context by the German catalog @p name
/// of the build, or an empty string.
QString german(const QString& name, const char* source, const char* context = "plasmazones")
{
    QTranslator translator;
    if (!translator.load(QStringLiteral(P_QM_DIR "/%1_de.qm").arg(name))) {
        return QStringLiteral("<no catalog %1>").arg(name);
    }
    return translator.translate(context, source);
}

} // namespace

class TestSettingsCatalogs : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// The tab Graphics of the Compatibility page, a section of the
    /// plasmazones control module.
    void plasmazones_translatesItsSections()
    {
        QCOMPARE(german(QStringLiteral("control-module-plasmazones"), "Stop the daemon to change rendering settings."),
                 QStringLiteral("Halten Sie den Dienst an, um die Rendering-Einstellungen zu ändern."));
    }

    /// A string that belongs to the control module stays in
    /// control-module-plasmazones, not in the main plasmazones catalog.
    void plasmazones_hasNoModuleOnlyString()
    {
        QCOMPARE(german(QStringLiteral("plasmazones"), "Stop the daemon to change rendering settings."), QString());
        QCOMPARE(german(QStringLiteral("plasmazones"), "On-Screen Display"), QString());
        QCOMPARE(german(QStringLiteral("plasmazones"), "On-Screen Display", "PhosphorPlacementSettings"), QString());
    }
};

QTEST_GUILESS_MAIN(TestSettingsCatalogs)
#include "test_settings_catalogs.moc"
