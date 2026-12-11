// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "configpage.h"
#include "choiceoptions.h"
#include "common/engineruntimenamespace.h"

#include <PhosphorConfig/Schema.h>
#include <PhosphorEngineRuntime/ConfigLogging.h>

namespace PlasmaZones {

ConfigPage::ConfigPage(const QString& id, PhosphorControl::ConfigValueSource& source,
                       const QList<PhosphorControl::ConfigEntry>& entries, QObject* parent)
    : ConfigPage(id, source, entries, QVariantMap(), parent)
{
}

ConfigPage::ConfigPage(const QString& id, PhosphorControl::ConfigValueSource& source,
                       const QList<PhosphorControl::ConfigEntry>& entries, const QVariantMap& parts, QObject* parent)
    : PhosphorControl::ConfigPageController(id, source, entries, parent)
    , m_parts(parts)
{
    // isDirty() reads false, whatever the settings hold, so the last
    // announced value starts from that answer. The base constructor took the
    // answer of the base isDirty(), and its next refresh would otherwise
    // announce an edge that this page never reports.
    resyncDirty();
}

QVariantMap ConfigPage::parts() const
{
    return m_parts;
}

QVariantList ConfigPage::options(const QString& anchor) const
{
    const QVariantMap meta = this->meta(anchor);
    if (meta.isEmpty()) {
        qCWarning(lcConfig) << "options: the page" << id() << "has no setting at the anchor" << anchor;
        return {};
    }
    const QString group = meta.value(QStringLiteral("group")).toString();
    const QString key = meta.value(QStringLiteral("key")).toString();
    const PhosphorConfig::KeyDef* def = source().keyDef(group, key);
    return choiceOptions(group, key, def ? def->choices : QVector<PhosphorConfig::ChoiceDef>());
}

bool ConfigPage::isDirty() const
{
    return false;
}

void ConfigPage::apply()
{
    Q_EMIT applyResult(true, QString());
}

void ConfigPage::discard()
{
    Q_EMIT discardResult(true, QString());
}

void ConfigPage::resetToDefaults()
{
    // SettingsSession::resetPage resets a page, from pageOwnedConfigKeys.
}

} // namespace PlasmaZones
