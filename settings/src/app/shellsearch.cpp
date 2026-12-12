// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "shellsearch.h"

#include "phosphor_i18n.h"

#include <PhosphorControl/SearchController.h>
#include <PhosphorControl/SearchEntry.h>

namespace PlasmaZones {

void addShellSearchEntries(PhosphorControl::SearchController& search)
{
    // A command, not a destination. Main.qml runs it by its id in
    // onActionTriggered: keep the two ids the same.
    PhosphorControl::SearchEntry entry;
    entry.kind = PhosphorControl::SearchEntry::Kind::Action;
    entry.actionId = QStringLiteral("show-shortcut-overlay");
    entry.title = PhosphorI18n::tr("Keyboard Shortcuts");
    entry.subtitle = PhosphorI18n::tr("Show the shortcut reference for this window");
    entry.icon = QStringLiteral("input-keyboard");
    entry.keywords = {PhosphorI18n::tr("shortcut"),   PhosphorI18n::tr("shortcuts"), PhosphorI18n::tr("hotkey"),
                      PhosphorI18n::tr("keybinding"), PhosphorI18n::tr("keys"),      PhosphorI18n::tr("cheatsheet"),
                      PhosphorI18n::tr("help")};
    search.addEntry(entry);
}

} // namespace PlasmaZones
