// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "shellsearch.h"

#include <PhosphorControl/SearchController.h>
#include <PhosphorControl/SearchEntry.h>
#include <hosti18n.h>

namespace PlasmaZones {

void addShellSearchEntries(PhosphorControl::SearchController& search)
{
    // A command, not a destination. Main.qml runs it by its id in
    // onActionTriggered: keep the two ids the same.
    PhosphorControl::SearchEntry entry;
    entry.kind = PhosphorControl::SearchEntry::Kind::Action;
    entry.actionId = QStringLiteral("show-shortcut-overlay");
    entry.title = Facet::HostI18n::tr("Keyboard Shortcuts");
    entry.subtitle = Facet::HostI18n::tr("Show the shortcut reference for this window");
    entry.icon = QStringLiteral("input-keyboard");
    entry.keywords = {Facet::HostI18n::tr("shortcut"), Facet::HostI18n::tr("shortcuts"),
                      Facet::HostI18n::tr("hotkey"),   Facet::HostI18n::tr("keybinding"),
                      Facet::HostI18n::tr("keys"),     Facet::HostI18n::tr("cheatsheet"),
                      Facet::HostI18n::tr("help")};
    search.addEntry(entry);
}

} // namespace PlasmaZones
