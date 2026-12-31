// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// What plasmazonesctl shows of the daemon: the tables of the targets, the schemas behind docs/plasmazonesctl.md, the
// commands on a socket of the daemon, and the completion scripts in their shells.

#include "host/daemonipcserver.h"

#include "FakePhysicalScreenSource.h"

#include <PhosphorEngineRules/MatchFields.h>
#include <PhosphorEngineRules/Registration.h>
#include <PhosphorEngineRuntime/EngineRuntime.h>
#include <PhosphorIpc/IpcAccess.h>
#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorIpc/IpcSchemaFile.h>
#include <PhosphorLayer/ILayerShellTransport.h>
#include <PhosphorPlacementIpc/Names.h>
#include <PhosphorPlacementIpc/PlacementIpcHost.h>
#include <PhosphorRules/FieldRegistry.h>
#include <PhosphorRules/RuleAction.h>

#include <QDir>
#include <QFile>
#include <QFuture>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRect>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <fcntl.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <csignal>
#include <memory>
#include <vector>

namespace {

using PhosphorEngineRuntime::EngineRuntime;
using PlasmaZones::DaemonIpcServer;

const QString kScreen = QStringLiteral("Acme:DisplayA:1001");

class StubLayerShellTransport final : public PhosphorLayer::ILayerShellTransport
{
public:
    bool isSupported() const override
    {
        return false;
    }
    std::unique_ptr<PhosphorLayer::ITransportHandle> attach(QQuickWindow*,
                                                            const PhosphorLayer::TransportAttachArgs&) override
    {
        return nullptr;
    }
    CompositorLostCookie addCompositorLostCallback(CompositorLostCallback) override
    {
        return 1;
    }
    void removeCompositorLostCallback(CompositorLostCookie) override
    {
    }
};

QFuture<QString> emptyReport(int)
{
    return QtFuture::makeReadyValueFuture(QString());
}

/// plasmazonesctl as a child process. The event loop runs while the test waits, because the daemon is in this process.
class Ctl
{
public:
    Ctl(const QString& socket, const QStringList& arguments)
    {
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("PLASMAZONES_SOCKET"), socket);
        m_process.setProcessEnvironment(environment);
        QObject::connect(&m_process, &QProcess::readyReadStandardOutput, &m_process, [this]() {
            output += m_process.readAllStandardOutput();
        });
        QObject::connect(&m_process, &QProcess::readyReadStandardError, &m_process, [this]() {
            errors += m_process.readAllStandardError();
        });
        m_process.start(QStringLiteral(PLASMAZONESCTL_EXECUTABLE), arguments);
        m_process.closeWriteChannel();
    }

    /// The exit code, or -1 for a program that did not start or did not end by itself.
    int wait()
    {
        const bool ended = QTest::qWaitFor(
            [this]() {
                return m_process.state() == QProcess::NotRunning;
            },
            10000);
        if (!ended) {
            m_process.kill();
            m_process.waitForFinished();
            return -1;
        }
        const bool started = m_process.error() != QProcess::FailedToStart;
        return started && m_process.exitStatus() == QProcess::NormalExit ? m_process.exitCode() : -1;
    }

    QByteArray output;
    QByteArray errors;

private:
    QProcess m_process;
};

/// An interactive shell on a pseudo terminal.
class Terminal
{
public:
    Terminal() = default;
    Q_DISABLE_COPY_MOVE(Terminal)
    ~Terminal()
    {
        if (m_pid > 0) {
            ::kill(m_pid, SIGKILL);
            ::waitpid(m_pid, nullptr, 0);
        }
        if (m_fd >= 0) {
            ::close(m_fd);
        }
    }

    bool start(const QStringList& command, const QProcessEnvironment& environment)
    {
        // This process has threads, so the child only calls exec.
        std::vector<QByteArray> words;
        for (const QString& word : command) {
            words.push_back(QFile::encodeName(word));
        }
        std::vector<QByteArray> variables;
        for (const QString& variable : environment.toStringList()) {
            variables.push_back(QFile::encodeName(variable));
        }
        const auto pointers = [](std::vector<QByteArray>& texts) {
            std::vector<char*> all;
            for (QByteArray& text : texts) {
                all.push_back(text.data());
            }
            all.push_back(nullptr);
            return all;
        };
        const std::vector<char*> argv = pointers(words);
        const std::vector<char*> envp = pointers(variables);
        winsize size{};
        size.ws_row = 50;
        size.ws_col = 200;
        m_pid = ::forkpty(&m_fd, nullptr, nullptr, &size);
        if (m_pid == 0) {
            ::execvpe(argv.front(), argv.data(), envp.data());
            ::_exit(127);
        }
        return m_pid > 0 && ::fcntl(m_fd, F_SETFL, O_NONBLOCK) == 0;
    }

    /// Types the text, and waits until the shell shows @p expected after it.
    bool type(const QByteArray& text, const QByteArray& expected)
    {
        seen.clear();
        if (::write(m_fd, text.constData(), static_cast<std::size_t>(text.size())) != text.size()) {
            return false;
        }
        return QTest::qWaitFor(
            [this, &expected]() {
                std::array<char, 4096> buffer{};
                for (ssize_t n = 0; (n = ::read(m_fd, buffer.data(), buffer.size())) > 0;) {
                    seen.append(buffer.data(), n);
                }
                return seen.contains(expected);
            },
            15000);
    }

    QByteArray seen;

private:
    pid_t m_pid = -1;
    int m_fd = -1;
};

} // namespace

class TestPlasmaZonesCtlReference : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<EngineRuntime> m_runtime;
    std::unique_ptr<DaemonIpcServer> m_server;
    // The same targets on a router of the test, because the server gives none of its routers.
    std::unique_ptr<PhosphorPlacementIpc::PlacementIpcHost> m_host;
    std::unique_ptr<PhosphorIpc::IpcRouter> m_router;

    QString socket() const
    {
        return m_dir->filePath(QStringLiteral("pz.sock"));
    }

    /// The environment of a shell that finds plasmazonesctl and the daemon of the test.
    QProcessEnvironment shellEnvironment() const
    {
        const QString bin = m_dir->filePath(QStringLiteral("bin"));
        QDir().mkpath(bin);
        QFile::link(QStringLiteral(PLASMAZONESCTL_EXECUTABLE), bin + QStringLiteral("/plasmazonesctl"));
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("PATH"), bin + QLatin1Char(':') + environment.value(QStringLiteral("PATH")));
        environment.insert(QStringLiteral("PLASMAZONES_SOCKET"), socket());
        // No shell reads or writes the files of the user.
        for (const QString& name :
             {QStringLiteral("HOME"), QStringLiteral("ZDOTDIR"), QStringLiteral("XDG_CONFIG_HOME"),
              QStringLiteral("XDG_DATA_HOME"), QStringLiteral("XDG_CACHE_HOME")}) {
            environment.insert(name, m_dir->path());
        }
        environment.insert(QStringLiteral("TERM"), QStringLiteral("dumb"));
        environment.remove(QStringLiteral("INPUTRC"));
        return environment;
    }

private Q_SLOTS:
    void initTestCase()
    {
        PhosphorEngineRules::registerAllActions(PhosphorRules::ActionRegistry::instance());
        PhosphorEngineRules::registerPlacementFields(PhosphorRules::FieldRegistry::instance());
    }

    void init()
    {
        // A short path, because the path of a socket has a limit.
        m_dir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/pzctl-XXXXXX"));
        QVERIFY(m_dir->isValid());

        // A run without ctest has no sandbox, and must not reach the files and the sockets of the session.
        for (const char* const name :
             {"XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME", "XDG_CACHE_HOME", "XDG_RUNTIME_DIR"}) {
            const QString path = m_dir->filePath(QString::fromLatin1(name));
            QVERIFY(QDir().mkpath(path));
            QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
            qputenv(name, QFile::encodeName(path));
        }

        EngineRuntime::Platform platform;
        platform.layerShell = std::make_unique<StubLayerShellTransport>();
        auto screens = std::make_unique<PhosphorScreens::FakePhysicalScreenSource>();
        screens->addScreen(QStringLiteral("DP-1"), QRect(0, 0, 2560, 1440), kScreen);
        platform.physicalScreens = std::move(screens);
        platform.useGeometrySensors = false;
        m_runtime = std::make_unique<EngineRuntime>(std::move(platform));
        QVERIFY(m_runtime->init());
        m_runtime->start();

        // With both callbacks, as the daemon sets them, so the target `daemon` is there.
        DaemonIpcServer::Options options;
        options.roleSocketPath.clear();
        options.descriptorSocketPath.clear();
        options.appSocketPath = socket();
        options.quit = []() { };
        options.supportReport = &emptyReport;
        m_server = std::make_unique<DaemonIpcServer>(options);
        QVERIFY(m_server->start(m_runtime.get()));
        m_server->setSessionLocked(false);

        m_host = std::make_unique<PhosphorPlacementIpc::PlacementIpcHost>(
            m_runtime.get(),
            PhosphorPlacementIpc::HostOptions{.mode = PhosphorPlacementIpc::HostOptions::Mode::ExternalBridge,
                                              .quit = []() { },
                                              .supportReport = &emptyReport});
        m_router = std::make_unique<PhosphorIpc::IpcRouter>();
        QVERIFY(m_host->registerOn(*m_router));
    }

    void cleanup()
    {
        m_host.reset();
        m_router.reset();
        m_server.reset();
        if (m_runtime) {
            m_runtime->stop();
        }
        m_runtime.reset();
        m_dir.reset();
    }

    void everyFunctionAndEventHasADescription()
    {
        QCOMPARE(m_router->functionsWithoutClass(), QStringList());
        QCOMPARE(m_router->withoutDescription(), QStringList());
    }

    /// docs/plasmazonesctl.md and the man page come from this file. After a change of a function, build this test, run
    /// it with PLASMAZONES_WRITE_SCHEMAS=1 and build the target plasmazonesctl_page. Only the compositor can call the
    /// target `bridge`, so the file does not have it.
    void theSchemaFileHasEachTarget()
    {
        QList<QJsonObject> schemas;
        const QStringList targets = m_router->listTargets();
        for (const QString& target : targets) {
            if (target != PhosphorPlacementIpc::Target::Bridge) {
                schemas.append(m_router->schemaFor(target));
            }
        }
        const QString path = QStringLiteral(PLASMAZONESCTL_SCHEMAS_FILE);
        if (qEnvironmentVariableIsSet("PLASMAZONES_WRITE_SCHEMAS")) {
            const auto written = PhosphorIpc::IpcSchemaFile::write(path, schemas);
            QVERIFY2(written, qPrintable(written.error_or(QString())));
        }
        const auto same = PhosphorIpc::IpcSchemaFile::check(path, schemas);
        QVERIFY2(same, qPrintable(same.error_or(QString())));
    }

    void theProgramTalksToTheDaemon()
    {
        // The daemon has the functions of the tables, and no other ones.
        Ctl list(socket(), {QStringLiteral("list"), QStringLiteral("--all")});
        QCOMPARE(list.wait(), 0);
        QStringList listed;
        for (const QByteArray& line : list.output.trimmed().split('\n')) {
            listed.append(QString::fromUtf8(line.split(' ').first()));
        }
        QStringList described;
        const QStringList targets = m_router->listTargets();
        for (const QString& target : targets) {
            for (const PhosphorIpc::IpcFunctionInfo& function : m_router->functionInfo(target)) {
                described.append(target + QLatin1Char('.') + function.name);
            }
        }
        listed.sort();
        described.sort();
        QCOMPARE(listed, described);

        Ctl help(socket(), {QStringLiteral("help"), QStringLiteral("layouts.list")});
        QCOMPARE(help.wait(), 0);
        for (const char* const text : {"layouts.list", "algorithm", "Result"}) {
            QVERIFY2(help.output.contains(text), help.output.constData());
        }

        Ctl call(socket(),
                 {QStringLiteral("call"), QStringLiteral("screens.get"), kScreen, QStringLiteral("--field"),
                  QStringLiteral("screen")});
        QCOMPARE(call.wait(), 0);
        QCOMPARE(QString::fromUtf8(call.output).trimmed(), kScreen);

        // --initial prints the answer of the query, and the lock makes the event.
        Ctl subscribe(socket(),
                      {QStringLiteral("subscribe"), QStringLiteral("placement.statusChanged"),
                       QStringLiteral("--initial"), QStringLiteral("--count"), QStringLiteral("1")});
        QTRY_VERIFY(subscribe.output.contains("\"locked\":false"));
        m_server->setSessionLocked(true);
        QCOMPARE(subscribe.wait(), 0);
        QVERIFY2(subscribe.output.contains("\"locked\":true"), subscribe.output.constData());
    }

    void theProgramTellsTheFailureWithItsExitCode_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<int>("exitCode");
        QTest::addColumn<QByteArray>("message");
        QTest::newRow("an error of the function")
            << QStringList{QStringLiteral("call"), QStringLiteral("screens.get"), QStringLiteral("none")} << 1
            << QByteArrayLiteral("NO_SCREEN");
        QTest::newRow("a wrong command") << QStringList{QStringLiteral("call")} << 2 << QByteArrayLiteral("call");
        QTest::newRow("no daemon") << QStringList{QStringLiteral("--socket"), QStringLiteral("/nonexistent/pz.sock"),
                                                  QStringLiteral("list")}
                                   << 3 << QByteArrayLiteral("/nonexistent/pz.sock");
        QTest::newRow("no event in the time")
            << QStringList{QStringLiteral("subscribe"), QStringLiteral("rules.changed"), QStringLiteral("--count"),
                           QStringLiteral("1"),         QStringLiteral("--timeout"),     QStringLiteral("2")}
            << 4 << QByteArrayLiteral("event");
    }
    void theProgramTellsTheFailureWithItsExitCode()
    {
        QFETCH(QStringList, arguments);
        QFETCH(int, exitCode);
        QFETCH(QByteArray, message);
        Ctl ctl(socket(), arguments);
        QCOMPARE(ctl.wait(), exitCode);
        QCOMPARE(ctl.output, QByteArray());
        QVERIFY2(ctl.errors.contains(message), ctl.errors.constData());
    }

    /// Presses Tab in the shell, with the script that the build installs. The daemon then gets the call, so the whole
    /// line is right.
    void theShellCompletesALine_data()
    {
        QTest::addColumn<QStringList>("command");
        QTest::addColumn<QByteArray>("setup");
        const QByteArray scripts = QByteArrayLiteral(PLASMAZONESCTL_COMPLETIONS_DIR "/plasmazonesctl.");
        QTest::newRow("bash") << QStringList{QStringLiteral("bash"), QStringLiteral("--norc"),
                                             QStringLiteral("--noprofile"), QStringLiteral("-i")}
                              << QByteArray("PS1=; bind 'set enable-bracketed-paste off'; source '" + scripts
                                            + "bash'");
        // In a folder of $fpath, as a package installs it.
        QTest::newRow("zsh") << QStringList{QStringLiteral("zsh"), QStringLiteral("-f"), QStringLiteral("-i")}
                             << QByteArray("PROMPT=; unset zle_bracketed_paste; mkdir ~/site; cp '" + scripts
                                           + "zsh' ~/site/_plasmazonesctl; fpath=(~/site $fpath); "
                                             "autoload -U compinit; compinit -u -D");
    }
    void theShellCompletesALine()
    {
        QFETCH(QStringList, command);
        QFETCH(QByteArray, setup);
        if (QStandardPaths::findExecutable(command.first()).isEmpty()) {
            QSKIP("The shell is not installed");
        }
        if (command.first() == QLatin1StringView("bash")) {
            // A bash that is built only for scripts has no readline, and Tab is a plain character there.
            QProcess bash;
            bash.setProcessEnvironment(shellEnvironment());
            bash.start(
                command.first(),
                {QStringLiteral("--norc"), QStringLiteral("--noprofile"), QStringLiteral("-c"),
                 QStringLiteral("for name in bind complete; do "
                                "[[ $(type -t $name) == builtin ]] || { echo missing; exit; }; done; echo ready")});
            QVERIFY(bash.waitForFinished());
            const QByteArray answer = bash.readAllStandardOutput().trimmed();
            if (answer == "missing") {
                QSKIP("This bash has no line editing: it is built without readline");
            }
            QCOMPARE(answer, QByteArray("ready"));
        }
        Terminal shell;
        QVERIFY(shell.start(command, shellEnvironment()));
        // The echo of the line does not have the whole word.
        QVERIFY2(shell.type(setup + "; printf 'REA%s\\n' DY\n", "READY"), shell.seen.constData());
        QVERIFY2(shell.type("plasmazonesctl lay\t", "outs"), shell.seen.constData());
        QVERIFY2(shell.type("li\t", "st"), shell.seen.constData());
        QVERIFY2(shell.type("alg\t", "orithm"), shell.seen.constData());
        QVERIFY2(shell.type("--quiet; printf 'exit=%s\\n' $?\n", "exit=0"), shell.seen.constData());
    }

    /// fish completes a line without a terminal.
    void fishCompletesALine()
    {
        if (QStandardPaths::findExecutable(QStringLiteral("fish")).isEmpty()) {
            QSKIP("fish is not installed");
        }
        // Each fish makes files in its home, so also the first one gets the one of the test.
        const auto fish = [this](const QString& script, const QString& line) {
            QProcess process;
            QProcessEnvironment environment = shellEnvironment();
            environment.insert(QStringLiteral("COMPLETED_LINE"), line);
            process.setProcessEnvironment(environment);
            QSignalSpy finished(&process, &QProcess::finished);
            process.start(QStringLiteral("fish"), {QStringLiteral("--no-config"), QStringLiteral("-c"), script});
            if (!process.waitForStarted() || !finished.wait(20000)) {
                return QByteArray("fish did not end");
            }
            return QByteArray(process.readAllStandardError() + process.readAllStandardOutput());
        };
        // The script needs "commandline -x" of fish 4.
        const QByteArray version = fish(QStringLiteral("echo $version"), QString());
        QVERIFY2(version.contains('.'), version.constData());
        if (version.split('.').first().toInt() < 4) {
            QSKIP("fish is older than version 4");
        }
        const auto complete = [&fish](const QString& line) {
            return fish(QStringLiteral("source '" PLASMAZONESCTL_COMPLETIONS_DIR
                                       "/plasmazonesctl.fish'; complete -C \"$COMPLETED_LINE\""),
                        line)
                .split('\t')
                .first();
        };
        QCOMPARE(complete(QStringLiteral("plasmazonesctl lay")), QByteArray("layouts"));
        QCOMPARE(complete(QStringLiteral("plasmazonesctl layouts li")), QByteArray("list"));
        QCOMPARE(complete(QStringLiteral("plasmazonesctl layouts list alg")).trimmed(), QByteArray("algorithm"));
    }
};

QTEST_MAIN(TestPlasmaZonesCtlReference)
#include "test_plasmazonesctl_reference.moc"
