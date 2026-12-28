// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_settings_catalogs.cpp
 * @brief Each part of the settings app has its catalog, and the strings of a
 *        part are translated from it.
 *
 * settings/cmake/SettingsCatalogs.cmake gives the part of each file: the placement module
 * of phosphor-engine-libs, the plasmazones module or the app shell (facet).
 * The build compiles one catalog for each part, and the settings app loads
 * them with the plasmazones catalog of the other programs. The cases load the
 * German catalogs of the build and check one string of each part in its
 * context, and that a string that only the settings app uses left the
 * plasmazones catalog.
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
    /// A card of a placement page, in the context of the placement module.
    void placement_translatesItsPages()
    {
        QCOMPARE(german(QStringLiteral("control-module-placement"), "On-Screen Display", "PhosphorPlacementSettings"),
                 QStringLiteral("Bildschirmanzeige"));
    }

    /// The Rendering section of the General page, a section of the
    /// plasmazones module.
    void plasmazones_translatesItsSections()
    {
        QCOMPARE(german(QStringLiteral("control-module-plasmazones"), "Stop the daemon to change rendering settings."),
                 QStringLiteral("Halten Sie den Dienst an, um die Rendering-Einstellungen zu ändern."));
    }

    /// The global search field of the window of the app shell.
    void facet_translatesTheShell()
    {
        QCOMPARE(german(QStringLiteral("facet"), "Search settings"), QStringLiteral("Einstellungen durchsuchen"));
    }

    /// A string that only the settings app uses is in its catalogs, not in
    /// the plasmazones catalog of the other programs.
    void plasmazones_hasNoSettingsOnlyString()
    {
        QCOMPARE(german(QStringLiteral("plasmazones"), "On-Screen Display"), QString());
        QCOMPARE(german(QStringLiteral("plasmazones"), "On-Screen Display", "PhosphorPlacementSettings"), QString());
    }
};

QTEST_GUILESS_MAIN(TestSettingsCatalogs)
#include "test_settings_catalogs.moc"
