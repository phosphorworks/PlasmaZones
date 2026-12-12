// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "whatsnewhistory.h"

#include "common/engineruntimenamespace.h"
#include "version.h"

#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/Logging.h>

#include <PhosphorFsLoader/SchemaValidator.h>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSettings>
#include <QStringList>
#include <QVariantMap>
#include <QVersionNumber>

#include <algorithm>

namespace PlasmaZones {

WhatsNewHistory whatsNewHistory(const QJsonArray& releases, const QString& baseline, const QString& appVersion)
{
    WhatsNewHistory history;
    history.baselineVersion = baseline;
    history.appVersion = appVersion;

    // Only entries for THIS build or older are consumed: whatsnew.json gains
    // the next release's entry while it is still unreleased, and without the
    // clamp a user opening What's New on the current build would both SEE the
    // unreleased entry and get it stamped as seen, so the badge never fires
    // when that release actually ships. An unparsable app version fails open
    // (no filtering).
    const QVersionNumber appV = QVersionNumber::fromString(appVersion);
    const QVersionNumber baselineV = QVersionNumber::fromString(baseline);
    if (!baseline.isEmpty() && baselineV.isNull()) {
        // Not fatal: an unreadable baseline simply marks nothing as new. Log
        // it, because the dialog still auto-pops and the missing marks would
        // otherwise look like a rendering bug.
        qCWarning(PlasmaZones::lcCore) << "stored last-seen What's New version is not a version number:" << baseline;
    }

    for (const auto& entry : releases) {
        const auto obj = entry.toObject();
        const QString versionString = obj.value(QLatin1String("version")).toString();
        const QVersionNumber entryVersion = QVersionNumber::fromString(versionString);
        if (!appV.isNull() && !entryVersion.isNull() && entryVersion > appV) {
            continue;
        }
        QVariantMap release;
        release[QStringLiteral("version")] = versionString;
        release[QStringLiteral("date")] = obj.value(QLatin1String("date")).toString();
        // Version series ("3.4" for 3.4.13). The dialog's left rail groups
        // the releases under these, so it is cheaper to cut the string once
        // here than per frame in a QML delegate.
        const QStringList parts = versionString.split(QLatin1Char('.'));
        release[QStringLiteral("series")] = parts.size() >= 2 ? parts.mid(0, 2).join(QLatin1Char('.')) : versionString;
        // Split "Kind: text" so the page can badge and filter each highlight
        // without re-parsing prose in QML. Only the leading segment before
        // the first ": " is considered, so a colon inside the body can never
        // be mistaken for a prefix. A leading segment that is not one of the
        // three kinds falls through with the raw text intact.
        //
        // These three spellings are duplicated in two other places that must
        // change with them: the `pattern` in data/schemas/whatsnew.schema.json
        // and kindLabel()/kindColor() in qml/settings/WhatsNewPage.qml.
        QVariantList highlights;
        const auto arr = obj.value(QLatin1String("highlights")).toArray();
        for (const auto& h : arr) {
            const QString raw = h.toString();
            QVariantMap highlight;
            const qsizetype colon = raw.indexOf(QLatin1String(": "));
            const QString prefix = colon > 0 ? raw.left(colon) : QString();
            if (prefix == QLatin1String("New") || prefix == QLatin1String("Changed")
                || prefix == QLatin1String("Fixed")) {
                highlight[QStringLiteral("kind")] = prefix.toLower();
                highlight[QStringLiteral("text")] = raw.mid(colon + 2);
            } else {
                // The bundled data always carries a prefix because the schema
                // enforces it, so this arm is only reachable if the resource
                // is swapped for one built against a looser schema. Such a
                // line still renders in every view, without a badge.
                highlight[QStringLiteral("kind")] = QString();
                highlight[QStringLiteral("text")] = raw;
            }
            highlights.append(highlight);
        }
        release[QStringLiteral("highlights")] = highlights;
        // Release notes: paragraphs of prose that the page shows above the
        // highlights. The announcements go first, so that the page shows them
        // at the top of the release with no sort in QML. A kind that the page
        // does not know is a plain note. The schema keeps such a kind out of
        // the bundled file. The two kinds are also in the `enum` of
        // data/schemas/whatsnew.schema.json and in NoteBlock of
        // qml/WhatsNewPage.qml, which must change with them.
        QVariantList announcements;
        QVariantList notes;
        const auto noteArray = obj.value(QLatin1String("notes")).toArray();
        for (const auto& n : noteArray) {
            const QJsonObject noteObject = n.toObject();
            const bool announcement =
                noteObject.value(QLatin1String("kind")).toString() == QLatin1String("announcement");
            QStringList paragraphs;
            const auto paragraphArray = noteObject.value(QLatin1String("paragraphs")).toArray();
            for (const auto& paragraph : paragraphArray) {
                paragraphs.append(paragraph.toString());
            }
            QVariantMap note;
            note[QStringLiteral("kind")] = announcement ? QStringLiteral("announcement") : QStringLiteral("note");
            note[QStringLiteral("title")] = noteObject.value(QLatin1String("title")).toString();
            note[QStringLiteral("paragraphs")] = paragraphs;
            (announcement ? announcements : notes).append(note);
        }
        release[QStringLiteral("notes")] = announcements + notes;
        // "New to you" mark, against the session-start baseline. A first
        // launch has no baseline. Marking every release unseen there would
        // put the entire history behind the "since your last version" digest,
        // which is exactly what it is not for, so a user with no stored
        // baseline gets no marks.
        const bool unseen = !baselineV.isNull() && !entryVersion.isNull() && baselineV < entryVersion;
        release[QStringLiteral("unseen")] = unseen;
        if (unseen)
            ++history.unseenReleaseCount;
        history.entries.append(release);
    }

    // NEWEST FIRST, as a contract rather than as a property of the file. The
    // dialog reads entries[0] as the newest release, seeds the rail's
    // expanded series from it, and lists series in array order, so appending
    // a new release to the end of whatsnew.json (the natural edit) would
    // otherwise open the dialog on the oldest release. Entries whose version
    // does not parse sort last, and they keep their relative order.
    std::stable_sort(history.entries.begin(), history.entries.end(), [](const QVariant& lhs, const QVariant& rhs) {
        const QVersionNumber l = QVersionNumber::fromString(lhs.toMap().value(QStringLiteral("version")).toString());
        const QVersionNumber r = QVersionNumber::fromString(rhs.toMap().value(QStringLiteral("version")).toString());
        if (l.isNull() != r.isNull())
            return r.isNull();
        return r < l;
    });
    return history;
}

// Highest version among @p entries, through QVersionNumber so "1.10.0" sorts
// after "1.9.0" (a plain string compare gets that wrong).
//
// This scans rather than reading entries.first(), even though the history is
// sorted newest first: the sort puts entries whose version does not parse at
// the END, but a list of nothing but unparsable versions would still leave
// one at the front. The scan skips those.
QString latestWhatsNewVersion(const QVariantList& entries)
{
    QVersionNumber best;
    QString bestStr;
    for (const QVariant& v : entries) {
        const QString ver = v.toMap().value(QStringLiteral("version")).toString();
        const QVersionNumber parsed = QVersionNumber::fromString(ver);
        if (parsed.isNull())
            continue;
        if (bestStr.isEmpty() || best < parsed) {
            best = parsed;
            bestStr = ver;
        }
    }
    return bestStr;
}

bool whatsNewHasUnseen(const QVariantList& entries, const QString& lastSeen, const QString& appVersion)
{
    const QString latest = latestWhatsNewVersion(entries);
    if (latest.isEmpty())
        return false;
    const QVersionNumber latestV = QVersionNumber::fromString(latest);
    // An absent stored version counts as unseen here, so a first launch does
    // pop the dialog, while whatsNewHistory() deliberately marks no single
    // release as new to that same user. The two answers differ on purpose:
    // one decides whether to show the dialog, the other decides what to
    // highlight inside it.
    const QVersionNumber seenV = QVersionNumber::fromString(lastSeen);
    // whatsNewHistory() already clamps the entries to the app version, so
    // latestV can only exceed it if that filter regresses.
    const QVersionNumber appV = QVersionNumber::fromString(appVersion);
    if (!appV.isNull() && appV < latestV) {
        return false;
    }
    return seenV < latestV;
}

WhatsNewHistory loadWhatsNewHistory()
{
    const QString baseline = QSettings().value(ConfigDefaults::settingsAppLastSeenWhatsNewVersionKey()).toString();
    // VERSION_STRING, not applicationVersion(): the latter is only set by the
    // settings app's own main(). A host that skips setApplicationVersion
    // would fail the clamp open, let the unreleased entry through, and let
    // markSeen stamp it.
    const QString appVersion = PlasmaZones::VERSION_STRING;
    const WhatsNewHistory empty{{}, baseline, 0, appVersion};

    QFile whatsNewFile(QStringLiteral(":/whatsnew.json"));
    if (!whatsNewFile.open(QIODevice::ReadOnly)) {
        // Fail loudly. Everything downstream degrades to the same empty
        // browser, so without this line a resource-wiring regression is
        // indistinguishable from a user who is simply up to date.
        qCWarning(PlasmaZones::lcCore) << "whatsnew.json resource missing at :/whatsnew.json; What's New will be empty";
        return empty;
    }

    // Parse errors are reported as parse errors. Without the out-param a
    // truncated file yields a null document, which then fails the schema's
    // required-property check and gets logged as a validation failure,
    // pointing the reader at the schema instead of at the broken file.
    QJsonParseError parseError;
    const auto doc = QJsonDocument::fromJson(whatsNewFile.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        qCWarning(PlasmaZones::lcCore) << "whatsnew.json is not valid JSON at offset" << parseError.offset << ":"
                                       << parseError.errorString();
        return empty;
    }

    // Validate against the embedded schema before consuming: the same schema
    // CI validates the file against. fromResource fails closed if the
    // resource is missing (a build error). Validation is all-or-nothing over
    // the whole document: one bad entry empties the feature, which is why the
    // dialog says the history could not be loaded rather than showing a blank
    // pane.
    const auto validator = PhosphorFsLoader::SchemaValidator::fromResource(
        QStringLiteral(":/schemas/whatsnew.schema.json"), PlasmaZones::lcCore());
    if (const auto errors = validator.validate(doc.object())) {
        qCWarning(PlasmaZones::lcCore) << "whatsnew.json failed schema validation; skipping What's New entries";
        PhosphorFsLoader::logSchemaErrors(PlasmaZones::lcCore(), *errors);
        return empty;
    }
    return whatsNewHistory(doc.object().value(QLatin1String("releases")).toArray(), baseline, appVersion);
}

void storeLastSeenWhatsNewVersion(const QString& version)
{
    QSettings().setValue(ConfigDefaults::settingsAppLastSeenWhatsNewVersionKey(), version);
}

WhatsNew::WhatsNew(WhatsNewHistory history, QObject* parent)
    : QObject(parent)
    , m_history(std::move(history))
    , m_lastSeenVersion(m_history.baselineVersion)
{
}

QVariantList WhatsNew::entries() const
{
    return m_history.entries;
}

QString WhatsNew::baselineVersion() const
{
    return m_history.baselineVersion;
}

int WhatsNew::unseenReleaseCount() const
{
    return m_history.unseenReleaseCount;
}

bool WhatsNew::hasUnseen() const
{
    return whatsNewHasUnseen(m_history.entries, m_lastSeenVersion, m_history.appVersion);
}

QString WhatsNew::lastSeenVersion() const
{
    return m_lastSeenVersion;
}

void WhatsNew::markSeen()
{
    const QString latest = latestWhatsNewVersion(m_history.entries);
    if (latest.isEmpty() || m_lastSeenVersion == latest) {
        return;
    }
    m_lastSeenVersion = latest;
    storeLastSeenWhatsNewVersion(latest);
    Q_EMIT hasUnseenChanged();
}

} // namespace PlasmaZones
