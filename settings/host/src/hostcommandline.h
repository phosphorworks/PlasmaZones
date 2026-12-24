// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QString>
#include <QStringList>

class QCoreApplication;

namespace Facet {

/// The deep-link address of a launch: "page#anchor" when the launch names a
/// page and an anchor, "page" when it names only a page, and empty when it
/// names no page. The anchor is @p setting, else @p section. An anchor
/// without a page is ignored with a warning, because it cannot open.
[[nodiscard]] QString deepLinkAddress(const QString& page, const QString& setting, const QString& section);

/// The command line of the host: --help, --version and the deep link
/// (--page, --setting, --section). The app adds its own options through
/// parser() before process().
class HostCommandLine
{
public:
    /// @p description is the text that --help shows first.
    explicit HostCommandLine(const QString& description);

    HostCommandLine(const HostCommandLine&) = delete;
    HostCommandLine& operator=(const HostCommandLine&) = delete;

    /// The parser, for the options of the app. Read their values from it
    /// after process().
    QCommandLineParser& parser()
    {
        return m_parser;
    }

    /// Parses the arguments of @p app. --help, --version and an unknown
    /// option end the process, as QCommandLineParser::process does.
    void process(const QCoreApplication& app);

    /// Parses @p arguments without exiting the process. Returns false when an
    /// option is unknown or malformed. An empty list parses with no options.
    [[nodiscard]] bool parse(const QStringList& arguments);

    /// Describes the parse error from the last parse() call.
    [[nodiscard]] QString errorText() const;

    /// Returns true when the parsed arguments include --help, -h, --version,
    /// or -v.
    [[nodiscard]] bool isHelpOrVersion() const;

    /// The deep-link address of the arguments (deepLinkAddress()).
    [[nodiscard]] QString address() const;

private:
    QCommandLineParser m_parser;
    QCommandLineOption m_help;
    QCommandLineOption m_version;
    QCommandLineOption m_page;
    QCommandLineOption m_setting;
    QCommandLineOption m_section;
};

} // namespace Facet
