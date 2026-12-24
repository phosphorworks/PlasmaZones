// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QString>
#include <QStringList>

namespace PlasmaZones {

/// Answers --help, --help-all and --version, and exits. Returns when the
/// command line asks for none of them.
///
/// It needs no display, and it creates an application object only to print the
/// answer. Qt Quick registers its accessibility factory once, when the library
/// loads, and the end of any application object clears it. After that a screen
/// reader finds nothing in the windows of the process, so main() must not
/// create a second application object on the path that starts the daemon.
///
/// @p configure adds the options to a parser. @p prepare names the application
/// object and loads its translations.
template<typename Configure, typename Prepare>
void answerCommandLine(int& argc, char** argv, Configure configure, Prepare prepare)
{
    QStringList arguments;
    for (int i = 0; i < argc; ++i) {
        arguments << QString::fromLocal8Bit(argv[i]);
    }

    // parse(), not process(): an unknown option is not fatal here. main()
    // refuses it later, when it has a display.
    QCommandLineParser request;
    configure(request);
    request.parse(arguments);
    const bool help = request.isSet(QStringLiteral("help")) || request.isSet(QStringLiteral("help-all"));
    if (!help && !request.isSet(QStringLiteral("version"))) {
        return;
    }

    QCoreApplication app(argc, argv);
    prepare(app);
    // A new parser, whose descriptions are translated.
    QCommandLineParser parser;
    configure(parser);
    if (help) {
        // Also for --help-all: only process() can print the options of Qt.
        parser.showHelp(0);
    }
    parser.showVersion();
}

} // namespace PlasmaZones
