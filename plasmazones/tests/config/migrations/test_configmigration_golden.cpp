// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The golden test of the config migration chain. Each folder in
// config/migrations/golden/ is one case: a real config of one old schema
// version (v1 to v8, and the v1 INI file), with the files that existed beside
// it at that version. input/config and input/data hold the files in the places
// where the 3.x releases kept them, under XDG_CONFIG_HOME and XDG_DATA_HOME.
// expected/ records the whole home after the migration.
//
// The test copies input/ into an isolated home, runs ensureJsonConfig() as a
// process does at startup, and compares every file of the home with
// expected/. A JSON file is compared as a document, and any other file byte
// for byte. Lock files are not compared.
//
// The chain reads some vocabulary from the pinned libraries: the built-in
// animation event paths (phosphor-animation) decide which loose timing files
// the v8 step imports, and the rule store (phosphor-rules and the engine rule
// actions) writes rules.json. A change there that changes the output shows here.
//
// Set PLASMAZONES_GOLDEN_RECORD=1 to write expected/ from the current output
// into the source tree in place of the comparison.

#include <QTest>
#include "common/engineruntimenamespace.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStringList>

#include "config/configmigration.h"
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include "helpers/IsolatedConfigGuard.h"

#include <algorithm>
#include <optional>

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace {

QString goldenDir()
{
    return QStringLiteral(PZ_CONFIG_MIGRATION_GOLDEN_DIR);
}

bool recordMode()
{
    return qEnvironmentVariableIntValue("PLASMAZONES_GOLDEN_RECORD") == 1;
}

/// Every regular file under @p root, as paths relative to it, sorted. Lock
/// files are left out: the migration takes a lock beside config.json, and
/// whether a stale lock file stays behind is not part of its output.
QStringList filesUnder(const QString& root)
{
    QStringList files;
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (path.endsWith(QLatin1String(".lock"))) {
            continue;
        }
        files.append(QDir(root).relativeFilePath(path));
    }
    std::sort(files.begin(), files.end());
    return files;
}

bool copyTree(const QString& from, const QString& to)
{
    for (const QString& rel : filesUnder(from)) {
        const QString target = to + QLatin1Char('/') + rel;
        if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
            return false;
        }
        QFile::remove(target);
        if (!QFile::copy(from + QLatin1Char('/') + rel, target)) {
            return false;
        }
        // QFile::copy keeps the read-only bits of a checkout; the migration
        // must be able to rewrite and rename what it finds.
        QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    }
    return true;
}

QByteArray readAll(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return f.readAll();
}

/// The bytes as a JSON document, when they parse as one.
std::optional<QJsonDocument> parseJson(const QByteArray& bytes)
{
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || doc.isNull()) {
        return std::nullopt;
    }
    return doc;
}

QString describe(const QJsonValue& value)
{
    if (value.isUndefined()) {
        return QStringLiteral("(absent)");
    }
    if (value.isObject()) {
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    }
    if (value.isArray()) {
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    }
    return QString::fromUtf8(QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact));
}

/// The first JSON path at which @p actual differs from @p expected, with both
/// values, or an empty string when they are equal.
QString firstDifference(const QJsonValue& expected, const QJsonValue& actual, const QString& path)
{
    if (expected.isObject() && actual.isObject()) {
        const QJsonObject e = expected.toObject();
        const QJsonObject a = actual.toObject();
        QStringList keys = e.keys() + a.keys();
        keys.removeDuplicates();
        std::sort(keys.begin(), keys.end());
        for (const QString& key : keys) {
            const QString diff = firstDifference(e.value(key), a.value(key), path + QLatin1Char('/') + key);
            if (!diff.isEmpty()) {
                return diff;
            }
        }
        return {};
    }
    if (expected.isArray() && actual.isArray()) {
        const QJsonArray e = expected.toArray();
        const QJsonArray a = actual.toArray();
        for (qsizetype i = 0; i < std::max(e.size(), a.size()); ++i) {
            const QJsonValue ev = i < e.size() ? e.at(i) : QJsonValue(QJsonValue::Undefined);
            const QJsonValue av = i < a.size() ? a.at(i) : QJsonValue(QJsonValue::Undefined);
            const QString diff = firstDifference(ev, av, path + QLatin1Char('/') + QString::number(i));
            if (!diff.isEmpty()) {
                return diff;
            }
        }
        return {};
    }
    if (expected == actual) {
        return {};
    }
    return QStringLiteral("%1: expected %2, got %3")
        .arg(path.isEmpty() ? QStringLiteral("/") : path, describe(expected), describe(actual));
}

QJsonValue rootValue(const QJsonDocument& doc)
{
    return doc.isObject() ? QJsonValue(doc.object()) : QJsonValue(doc.array());
}

} // namespace

class TestConfigMigrationGolden : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // The input trees hold the 3.x places, which carry the app's directory
        // name. A rename would make every case read an empty home.
        QCOMPARE(PhosphorPaths::appDirectoryName(), QStringLiteral("plasmazones"));
    }

    void migrate_data()
    {
        QTest::addColumn<QString>("caseDir");
        const QStringList cases = QDir(goldenDir()).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        QVERIFY2(!cases.isEmpty(), qPrintable(QStringLiteral("no cases in %1").arg(goldenDir())));
        for (const QString& name : cases) {
            QTest::newRow(qPrintable(name)) << goldenDir() + QLatin1Char('/') + name;
        }
    }

    void migrate()
    {
        QFETCH(QString, caseDir);

        IsolatedConfigGuard guard;
        // Separate config and data homes, as on a real system: the 3.x config
        // folder and data folder have the same name, and the move to the 4.0
        // places must take each one to its own place.
        const QString home = guard.configPath();
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(home + QStringLiteral("/config")));
        qputenv("XDG_DATA_HOME", QFile::encodeName(home + QStringLiteral("/data")));
        QVERIFY(QDir().mkpath(home + QStringLiteral("/config")));
        QVERIFY(QDir().mkpath(home + QStringLiteral("/data")));
        QVERIFY(copyTree(caseDir + QStringLiteral("/input"), home));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        // The user of an earlier version made none of the mistakes that the daemon tells.
        const QJsonObject config =
            QJsonDocument::fromJson(readAll(PhosphorEngineRuntime::ConfigDefaults::configFilePath())).object();
        QCOMPARE(PhosphorEngineRuntime::Settings().fileMistakes(config), QStringList());
        QCOMPARE(ConfigMigration::takeFileMessages(), QStringList());

        const QStringList actualFiles = filesUnder(home);
        const QString expectedDir = caseDir + QStringLiteral("/expected");

        if (recordMode()) {
            QVERIFY(QDir(expectedDir).removeRecursively());
            for (const QString& rel : actualFiles) {
                const QString target = expectedDir + QLatin1Char('/') + rel;
                QVERIFY(QDir().mkpath(QFileInfo(target).absolutePath()));
                const QByteArray bytes = readAll(home + QLatin1Char('/') + rel);
                const std::optional<QJsonDocument> doc = parseJson(bytes);
                QFile out(target);
                QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
                out.write(doc ? doc->toJson(QJsonDocument::Indented) : bytes);
            }
            qInfo("recorded %lld files into %s", static_cast<long long>(actualFiles.size()), qPrintable(expectedDir));
            return;
        }

        const QStringList expectedFiles = filesUnder(expectedDir);
        QVERIFY2(!expectedFiles.isEmpty(), qPrintable(QStringLiteral("no expected files in %1").arg(expectedDir)));
        const QSet<QString> expectedSet(expectedFiles.cbegin(), expectedFiles.cend());
        const QSet<QString> actualSet(actualFiles.cbegin(), actualFiles.cend());
        QStringList missing = (expectedSet - actualSet).values();
        QStringList extra = (actualSet - expectedSet).values();
        std::sort(missing.begin(), missing.end());
        std::sort(extra.begin(), extra.end());
        QVERIFY2(missing.isEmpty(),
                 qPrintable(QStringLiteral("not written: %1").arg(missing.join(QStringLiteral(", ")))));
        QVERIFY2(extra.isEmpty(), qPrintable(QStringLiteral("not expected: %1").arg(extra.join(QStringLiteral(", ")))));

        for (const QString& rel : expectedFiles) {
            const QByteArray expectedBytes = readAll(expectedDir + QLatin1Char('/') + rel);
            const QByteArray actualBytes = readAll(home + QLatin1Char('/') + rel);
            const std::optional<QJsonDocument> expectedDoc = parseJson(expectedBytes);
            if (!expectedDoc) {
                QVERIFY2(actualBytes == expectedBytes, qPrintable(QStringLiteral("%1 differs").arg(rel)));
                continue;
            }
            const std::optional<QJsonDocument> actualDoc = parseJson(actualBytes);
            QVERIFY2(actualDoc, qPrintable(QStringLiteral("%1 is not JSON").arg(rel)));
            const QString diff = firstDifference(rootValue(*expectedDoc), rootValue(*actualDoc), QString());
            QVERIFY2(diff.isEmpty(), qPrintable(QStringLiteral("%1 %2").arg(rel, diff)));
        }
    }
};

QTEST_MAIN(TestConfigMigrationGolden)

#include "test_configmigration_golden.moc"
