// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The first start without a config.json under phosphor-works moves 3.x's
// config directory and user data trees into the new places once, and the old
// places are gone afterwards.

#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/ConfigKeys.h>
#include "config/configmigration.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTest>

using namespace PlasmaZones;

namespace {

bool writeFile(const QString& path, const QByteArray& content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

class TestAdoptPreviousLocations : public QObject
{
    Q_OBJECT

private:
    QString m_configRoot;
    QString m_dataRoot;
    // 3.x's directory of the app under each root: "/<app>".
    QString m_oldDir;

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        m_oldDir = QLatin1Char('/') + PhosphorPaths::appDirectoryName();
        m_configRoot = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        m_dataRoot = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    }

    void init()
    {
        QDir(m_configRoot + m_oldDir).removeRecursively();
        QDir(m_configRoot + QStringLiteral("/phosphor-works")).removeRecursively();
        QDir(m_dataRoot + m_oldDir).removeRecursively();
        QDir(m_dataRoot + QStringLiteral("/phosphor-works")).removeRecursively();
        ConfigMigration::resetMigrationGuardForTesting();
    }

    void movesTheOldConfigAndDataOnce()
    {
        const QByteArray config =
            QByteArrayLiteral("{\"_version\": ") + QByteArray::number(ConfigSchemaVersion) + QByteArrayLiteral("}");
        QVERIFY(writeFile(m_configRoot + m_oldDir + QStringLiteral("/config.json"), config));
        // A file the migration does not interpret: what moves is the whole directory.
        QVERIFY(writeFile(m_configRoot + m_oldDir + QStringLiteral("/notes.txt"), QByteArrayLiteral("kept")));
        QVERIFY(
            writeFile(m_dataRoot + m_oldDir + QStringLiteral("/layouts/mine.json"), QByteArrayLiteral("{\"id\":1}")));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QVERIFY(QFileInfo::exists(ConfigDefaults::configFilePath()));
        QCOMPARE(ConfigDefaults::configFilePath(),
                 m_configRoot + QStringLiteral("/phosphor-works") + m_oldDir + QStringLiteral("/config.json"));
        QCOMPARE(readFile(PhosphorPaths::appConfigDir() + QStringLiteral("/notes.txt")), QByteArrayLiteral("kept"));
        const QString movedLayout =
            m_dataRoot + QLatin1Char('/') + ConfigKeys::layoutsSubdir() + QStringLiteral("/mine.json");
        QCOMPARE(readFile(movedLayout), QByteArrayLiteral("{\"id\":1}"));

        QVERIFY2(!QFileInfo::exists(m_configRoot + m_oldDir), "the old config directory is gone");
        QVERIFY2(!QFileInfo::exists(m_dataRoot + m_oldDir), "the old data directory is gone");
    }

    /// The files of 3.x cannot move. No program starts a new config.json then, and the next start moves them.
    void aFailedMoveIsTriedAgain()
    {
        const QString old = m_configRoot + m_oldDir + QStringLiteral("/config.json");
        QVERIFY(writeFile(old,
                          QByteArrayLiteral("{\"_version\": ") + QByteArray::number(ConfigSchemaVersion)
                              + QByteArrayLiteral("}")));
        // A file stands in the way of the new directory.
        const QString blocked = m_configRoot + QStringLiteral("/phosphor-works");
        QVERIFY(writeFile(blocked, "x"));
        QVERIFY(ConfigMigration::conversionIsDue({}));
        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QVERIFY(ConfigMigration::takeFailedConversion());
        QVERIFY(QFile::exists(old));

        // Only the layouts cannot move. config.json waits for them.
        QVERIFY(QFile::remove(blocked));
        const QString layout = m_dataRoot + m_oldDir + QStringLiteral("/layouts/mine.json");
        const QString layouts = m_dataRoot + QLatin1Char('/') + ConfigKeys::layoutsSubdir();
        QVERIFY(writeFile(layout, "{}"));
        QVERIFY(writeFile(layouts, "x"));
        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QVERIFY(ConfigMigration::takeFailedConversion());
        QVERIFY(QFile::exists(old) && QFile::exists(layout));
        // The session of this run does not hide the one of the user.
        QVERIFY(writeFile(m_configRoot + m_oldDir + QStringLiteral("/session.json"), "{\"a\":\"old\"}"));
        QVERIFY(writeFile(ConfigDefaults::sessionFilePath(), "{\"a\":\"defaults\"}"));
        // Nothing moves yet, so the session of this run stays.
        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QVERIFY(QFile::exists(ConfigDefaults::sessionFilePath()));

        QVERIFY(QFile::remove(layouts));
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QVERIFY(!QFile::exists(layout));
        QVERIFY(QFile::exists(ConfigDefaults::configFilePath()));
        QVERIFY(!QFile::exists(old));
        QFile session(ConfigDefaults::sessionFilePath());
        QVERIFY(session.open(QIODevice::ReadOnly));
        QVERIFY(session.readAll().contains("old"));
        QVERIFY(!ConfigMigration::conversionIsDue({}));
    }

    /// The target of a linked config.json moved, then the move stopped. The old settings still count as there.
    void aLinkedConfigWaitsForTheRestOfTheMove()
    {
        const QString oldDir = m_configRoot + m_oldDir;
        const QString newDir = QFileInfo(ConfigDefaults::configFilePath()).path();
        QVERIFY(writeFile(oldDir + QStringLiteral("/main.json"),
                          QByteArrayLiteral("{\"_version\": ") + QByteArray::number(ConfigSchemaVersion)
                              + QByteArrayLiteral(", \"marker\": \"linked\"}")));
        QVERIFY(QFile::link(QStringLiteral("main.json"), oldDir + QStringLiteral("/config.json")));
        QVERIFY(writeFile(oldDir + QStringLiteral("/sub/other.json"), "{}"));
        QVERIFY(writeFile(newDir + QStringLiteral("/sub"), "x"));

        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QVERIFY(ConfigMigration::takeFailedConversion());
        QVERIFY(!QFile::exists(oldDir + QStringLiteral("/main.json")));
        QVERIFY(!QFileInfo(ConfigDefaults::configFilePath()).isSymLink());
        // Another program asks, which did not run the move itself.
        ConfigMigration::resetMigrationGuardForTesting();
        QVERIFY(ConfigMigration::conversionIsDue({}));

        QVERIFY(QFile::remove(newDir + QStringLiteral("/sub")));
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QFile config(ConfigDefaults::configFilePath());
        QVERIFY(config.open(QIODevice::ReadOnly));
        QVERIFY(config.readAll().contains("linked"));
        QVERIFY(!QFileInfo::exists(oldDir));
    }

    /// There is no old config.json. The other files still wait for their move, and no new config.json hides them.
    void filesWithoutAConfigWaitForTheirMove_data()
    {
        QTest::addColumn<bool>("hasIni");
        QTest::newRow("no settings") << false;
        QTest::newRow("INI") << true;
    }
    void filesWithoutAConfigWaitForTheirMove()
    {
        QFETCH(bool, hasIni);
        const QString layout = m_dataRoot + m_oldDir + QStringLiteral("/layouts/mine.json");
        const QString layouts = m_dataRoot + QLatin1Char('/') + ConfigKeys::layoutsSubdir();
        QVERIFY(writeFile(layout, "{}"));
        QVERIFY(writeFile(layouts, "x"));
        if (hasIni) {
            QVERIFY(writeFile(ConfigMigration::legacyConfigFilePath(), "[General]\na=1\n"));
        }

        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QVERIFY(ConfigMigration::takeFailedConversion());
        QVERIFY(!QFile::exists(ConfigDefaults::configFilePath()));
        QVERIFY(ConfigMigration::conversionIsDue({}));

        QVERIFY(QFile::remove(layouts));
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QVERIFY(QFile::exists(layouts + QStringLiteral("/mine.json")));
        QVERIFY(!ConfigMigration::conversionIsDue({}));
        QCOMPARE(QFile::exists(ConfigDefaults::configFilePath()), hasIni);
    }

    /// The target of the linked config.json is away. The new place has its file, so an old one does not wait.
    void aLinkedConfigToNothingDoesNotWait()
    {
        const QString path = ConfigDefaults::configFilePath();
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QVERIFY(QFile::link(m_dataRoot + QStringLiteral("/away/config.json"), path));
        const QString old = m_configRoot + m_oldDir + QStringLiteral("/config.json");
        QVERIFY(writeFile(old, "{}"));

        QVERIFY(ConfigMigration::ensureJsonConfig());
        QVERIFY(!ConfigMigration::conversionIsDue({}));
        QVERIFY(QFile::exists(old));
    }

    /// The trees of 3.x can hold links into each other. The first tree of the list moves long before the last one.
    void aLinkIntoAnotherTreeStillWorks()
    {
        const QString oldData = m_dataRoot + m_oldDir;
        QVERIFY(writeFile(oldData + QStringLiteral("/profiles/main.json"),
                          QByteArrayLiteral("{\"_version\": ") + QByteArray::number(ConfigSchemaVersion)
                              + QByteArrayLiteral(", \"marker\": \"linked\"}")));
        QVERIFY(QDir().mkpath(oldData + QStringLiteral("/layouts")));
        QVERIFY(QFile::link(QStringLiteral("../profiles/main.json"), oldData + QStringLiteral("/layouts/a.json")));
        QVERIFY(QDir().mkpath(m_configRoot + m_oldDir));
        QVERIFY(QFile::link(oldData + QStringLiteral("/profiles/main.json"),
                            m_configRoot + m_oldDir + QStringLiteral("/config.json")));

        QVERIFY(ConfigMigration::ensureJsonConfig());
        const QString layout = m_dataRoot + QLatin1Char('/') + ConfigKeys::layoutsSubdir() + QStringLiteral("/a.json");
        for (const QString& path : {layout, ConfigDefaults::configFilePath()}) {
            QFile file(path);
            QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(path));
            QVERIFY(file.readAll().contains("linked"));
        }
    }

    void leavesANewConfigAlone()
    {
        const QByteArray current = QByteArrayLiteral("{\"_version\": ") + QByteArray::number(ConfigSchemaVersion)
            + QByteArrayLiteral(", \"marker\": \"new\"}");
        QVERIFY(writeFile(ConfigDefaults::configFilePath(), current));
        QVERIFY(writeFile(m_configRoot + m_oldDir + QStringLiteral("/config.json"),
                          QByteArrayLiteral("{\"marker\":\"old\"}")));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QVERIFY(QFileInfo::exists(ConfigDefaults::configFilePath()));
        QVERIFY2(QFileInfo::exists(m_configRoot + m_oldDir + QStringLiteral("/config.json")),
                 "with a config.json in the new place, the old one is not read or moved");
    }
};

QTEST_GUILESS_MAIN(TestAdoptPreviousLocations)
#include "test_adopt_previous_locations.moc"
