// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "shortcutreference.h"

#include "common/engineruntimenamespace.h"
#include "phosphor_i18n.h"

#include <PhosphorConfig/IBackend.h>
#include <PhosphorEngineRuntime/ConfigBackends.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/ConfigKeys.h>

#include <memory>

namespace PlasmaZones {

ShortcutReference::ShortcutReference(QString configPath, QObject* parent)
    : QObject(parent)
    , m_configPath(std::move(configPath))
    , m_openSettings(ConfigDefaults::openSettingsShortcut())
    , m_openEditor(ConfigDefaults::openEditorShortcut())
    , m_toggleCheatsheet(ConfigDefaults::toggleCheatsheetShortcut())
{
    refresh();
}

QString ShortcutReference::openSettingsShortcut() const
{
    return m_openSettings;
}

QString ShortcutReference::openEditorShortcut() const
{
    return m_openEditor;
}

QString ShortcutReference::toggleCheatsheetShortcut() const
{
    return m_toggleCheatsheet;
}

bool ShortcutReference::reloadFromDisk() const
{
    QString openSettings = ConfigDefaults::openSettingsShortcut();
    QString openEditor = ConfigDefaults::openEditorShortcut();
    QString toggleCheatsheet = ConfigDefaults::toggleCheatsheetShortcut();
    {
        // A backend of its own over the file, with the shape of the shared
        // one, which reads the file and is never written. A file that does not
        // read keeps the chords that the overlay lists.
        const std::unique_ptr<PhosphorConfig::IBackend> saved =
            PhosphorEngineRuntime::createConfigBackend(m_configPath);
        if (saved->loadFailed()) {
            return false;
        }
        const std::unique_ptr<PhosphorConfig::IGroup> group = saved->group(ConfigKeys::shortcutsGlobalGroup());
        if (group) {
            openSettings = group->readString(ConfigKeys::openSettingsKey(), openSettings);
            openEditor = group->readString(ConfigKeys::openEditorKey(), openEditor);
            toggleCheatsheet = group->readString(ConfigKeys::toggleCheatsheetKey(), toggleCheatsheet);
        }
    }
    if (openSettings == m_openSettings && openEditor == m_openEditor && toggleCheatsheet == m_toggleCheatsheet) {
        return false;
    }
    m_openSettings = openSettings;
    m_openEditor = openEditor;
    m_toggleCheatsheet = toggleCheatsheet;
    return true;
}

void ShortcutReference::refresh()
{
    if (reloadFromDisk()) {
        Q_EMIT changed();
    }
}

QList<PhosphorControl::ShortcutReferenceEntry> ShortcutReference::shortcutReferences() const
{
    reloadFromDisk();
    return {
        {QString(), m_openSettings, PhosphorI18n::tr("Open PlasmaZones Settings"), 10},
        {QString(), m_openEditor, PhosphorI18n::tr("Open Zone Editor"), 20},
        {QString(), m_toggleCheatsheet, PhosphorI18n::tr("Open Shortcut Cheatsheet"), 30},
    };
}

} // namespace PlasmaZones
