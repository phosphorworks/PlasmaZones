// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "shortcutreference.h"

#include "common/engineruntimenamespace.h"

#include <PhosphorConfig/IBackend.h>
#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/ConfigKeys.h>

#include <memory>

namespace PlasmaZones {

ShortcutReference::ShortcutReference(QString configPath, QObject* parent)
    : QObject(parent)
    , m_configPath(std::move(configPath))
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

void ShortcutReference::refresh()
{
    QString openSettings = ConfigDefaults::openSettingsShortcut();
    QString openEditor = ConfigDefaults::openEditorShortcut();
    QString toggleCheatsheet = ConfigDefaults::toggleCheatsheetShortcut();
    {
        PhosphorConfig::JsonBackend saved(m_configPath);
        const std::unique_ptr<PhosphorConfig::IGroup> group = saved.group(ConfigKeys::shortcutsGlobalGroup());
        if (group) {
            openSettings = group->readString(ConfigKeys::openSettingsKey(), openSettings);
            openEditor = group->readString(ConfigKeys::openEditorKey(), openEditor);
            toggleCheatsheet = group->readString(ConfigKeys::toggleCheatsheetKey(), toggleCheatsheet);
        }
    }
    if (openSettings == m_openSettings && openEditor == m_openEditor && toggleCheatsheet == m_toggleCheatsheet) {
        return;
    }
    m_openSettings = openSettings;
    m_openEditor = openEditor;
    m_toggleCheatsheet = toggleCheatsheet;
    Q_EMIT changed();
}

} // namespace PlasmaZones
