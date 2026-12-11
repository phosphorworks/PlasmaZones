// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "searchcatalog.h"

#include "app/modulelabels.h"
#include "phosphor_i18n.h"

#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/SearchController.h>
#include <PhosphorControl/SearchEntry.h>

#include <QString>
#include <QStringList>

using PhosphorControl::SearchEntry;

namespace PlasmaZones {

namespace {

void addAction(PhosphorControl::SearchController* search, const QString& actionId, const QString& title,
               const QString& subtitle, const QString& icon, const QStringList& keywords)
{
    SearchEntry e;
    e.kind = SearchEntry::Kind::Action;
    e.actionId = actionId;
    e.title = title;
    e.subtitle = subtitle;
    e.icon = icon;
    e.keywords = keywords;
    search->addEntry(e);
}

} // namespace

void seedSearchCatalog(PhosphorControl::SearchController* search, const ModuleLabels& labels,
                       const PhosphorControl::PageRegistry& registry)
{
    if (search == nullptr) {
        return;
    }

    // ── App actions ──────────────────────────────────────────────────────
    // Commands, not destinations. Dispatched by id in Main.qml's
    // onActionTriggered — keep the two sides' id vocabulary in sync.
    addAction(search, QStringLiteral("show-shortcut-overlay"), PhosphorI18n::tr("Keyboard Shortcuts"),
              PhosphorI18n::tr("Show the shortcut reference for this window"), QStringLiteral("input-keyboard"),
              {PhosphorI18n::tr("shortcut"), PhosphorI18n::tr("shortcuts"), PhosphorI18n::tr("hotkey"),
               PhosphorI18n::tr("keybinding"), PhosphorI18n::tr("keys"), PhosphorI18n::tr("cheatsheet"),
               PhosphorI18n::tr("help")});

    // ── The pages of the app shell ───────────────────────────────────────
    // The metadata of the About page gives it no keywords, so its synonyms
    // are here.
    search->setPageKeywords(QStringLiteral("about"),
                            {PhosphorI18n::tr("about"), PhosphorI18n::tr("version"), PhosphorI18n::tr("license"),
                             PhosphorI18n::tr("credits")});

    // ── The modules ──────────────────────────────────────────────────────
    // Page synonyms, and the section and setting anchors of each page, from
    // settings/modules/<module>.json.
    labels.seedSearch(search, registry);

#ifdef PLASMAZONES_USE_KDE_FRAMEWORKS
    // The RouteToWorkspace rule action, offered only where the workspaces
    // feature is compiled in. The metadata of a module has no build options,
    // so the build adds this synonym of the Rules page here.
    if (registry.controller(QStringLiteral("rules")) != nullptr) {
        search->setPageKeywords(QStringLiteral("rules"),
                                labels.pageKeywords(QStringLiteral("rules")) << PhosphorI18n::tr("workspace"));
    }
#endif
}

} // namespace PlasmaZones
