// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorFsLoader/ReleaseNotes.h>

#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>

#include <functional>

namespace PlasmaZones {

/// Reads the legacy QSettings last-seen version only when @p stateFilePath does
/// not exist yet, enabling a one-time migration onto the shared state file.
QString readLegacyWhatsNewSeedVersion(const QString& stateFilePath);

/// Default ReleaseNotesStoreOptions for PlasmaZones Settings:
/// - state file at `<XDG_STATE_HOME>/phosphor-works/plasmazones/whatsnew.json`
/// - bundled release notes at `:/whatsnew.json`
/// - app version from `PlasmaZones::VERSION_STRING`
/// - one-time legacy QSettings seed when the state file does not exist yet
PhosphorFsLoader::ReleaseNotesStoreOptions defaultWhatsNewOptions();

/// Returns `https://github.com/phosphorworks/PlasmaZones/issues/<number>` when
/// @p number is a valid positive ASCII decimal issue number, else an invalid
/// QUrl.
QUrl whatsNewIssueUrl(const QString& number);

/// QML-facing wrapper over PhosphorFsLoader::ReleaseNotesStore. Exposes the
/// formatted release list, unseen state, cross-process state reload, and safe
/// issue link opening.
class WhatsNew : public QObject
{
    Q_OBJECT

    /// Releases formatted for `Phosphor.Design.ReleaseNotes`. Snapshotted on
    /// prepareForOpen() so unseen markers stay visible inside the open dialog
    /// while app-level badges clear immediately on markSeen().
    Q_PROPERTY(QVariantList releases READ releases NOTIFY releasesChanged)
    Q_PROPERTY(bool failed READ failed CONSTANT)
    Q_PROPERTY(bool hasUnseen READ hasUnseen NOTIFY hasUnseenChanged)
    Q_PROPERTY(int unseenCount READ unseenCount NOTIFY hasUnseenChanged)
    Q_PROPERTY(QString latestVersion READ latestVersion CONSTANT)

public:
    using UrlOpener = std::function<bool(const QUrl&)>;

    explicit WhatsNew(PhosphorFsLoader::ReleaseNotesStoreOptions options = defaultWhatsNewOptions(),
                      QObject* parent = nullptr);

    QVariantList releases() const;
    bool failed() const;
    bool hasUnseen() const;
    int unseenCount() const;
    QString latestVersion() const;
    QString lastSeenVersion() const;

    /// Overrides the URL opener used by openIssue() (defaults to
    /// QDesktopServices::openUrl). Used by tests.
    void setUrlOpener(UrlOpener opener);

    /// Re-reads the shared state file from disk so cross-process markSeen()
    /// updates unseen badges and the release snapshot.
    Q_INVOKABLE void reloadState();

    /// Reloads state from disk, snapshots the release list with its current
    /// unseen flags for viewing, and marks the latest release as seen.
    Q_INVOKABLE void prepareForOpen();

    /// Marks the latest release as seen and persists the shared state file.
    Q_INVOKABLE void markSeen();

    /// Opens the PlasmaZones issue page for @p number after validating ASCII
    /// digits. Returns true when the URL was valid and handed to the opener.
    Q_INVOKABLE bool openIssue(const QString& number) const;

Q_SIGNALS:
    void hasUnseenChanged();
    void releasesChanged();

private:
    PhosphorFsLoader::ReleaseNotesStore m_store;
    QVariantList m_releases;
    UrlOpener m_urlOpener;
};

} // namespace PlasmaZones
