// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>

namespace PlasmaZones {

/// The saved chords of the global shortcuts that the shortcut overlay of the
/// window lists, which are the ones that the daemon binds. Each refresh reads
/// config.json from the disk with a backend of its own. The backend that the
/// modules share also holds the edits that a page staged and did not save, so
/// it is not read. It only reads: it calls no write, delete, sync or commit.
/// The defaults stand in for a chord that the file does not have.
class ShortcutReference : public QObject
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

Q_SIGNALS:
    void changed();

private:
    QString m_configPath;
    QString m_openSettings;
    QString m_openEditor;
    QString m_toggleCheatsheet;
};

} // namespace PlasmaZones
