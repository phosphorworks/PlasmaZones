// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The start of the daemon's main(): the command line, and then the
// QGuiApplication. The first must not take the windows of the daemon away from
// screen readers.

#include "earlycommandline.h"

#include <QAccessible>
#include <QGuiApplication>
#include <QProcess>
#include <QQuickWindow>
#include <QTest>

class TestEarlyCommandLine : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aWindowHasAnAccessibleObject()
    {
        QQuickWindow window;
        QVERIFY(QAccessible::queryAccessibleInterface(&window));
    }

    void answersWithNoDisplay_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<QString>("answer");
        const QString version = QStringLiteral("early-command-line 1.2.3\n");
        const QString help = QStringLiteral("A test program");
        QTest::newRow("version") << QStringList{QStringLiteral("--version")} << version;
        QTest::newRow("help") << QStringList{QStringLiteral("--help")} << help;
        QTest::newRow("help-all") << QStringList{QStringLiteral("--help-all")} << help;
        QTest::newRow("unknown option") << QStringList{QStringLiteral("--unknown"), QStringLiteral("--version")}
                                        << version;
    }

    void answersWithNoDisplay()
    {
        QFETCH(const QStringList, arguments);
        QFETCH(const QString, answer);
        QProcess process;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        // A QGuiApplication would abort with this platform.
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("none-such"));
        process.setProcessEnvironment(environment);
        process.start(QCoreApplication::applicationFilePath(), arguments);
        QVERIFY(process.waitForFinished());
        QCOMPARE(process.exitStatus(), QProcess::NormalExit);
        QCOMPARE(process.exitCode(), 0);
        const QString output = QString::fromLocal8Bit(process.readAllStandardOutput());
        QVERIFY2(output.contains(answer), qPrintable(output));
    }

    /// The parser knows which options take a value.
    void aValueIsNotAnOption()
    {
        QByteArray name("test");
        QByteArray option("--log-file");
        QByteArray value("--version");
        char* arguments[] = {name.data(), option.data(), value.data(), nullptr};
        int count = 3;
        bool prepared = false;
        PlasmaZones::answerCommandLine(
            count, arguments,
            [](QCommandLineParser& parser) {
                parser.addVersionOption();
                parser.addOption({QStringLiteral("log-file"), QString(), QStringLiteral("file")});
                parser.addHelpOption();
            },
            [&prepared](QCoreApplication&) {
                prepared = true;
            });
        QVERIFY(!prepared);
    }
};

int main(int argc, char** argv)
{
    PlasmaZones::answerCommandLine(
        argc, argv,
        [](QCommandLineParser& parser) {
            parser.setApplicationDescription(QStringLiteral("A test program"));
            parser.addHelpOption();
            parser.addVersionOption();
        },
        [](QCoreApplication&) {
            QCoreApplication::setApplicationName(QStringLiteral("early-command-line"));
            QCoreApplication::setApplicationVersion(QStringLiteral("1.2.3"));
        });
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    TestEarlyCommandLine test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_early_command_line.moc"
