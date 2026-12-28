// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorControl/ShortcutReference.h>

#include <QObject>
#include <QString>

namespace PlasmaZones {

/// The saved chords of the global shortcuts that the shortcut overlay of the
/// window lists, which are the ones that the daemon binds. Each refresh reads
/// config.json from the disk with a backend of its own. The backend that the
/// modules share also holds the edits that a page staged and did not save, so
/// it is not read. It only reads: it calls no write, delete, sync or commit.
/// The defaults stand in for a chord that the file does not have.
class ShortcutReference : public QObject, public PhosphorControl::IShortcutReferenceProvider
{
    Q_OBJECT
    Q_PROPERTY(QString openSettingsShortcut READ openSettingsShortcut NOTIFY changed)
    Q_PROPERTY(QString openEditorShortcut READ openEditorShortcut NOTIFY changed)
    Q_PROPERTY(QString toggleCheatsheetShortcut READ toggleCheatsheetShortcut NOTIFY changed)

public:
    /// @p configPath is the path of config.json.
    explicit ShortcutReference(QString configPath, QObject* parent = nullptr);

    QString openSettingsShortcut() const;
    QString openEditorShortcut() const;
    QString toggleCheatsheetShortcut() const;

    /// Reads the chords again. The window calls it each time it shows the
    /// overlay.
    Q_INVOKABLE void refresh();

    /// Refreshes from disk and returns the entries for ModuleHost's shortcut
    /// reference overlay.
    [[nodiscard]] QList<PhosphorControl::ShortcutReferenceEntry> shortcutReferences() const override;

Q_SIGNALS:
    void changed();

private:
    bool reloadFromDisk() const;

    QString m_configPath;
    mutable QString m_openSettings;
    mutable QString m_openEditor;
    mutable QString m_toggleCheatsheet;
};

} // namespace PlasmaZones
