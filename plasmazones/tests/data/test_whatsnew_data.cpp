// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// Author-time checks on data/whatsnew.json, read straight out of the source
// tree. The canonical schema in phosphor-fsloader covers shape (the
// New/Changed/Fixed prefix, the version pattern, the ISO date); these checks
// also pin the newest-first ordering invariant and verify that
// PhosphorFsLoader::loadReleaseNotes() loads the bundled file cleanly.

#include <QtTest>

#include <PhosphorFsLoader/ReleaseNotes.h>
#include <PhosphorFsLoader/SchemaValidator.h>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QVersionNumber>

Q_LOGGING_CATEGORY(lcWhatsNewTest, "plasmazones.test.whatsnew")

namespace {

QString canonicalSchemaResource()
{
    return QStringLiteral(":/phosphor/schemas/whatsnew.schema.json");
}

QJsonObject loadWhatsNew()
{
    QFile file(QStringLiteral(P_SOURCE_DIR "/plasmazones/data/whatsnew.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError) {
        return {};
    }
    return doc.object();
}

} // namespace

class TestWhatsNewData : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void parsesAsJson();
    void validatesAgainstSchema();
    void loadsViaReleaseNotesLoader();
    void versionsAreParseable();
    void releasesAreNewestFirst();
    void versionsAreUnique();
    void everyHighlightCarriesAKind();
    void schemaAcceptsReleaseNotes_data();
    void schemaAcceptsReleaseNotes();
};

void TestWhatsNewData::parsesAsJson()
{
    const auto root = loadWhatsNew();
    QVERIFY(!root.isEmpty());
    QVERIFY(root.value(QLatin1String("releases")).isArray());
    QVERIFY(!root.value(QLatin1String("releases")).toArray().isEmpty());
}

void TestWhatsNewData::validatesAgainstSchema()
{
    const auto validator = PhosphorFsLoader::SchemaValidator::fromResource(canonicalSchemaResource(), lcWhatsNewTest());
    const auto errors = validator.validate(loadWhatsNew());
    if (errors) {
        PhosphorFsLoader::logSchemaErrors(lcWhatsNewTest(), *errors);
    }
    QVERIFY(!errors);
}

void TestWhatsNewData::loadsViaReleaseNotesLoader()
{
    const PhosphorFsLoader::ReleaseNotesLoadResult loaded = PhosphorFsLoader::loadReleaseNotes(
        QStringLiteral(P_SOURCE_DIR "/plasmazones/data/whatsnew.json"), QString(), &lcWhatsNewTest());
    QVERIFY(!loaded.failed);
    QCOMPARE(loaded.releases.size(), loadWhatsNew().value(QLatin1String("releases")).toArray().size());
    QVERIFY(!loaded.releases.isEmpty());
    QCOMPARE(loaded.releases.first().version,
             loadWhatsNew()
                 .value(QLatin1String("releases"))
                 .toArray()
                 .first()
                 .toObject()
                 .value(QLatin1String("version"))
                 .toString());
}

void TestWhatsNewData::versionsAreParseable()
{
    const auto releases = loadWhatsNew().value(QLatin1String("releases")).toArray();
    for (const auto& entry : releases) {
        const QString version = entry.toObject().value(QLatin1String("version")).toString();
        const QVersionNumber parsed = QVersionNumber::fromString(version);
        QVERIFY2(!parsed.isNull(), qPrintable(QStringLiteral("unparseable version: %1").arg(version)));
    }
}

void TestWhatsNewData::releasesAreNewestFirst()
{
    const auto releases = loadWhatsNew().value(QLatin1String("releases")).toArray();
    QVERIFY(releases.size() > 1);
    for (int i = 1; i < releases.size(); ++i) {
        const QString previous = releases.at(i - 1).toObject().value(QLatin1String("version")).toString();
        const QString current = releases.at(i).toObject().value(QLatin1String("version")).toString();
        QVERIFY2(QVersionNumber::fromString(current) < QVersionNumber::fromString(previous),
                 qPrintable(QStringLiteral("out of order: %1 is listed before %2").arg(previous, current)));
    }
}

void TestWhatsNewData::versionsAreUnique()
{
    const auto releases = loadWhatsNew().value(QLatin1String("releases")).toArray();
    QSet<QString> seen;
    for (const auto& entry : releases) {
        const QString version = entry.toObject().value(QLatin1String("version")).toString();
        QVERIFY2(!seen.contains(version), qPrintable(QStringLiteral("duplicate release: %1").arg(version)));
        seen.insert(version);
    }
}

// The view badges and filters on the prefix, so a highlight without one renders
// as a bare bullet that no kind filter can reach. The schema enforces this too;
// the case is here so a schema relaxed by accident still fails.
void TestWhatsNewData::everyHighlightCarriesAKind()
{
    const auto releases = loadWhatsNew().value(QLatin1String("releases")).toArray();
    for (const auto& entry : releases) {
        const auto obj = entry.toObject();
        const auto highlights = obj.value(QLatin1String("highlights")).toArray();
        // A release says something: highlights, release notes or both.
        QVERIFY2(!highlights.isEmpty() || !obj.value(QLatin1String("notes")).toArray().isEmpty(),
                 qPrintable(QStringLiteral("release %1 has no highlight and no note")
                                .arg(obj.value(QLatin1String("version")).toString())));
        for (const auto& h : highlights) {
            const QString text = h.toString();
            const bool prefixed = text.startsWith(QLatin1String("New: ")) || text.startsWith(QLatin1String("Changed: "))
                || text.startsWith(QLatin1String("Fixed: "));
            QVERIFY2(prefixed,
                     qPrintable(QStringLiteral("highlight without a kind prefix in %1: %2")
                                    .arg(obj.value(QLatin1String("version")).toString(), text)));
        }
    }
}

// The release notes are optional, so a file in the old shape stays valid. A
// release needs highlights, notes or both, and each note needs a known kind and
// at least one paragraph that is not empty.
void TestWhatsNewData::schemaAcceptsReleaseNotes_data()
{
    QTest::addColumn<QByteArray>("release");
    QTest::addColumn<bool>("valid");

    const QByteArray head = R"("version": "4.0.0", "date": "2026-12-06")";
    const QByteArray highlights = R"("highlights": ["New: a"])";
    QTest::newRow("highlights only, the old shape") << head + ", " + highlights << true;
    QTest::newRow("notes and highlights") << head + ", " + highlights
            + R"(, "notes": [{"kind": "announcement", "title": "T", "paragraphs": ["p1", "p2"]}, {"kind": "note", "paragraphs": ["p3"]}])"
                                          << true;
    QTest::newRow("notes only") << head + R"(, "notes": [{"kind": "note", "paragraphs": ["p"]}])" << true;
    QTest::newRow("no highlights and no notes") << head << false;
    QTest::newRow("empty notes and no highlights") << head + R"(, "notes": [])" << false;
    QTest::newRow("unknown kind") << head + R"(, "notes": [{"kind": "later", "paragraphs": ["p"]}])" << false;
    QTest::newRow("no kind") << head + R"(, "notes": [{"paragraphs": ["p"]}])" << false;
    QTest::newRow("no paragraphs") << head + R"(, "notes": [{"kind": "note", "paragraphs": []}])" << false;
    QTest::newRow("empty paragraph") << head + R"(, "notes": [{"kind": "note", "paragraphs": [""]}])" << false;
    QTest::newRow("empty title") << head + R"(, "notes": [{"kind": "note", "title": "", "paragraphs": ["p"]}])"
                                 << false;
    QTest::newRow("unknown field") << head + R"(, "notes": [{"kind": "note", "paragraphs": ["p"], "body": "x"}])"
                                   << false;
}

void TestWhatsNewData::schemaAcceptsReleaseNotes()
{
    QFETCH(QByteArray, release);
    QFETCH(bool, valid);
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(R"({"releases": [{)" + release + "}]}", &error);
    QCOMPARE(error.error, QJsonParseError::NoError);
    const auto validator = PhosphorFsLoader::SchemaValidator::fromResource(canonicalSchemaResource(), lcWhatsNewTest());
    const auto errors = validator.validate(doc.object());
    if (errors && valid) {
        PhosphorFsLoader::logSchemaErrors(lcWhatsNewTest(), *errors);
    }
    QCOMPARE(!errors, valid);
}

QTEST_MAIN(TestWhatsNewData)
#include "test_whatsnew_data.moc"
