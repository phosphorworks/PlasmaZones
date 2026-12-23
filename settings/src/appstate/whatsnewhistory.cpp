// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "whatsnewhistory.h"

#include "common/engineruntimenamespace.h"
#include "version.h"

#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include <QDesktopServices>
#include <QFile>
#include <QSettings>

#include <utility>

namespace PlasmaZones {

QString readLegacyWhatsNewSeedVersion(const QString& stateFilePath)
{
    if (!stateFilePath.isEmpty() && QFile::exists(stateFilePath)) {
        return {};
    }
    return QSettings().value(ConfigDefaults::settingsAppLastSeenWhatsNewVersionKey()).toString().trimmed();
}

PhosphorFsLoader::ReleaseNotesStoreOptions defaultWhatsNewOptions()
{
    const QString stateDir = PhosphorPaths::appStateDir();
    const QString stateFilePath = stateDir.isEmpty() ? QString() : stateDir + QStringLiteral("/whatsnew.json");

    return PhosphorFsLoader::ReleaseNotesStoreOptions{
        .stateFilePath = stateFilePath,
        .releaseFilePath = QStringLiteral(":/whatsnew.json"),
        .appVersion = PlasmaZones::VERSION_STRING,
        .appName = {},
        .legacySeedVersion = readLegacyWhatsNewSeedVersion(stateFilePath),
        .category = &PlasmaZones::lcCore(),
    };
}

QUrl whatsNewIssueUrl(const QString& number)
{
    if (number.isEmpty() || number.size() > 10 || number.at(0) == QLatin1Char('0')) {
        return {};
    }
    for (const QChar c : number) {
        if (c < QLatin1Char('0') || c > QLatin1Char('9')) {
            return {};
        }
    }
    return QUrl(QStringLiteral("https://github.com/phosphorworks/PlasmaZones/issues/") + number);
}

WhatsNew::WhatsNew(PhosphorFsLoader::ReleaseNotesStoreOptions options, QObject* parent)
    : QObject(parent)
    , m_store(std::move(options))
    , m_releases(m_store.releases())
    , m_urlOpener([](const QUrl& url) {
        return QDesktopServices::openUrl(url);
    })
{
    connect(&m_store, &PhosphorFsLoader::ReleaseNotesStore::unseenChanged, this, &WhatsNew::hasUnseenChanged);
}

QVariantList WhatsNew::releases() const
{
    return m_releases;
}

bool WhatsNew::failed() const
{
    return m_store.failed();
}

bool WhatsNew::hasUnseen() const
{
    return m_store.hasUnseen();
}

int WhatsNew::unseenCount() const
{
    return m_store.unseenCount();
}

QString WhatsNew::latestVersion() const
{
    return m_store.latestVersion();
}

QString WhatsNew::lastSeenVersion() const
{
    return m_store.lastSeenVersion();
}

void WhatsNew::setUrlOpener(UrlOpener opener)
{
    if (opener) {
        m_urlOpener = std::move(opener);
    } else {
        m_urlOpener = [](const QUrl& url) {
            return QDesktopServices::openUrl(url);
        };
    }
}

void WhatsNew::reloadState()
{
    const QString prevSeen = m_store.lastSeenVersion();
    m_store.reloadState();
    if (m_store.lastSeenVersion() != prevSeen) {
        const QVariantList refreshed = m_store.releases();
        if (refreshed != m_releases) {
            m_releases = refreshed;
            Q_EMIT releasesChanged();
        }
    }
}

void WhatsNew::prepareForOpen()
{
    m_store.reloadState();
    const QVariantList snapshot = m_store.releases();
    if (snapshot != m_releases) {
        m_releases = snapshot;
        Q_EMIT releasesChanged();
    }
    m_store.markSeen();
}

void WhatsNew::markSeen()
{
    m_store.markSeen();
}

bool WhatsNew::openIssue(const QString& number) const
{
    const QUrl url = whatsNewIssueUrl(number);
    if (!url.isValid()) {
        qCWarning(PlasmaZones::lcCore) << "Refusing to open invalid What is new issue number:" << number;
        return false;
    }
    return m_urlOpener(url);
}

} // namespace PlasmaZones
