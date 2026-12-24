// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "hostcommandline.h"

#include "hosti18n.h"
#include "hostlogging.h"

#include <QCoreApplication>
#include <QStringList>

namespace Facet {

QString deepLinkAddress(const QString& page, const QString& setting, const QString& section)
{
    // --setting takes precedence over --section.
    const QString anchor = !setting.isEmpty() ? setting : section;
    if (page.isEmpty()) {
        // Without this warning, `--setting foo` with no --page would exit 0
        // against a running instance and do nothing.
        if (!anchor.isEmpty()) {
            qCWarning(lcHost).noquote()
                << QStringLiteral("Ignoring --setting/--section anchor \"%1\": it requires --page.").arg(anchor);
        }
        return QString();
    }
    return anchor.isEmpty() ? page : page + QLatin1Char('#') + anchor;
}

HostCommandLine::HostCommandLine(const QString& description)
    : m_help(m_parser.addHelpOption())
    , m_version(m_parser.addVersionOption())
    , m_page(QStringList{QStringLiteral("p"), QStringLiteral("page")}, HostI18n::tr("Open a specific settings page"),
             QStringLiteral("name"))
    , m_setting(QStringList{QStringLiteral("s"), QStringLiteral("setting")},
                HostI18n::tr("Reveal a specific setting on the page (deep link)"), QStringLiteral("anchor"))
    , m_section(QStringLiteral("section"), HostI18n::tr("Reveal a specific section on the page (deep link)"),
                QStringLiteral("anchor"))
{
    m_parser.setApplicationDescription(description);
    m_parser.addOption(m_page);
    m_parser.addOption(m_setting);
    m_parser.addOption(m_section);
}

void HostCommandLine::process(const QCoreApplication& app)
{
    m_parser.process(app);
}

bool HostCommandLine::parse(const QStringList& arguments)
{
    if (arguments.isEmpty()) {
        return m_parser.parse({QStringLiteral("facet")});
    }
    return m_parser.parse(arguments);
}

QString HostCommandLine::errorText() const
{
    return m_parser.errorText();
}

bool HostCommandLine::isHelpOrVersion() const
{
    return m_parser.isSet(m_help) || m_parser.isSet(m_version);
}

QString HostCommandLine::address() const
{
    return deepLinkAddress(m_parser.value(m_page), m_parser.value(m_setting), m_parser.value(m_section));
}

} // namespace Facet
