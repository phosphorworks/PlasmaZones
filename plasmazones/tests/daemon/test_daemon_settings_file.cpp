// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// A mistake in config.json or rules.json: what the daemon then uses, and the notification about it. The test plays the
// notification server on its private bus.

#include "FakePhysicalScreenSource.h"

#include "config/configmigration.h"
#include "host/settingsfilenotification.h"

#include <PhosphorEngineRules/ContextRuleBridge.h>
#include <PhosphorEngineRules/MatchFields.h>
#include <PhosphorEngineRules/Registration.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/EngineRuntime.h>
#include <PhosphorEngineRuntime/RuleService.h>
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorFsLoader/SettingsFile.h>
#include <PhosphorLayer/ILayerShellTransport.h>
#include <PhosphorRules/FieldRegistry.h>
#include <PhosphorRules/Rule.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorRules/RuleSet.h>
#include <PhosphorZones/LayoutRegistry.h>

#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <QVariantMap>

#include <memory>

#include <unistd.h>

namespace {

using PhosphorEngineRuntime::ConfigDefaults;
using PhosphorEngineRuntime::EngineRuntime;
using PhosphorEngineRuntime::Settings;
using PlasmaZones::ConfigMigration;
using PlasmaZones::SettingsFileNotification;

const QString kService = QStringLiteral("org.freedesktop.Notifications");
const QString kPath = QStringLiteral("/org/freedesktop/Notifications");
const QString kPeer = QStringLiteral("notification-server");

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

bool writeAtomic(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

QJsonObject readObject(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

/// @p root with @p value at the dotted path @p group and the name @p key.
QJsonObject with(QJsonObject root, const QStringList& group, const QString& key, const QJsonValue& value)
{
    if (group.isEmpty()) {
        root.insert(key, value);
    } else {
        root.insert(group.first(), with(root.value(group.first()).toObject(), group.mid(1), key, value));
    }
    return root;
}

QByteArray bytes(const QJsonObject& object)
{
    return QJsonDocument(object).toJson();
}

QByteArray readBytes(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QJsonObject withThreshold(const QJsonObject& root, const QJsonValue& threshold)
{
    return with(root, ConfigDefaults::snappingGapsGroup().split(QLatin1Char('.')),
                ConfigDefaults::adjacentThresholdKey(), threshold);
}

QJsonValue thresholdIn(const QString& path)
{
    QJsonValue entry = readObject(path);
    for (const QString& name : ConfigDefaults::snappingGapsGroup().split(QLatin1Char('.'))) {
        entry = entry.toObject().value(name);
    }
    return entry.toObject().value(ConfigDefaults::adjacentThresholdKey());
}

/// The start of the message about a wrong threshold.
QString thresholdMistake()
{
    return QStringLiteral("config.json: %1.%2 must be a whole number from %3 to %4.")
        .arg(ConfigDefaults::snappingGapsGroup(), ConfigDefaults::adjacentThresholdKey())
        .arg(ConfigDefaults::adjacentThresholdMin())
        .arg(ConfigDefaults::adjacentThresholdMax());
}

PhosphorRules::Rule ruleNamed(const QString& name, int priority)
{
    return PhosphorEngineRules::ContextRuleBridge::makeAssignmentRule(
        name, name, 0, QString(), QStringLiteral("snapping"), QUuid::createUuid().toString(), QString(), priority,
        QString());
}

/// @p rule as the user wrote it with a priority that is no number.
QJsonObject withWrongPriority(const PhosphorRules::Rule& rule)
{
    QJsonObject object = rule.toJson();
    object.insert(QStringLiteral("priority"), QStringLiteral("high"));
    return object;
}

QByteArray rulesFile(const QJsonArray& rules)
{
    return bytes(
        {{QStringLiteral("_version"), PhosphorRules::RuleSet::SchemaVersion}, {QStringLiteral("rules"), rules}});
}

/// The body of the notification about the wrong priority of the rule @p name.
QString priorityMistake(const QString& name, const QString& outcome)
{
    return QStringLiteral("rules.json: in the rule \"%1\", priority must be a whole number. %2")
        .arg(name, outcome)
        .toHtmlEscaped();
}

} // namespace

class NotificationServer : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    QStringList titles;
    QStringList texts;

public Q_SLOTS:
    uint Notify(const QString& app, uint replaces, const QString& icon, const QString& summary, const QString& body,
                const QStringList& actions, const QVariantMap& hints, int timeout)
    {
        Q_UNUSED(app)
        Q_UNUSED(replaces)
        Q_UNUSED(icon)
        Q_UNUSED(actions)
        Q_UNUSED(hints)
        Q_UNUSED(timeout)
        titles.append(summary);
        texts.append(body);
        return static_cast<uint>(texts.size());
    }
};

class TestDaemonSettingsFile : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_home;
    std::unique_ptr<NotificationServer> m_server;
    std::unique_ptr<EngineRuntime> m_runtime;
    std::unique_ptr<SettingsFileNotification> m_notification;

    /// As the daemon does it.
    bool startRuntime(bool locked = false)
    {
        EngineRuntime::Platform platform;
        platform.layerShell = std::make_unique<StubLayerShellTransport>();
        auto screens = std::make_unique<PhosphorScreens::FakePhysicalScreenSource>();
        screens->addScreen(QStringLiteral("DP-1"), QRect(0, 0, 2560, 1440), QStringLiteral("Acme:DisplayA:1001"));
        platform.physicalScreens = std::move(screens);
        platform.useGeometrySensors = false;
        m_runtime = std::make_unique<EngineRuntime>(std::move(platform));
        m_runtime->setConfigWatchDebounceForTest(20);
        m_notification = std::make_unique<SettingsFileNotification>(*m_runtime);
        m_notification->show(ConfigMigration::takeFileMessages());
        if (ConfigMigration::takeFailedConversion()) {
            m_notification->showFailedConversion();
        }
        m_notification->setSessionLocked(locked);
        if (!m_runtime->init()) {
            return false;
        }
        m_runtime->start();
        return true;
    }

    /// The file has a threshold of 24 and a frame rate of 45, and the runtime uses them.
    void startWithGoodFile()
    {
        {
            Settings writer;
            writer.setAdjacentThreshold(24);
            writer.setShaderFrameRate(45);
            QVERIFY(writer.save());
        }
        QVERIFY(startRuntime());
        QCOMPARE(m_runtime->settings()->adjacentThreshold(), 24);
        QCOMPARE(m_runtime->settings()->shaderFrameRate(), 45);
    }

    /// Gives a notification that is on its way the time to come.
    static void settle()
    {
        QTest::qWait(1500);
    }

    static QStringList faultyTexts()
    {
        return {QStringLiteral("{ not json"), QString(), QStringLiteral("[]")};
    }

private Q_SLOTS:
    void initTestCase()
    {
        PhosphorEngineRules::registerAllActions(PhosphorRules::ActionRegistry::instance());
        PhosphorEngineRules::registerPlacementFields(PhosphorRules::FieldRegistry::instance());
    }

    void init()
    {
        m_home = std::make_unique<QTemporaryDir>();
        QVERIFY(m_home->isValid());
        for (const char* const name : {"XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME", "XDG_CACHE_HOME"}) {
            qputenv(name, m_home->filePath(QString::fromLatin1(name)).toUtf8());
        }
        ConfigMigration::resetMigrationGuardForTesting();
        ConfigMigration::setCorruptConfigHandling(ConfigMigration::CorruptConfigHandling::Quarantine);
        ConfigMigration::takeFileMessages();
        m_server = std::make_unique<NotificationServer>();
        QDBusConnection peer = QDBusConnection::connectToBus(QDBusConnection::SessionBus, kPeer);
        QVERIFY(peer.isConnected());
        QVERIFY(peer.registerObject(kPath, m_server.get(), QDBusConnection::ExportAllSlots));
        QVERIFY(peer.registerService(kService));
    }

    void cleanup()
    {
        if (m_runtime) {
            m_runtime->stop();
        }
        m_notification.reset();
        m_runtime.reset();
        QDBusConnection(kPeer).unregisterService(kService);
        QDBusConnection::disconnectFromBus(kPeer);
        m_server.reset();
    }

    void aWrongValue_data()
    {
        QTest::addColumn<QJsonValue>("threshold");
        QTest::newRow("text") << QJsonValue(QStringLiteral("wide"));
        QTest::newRow("too large") << QJsonValue(1000000);
        QTest::newRow("too small") << QJsonValue(-5);
        QTest::newRow("a list") << QJsonValue(QJsonArray{1});
        QTest::newRow("null") << QJsonValue(QJsonValue::Null);
    }

    void aWrongValue()
    {
        QFETCH(QJsonValue, threshold);
        startWithGoodFile();
        Settings* const settings = m_runtime->settings();
        const QString path = settings->configFilePath();
        const QJsonObject edited =
            with(withThreshold(readObject(path), threshold), ConfigDefaults::shadersGroup().split(QLatin1Char('.')),
                 ConfigDefaults::frameRateKey(), 60);
        QVERIFY(writeAtomic(path, bytes(edited)));
        QTRY_COMPARE(settings->shaderFrameRate(), 60);
        QCOMPARE(settings->adjacentThreshold(), 24);
        QTRY_COMPARE(m_server->texts, QStringList(thresholdMistake() + QStringLiteral(" Keeping the current value.")));
        QCOMPARE(m_server->titles, QStringList(PhosphorFsLoader::settingsFileMessageTitle()));

        // A save of the daemon for another reason leaves the entry as the user wrote it, with no second message.
        settings->setShaderFrameRate(30);
        QVERIFY(settings->save());
        QCOMPARE(thresholdIn(path), threshold);
        settle();
        QCOMPARE(m_server->texts.size(), 1);
    }

    void aWrongValueAtTheStart()
    {
        startWithGoodFile();
        const QString path = m_runtime->settings()->configFilePath();
        const QJsonObject good = readObject(path);
        cleanup();
        init();
        const QString freshPath = ConfigDefaults::configFilePath();
        QVERIFY(writeAtomic(freshPath, bytes(withThreshold(good, 1000000))));
        QVERIFY(ConfigMigration::ensureJsonConfig());
        // The file has the current version, so the value stays for the message.
        QCOMPARE(thresholdIn(freshPath), QJsonValue(1000000));
        QVERIFY(startRuntime(/*locked=*/true));
        QCOMPARE(m_runtime->settings()->adjacentThreshold(), ConfigDefaults::adjacentThreshold());
        settle();
        QCOMPARE(m_server->texts, QStringList());
        m_notification->setSessionLocked(false);
        QTRY_COMPARE(m_server->texts, QStringList(thresholdMistake() + QStringLiteral(" Using the default.")));
    }

    void aMistakeThatIsGoneAtTheUnlockGivesNoMessage()
    {
        startWithGoodFile();
        const QString path = m_runtime->settings()->configFilePath();
        const QJsonObject good = readObject(path);
        m_notification->setSessionLocked(true);
        QVERIFY(writeAtomic(path, bytes(withThreshold(good, 1000000))));
        settle();
        QVERIFY(writeAtomic(path, bytes(withThreshold(good, 30))));
        QTRY_COMPARE(m_runtime->settings()->adjacentThreshold(), 30);
        m_notification->setSessionLocked(false);
        settle();
        QCOMPARE(m_server->texts, QStringList());
    }

    void aMistakeOfTheLockComesAfterTheUnlock()
    {
        startWithGoodFile();
        const QString path = m_runtime->settings()->configFilePath();
        m_notification->setSessionLocked(true);
        QVERIFY(writeAtomic(path, bytes(withThreshold(readObject(path), 1000000))));
        settle();
        QCOMPARE(m_server->texts, QStringList());
        m_notification->setSessionLocked(false);
        QTRY_COMPARE(m_server->texts, QStringList(thresholdMistake() + QStringLiteral(" Keeping the current value.")));
    }

    void aFaultyFileWhileItRuns_data()
    {
        QTest::addColumn<QByteArray>("text");
        for (const QString& text : faultyTexts()) {
            QTest::addRow("\"%s\"", qPrintable(text)) << text.toUtf8();
        }
    }

    void aFaultyFileWhileItRuns()
    {
        QFETCH(QByteArray, text);
        startWithGoodFile();
        Settings* const settings = m_runtime->settings();
        const QString path = settings->configFilePath();
        QVERIFY(writeAtomic(path, text));
        const QString message = PhosphorFsLoader::settingsFileMessage(
            path, PhosphorFsLoader::parseSettings(text).error(), PhosphorFsLoader::SettingsFallback::Current);
        QTRY_COMPARE(m_server->texts, QStringList(message.toHtmlEscaped()));
        QCOMPARE(settings->adjacentThreshold(), 24);
        QCOMPARE(settings->shaderFrameRate(), 45);
        // The daemon does not write over the file that the user repairs.
        settings->setShaderFrameRate(30);
        QVERIFY(!settings->save());
        QCOMPARE(readBytes(path), text);
    }

    void aRemovedFileMeansTheDefaults()
    {
        startWithGoodFile();
        QVERIFY(QFile::remove(m_runtime->settings()->configFilePath()));
        QTRY_COMPARE(m_runtime->settings()->adjacentThreshold(), ConfigDefaults::adjacentThreshold());
        settle();
        QCOMPARE(m_server->texts, QStringList());
    }

    void aFaultyFileAtTheStart_data()
    {
        QTest::addColumn<bool>("isRules");
        QTest::addColumn<QByteArray>("text");
        for (const bool isRules : {false, true}) {
            for (const QString& text : faultyTexts()) {
                QTest::addRow("%s \"%s\"", isRules ? "rules" : "config", qPrintable(text)) << isRules << text.toUtf8();
            }
        }
    }

    /// The daemon moves the file away and tells it after the unlock.
    void aFaultyFileAtTheStart()
    {
        QFETCH(bool, isRules);
        QFETCH(QByteArray, text);
        const QString path = isRules ? ConfigDefaults::rulesFilePath() : ConfigDefaults::configFilePath();
        QVERIFY(writeAtomic(path, text));
        ConfigMigration::ensureJsonConfig();
        const QString copy = path + QStringLiteral(".corrupt.bak");
        QVERIFY(QFile::exists(copy));
        QCOMPARE(readBytes(copy), text);

        QVERIFY(startRuntime(/*locked=*/true));
        settle();
        QCOMPARE(m_server->texts, QStringList());
        m_notification->setSessionLocked(false);
        const QString message = PhosphorFsLoader::settingsFileMessage(
            path, PhosphorFsLoader::parseSettings(text).error(), PhosphorFsLoader::SettingsFallback::Defaults);
        QTRY_COMPARE(m_server->texts, QStringList(message.toHtmlEscaped()));
        settle();
        QCOMPARE(m_server->texts.size(), 1);
    }

    /// The conversion of an old config.json fails. The user gets one message, after the unlock.
    void aFailedConversionAtTheStart()
    {
        const QString path = ConfigDefaults::configFilePath();
        QVERIFY(writeAtomic(path, R"({"_version": 1, "WindowTracking": {"Last": "one"}})"));
        // The step to version 2 cannot write its file.
        QVERIFY(QDir().mkpath(ConfigDefaults::sessionFilePath()));
        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QVERIFY(startRuntime(/*locked=*/true));
        settle();
        QCOMPARE(m_server->texts, QStringList());
        m_notification->setSessionLocked(false);
        QTRY_COMPARE(m_server->titles, QStringList(QStringLiteral("Your old settings could not be converted")));
        settle();
        QCOMPARE(m_server->texts,
                 QStringList(QStringLiteral("You see the defaults, and changes are not saved. Your old settings are "
                                            "safe. Log out and log in again to try again.")));
    }

    void rulesOfAnotherVersionAtTheStart()
    {
        const QString path = ConfigDefaults::rulesFilePath();
        QVERIFY(writeAtomic(path, R"({"_version": 9999, "rules": []})"));
        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QCOMPARE(ConfigMigration::takeFileMessages(),
                 QStringList(QStringLiteral("rules.json: _version must be 4. Using the defaults.")));
        QCOMPARE(ConfigMigration::takeFileMessages(), QStringList());
    }

    /// The other rules count, and the wrong one stays in the file through the migration and the start.
    void aWrongRuleAtTheStart()
    {
        const QString path = ConfigDefaults::rulesFilePath();
        const PhosphorRules::Rule good = ruleNamed(QStringLiteral("Good"), 80);
        const QJsonObject wrong = withWrongPriority(ruleNamed(QStringLiteral("Browser"), 81));
        QVERIFY(writeAtomic(path, rulesFile({wrong, good.toJson()})));
        // The update from version 10 adds rules, so it writes the file.
        QVERIFY(writeAtomic(ConfigDefaults::configFilePath(), R"({"_version": 10})"));
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QVERIFY(readObject(path).value(QStringLiteral("rules")).toArray().size() > 2);
        QVERIFY(startRuntime());
        QTRY_COMPARE(m_server->texts,
                     QStringList(priorityMistake(QStringLiteral("Browser"), QStringLiteral("Leaving it out."))));
        QCOMPARE(m_server->titles, QStringList(PhosphorFsLoader::settingsFileMessageTitle()));
        const QList<PhosphorRules::Rule> used = m_runtime->ruleService()->rulesForEdit();
        QVERIFY(used.contains(good));
        QVERIFY(readObject(path).value(QStringLiteral("rules")).toArray().contains(QJsonValue(wrong)));
        settle();
        QCOMPARE(m_server->texts.size(), 1);
    }

    /// The settings of the layouts too. No save writes over the file, and no start moves the settings of a layout into
    /// it.
    void anEmptyFileOfTheLayoutSettingsAtTheStart()
    {
        const QString path = ConfigDefaults::layoutSettingsFilePath();
        const QUuid layoutId = QUuid::createUuid();
        const QJsonObject geometry{{QStringLiteral("x"), 0.0},
                                   {QStringLiteral("y"), 0.0},
                                   {QStringLiteral("width"), 1.0},
                                   {QStringLiteral("height"), 1.0}};
        const QJsonObject zone{{QStringLiteral("id"), QUuid::createUuid().toString()},
                               {QStringLiteral("name"), QStringLiteral("Full")},
                               {QStringLiteral("zoneNumber"), 1},
                               {QStringLiteral("relativeGeometry"), geometry}};
        QVERIFY(writeAtomic(ConfigDefaults::layoutsDirPath() + QStringLiteral("/layout.json"),
                            bytes({{QStringLiteral("id"), layoutId.toString()},
                                   {QStringLiteral("name"), QStringLiteral("Mine")},
                                   {QStringLiteral("zonePadding"), 8},
                                   {QStringLiteral("zones"), QJsonArray{zone}}})));
        QVERIFY(writeAtomic(path, {}));
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QVERIFY(startRuntime());
        const QString message = PhosphorFsLoader::settingsFileMessage(path, PhosphorFsLoader::parseSettings({}).error(),
                                                                      PhosphorFsLoader::SettingsFallback::Defaults);
        QTRY_COMPARE(m_server->texts, QStringList(message.toHtmlEscaped()));
        QVERIFY(m_runtime->layoutManager()->layoutById(layoutId));
        QVERIFY(!m_runtime->layoutManager()->setLayoutHidden(layoutId, true));
        QVERIFY(QFile::exists(path));
        QCOMPARE(readBytes(path), QByteArray());
    }

    /// One save with a rule that had a good version and with a new one gives one message for each kind.
    void wrongRulesWhileItRuns()
    {
        const QString path = ConfigDefaults::rulesFilePath();
        const PhosphorRules::Rule known = ruleNamed(QStringLiteral("Browser"), 80);
        QVERIFY(writeAtomic(path, rulesFile({known.toJson()})));
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QVERIFY(startRuntime());
        QVERIFY(m_runtime->ruleService()->rulesForEdit().contains(known));

        const QJsonObject wrong = withWrongPriority(known);
        const QJsonObject added = withWrongPriority(ruleNamed(QStringLiteral("Mail"), 81));
        QVERIFY(writeAtomic(path, rulesFile({wrong, added})));
        QTRY_COMPARE(m_server->texts.size(), 2);
        QCOMPARE(m_server->texts,
                 QStringList({priorityMistake(QStringLiteral("Browser"), QStringLiteral("Keeping the current value.")),
                              priorityMistake(QStringLiteral("Mail"), QStringLiteral("Leaving it out."))}));
        settle();
        QCOMPARE(m_server->texts.size(), 2);
        QVERIFY(m_runtime->ruleService()->rulesForEdit().contains(known));
        QCOMPARE(readObject(path).value(QStringLiteral("rules")).toArray(), (QJsonArray{wrong, added}));
    }

    /// The conversion writes no new rules in the place of a file that it cannot open.
    void rulesThatNobodyCanReadAtTheStart()
    {
        if (geteuid() == 0) {
            QSKIP("root reads each file");
        }
        const QString path = ConfigDefaults::rulesFilePath();
        const QByteArray text = rulesFile({ruleNamed(QStringLiteral("Browser"), 80).toJson()});
        QVERIFY(writeAtomic(path, text));
        QVERIFY(QFile::setPermissions(path, QFile::WriteOwner));
        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QVERIFY(startRuntime());
        QTRY_COMPARE(m_server->texts,
                     QStringList(QStringLiteral("rules.json: the file cannot be opened. Using the defaults.")));
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner));
        QCOMPARE(readBytes(path), text);
    }

    void rulesThatAreNoListAtTheStart()
    {
        const QString path = ConfigDefaults::rulesFilePath();
        const QByteArray text = R"({"_version": 4, "rules": {"a": 1}})";
        QVERIFY(writeAtomic(path, text));
        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QCOMPARE(ConfigMigration::takeFileMessages(),
                 QStringList(QStringLiteral("rules.json: rules must be a list. Using the defaults.")));
        QCOMPARE(readBytes(path + QStringLiteral(".corrupt.bak")), text);
    }

    /// The file cannot load because of its size, and not because of the wrong rule in it.
    void rulesThatAreTooLargeAtTheStart()
    {
        const QString path = ConfigDefaults::rulesFilePath();
        QByteArray text = "{\"_version\": 4, \"rules\": [1]}";
        text.append(QByteArray(9 * 1024 * 1024, ' '));
        QVERIFY(writeAtomic(path, text));
        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QCOMPARE(ConfigMigration::takeFileMessages(),
                 QStringList(QStringLiteral("rules.json: the file is too large. Using the defaults.")));
    }

    /// The daemon can run on the version from before the mistake, and a file that goes away means the defaults to it.
    void theSettingsAppLeavesAFaultyFile_data()
    {
        aFaultyFileAtTheStart_data();
    }

    void theSettingsAppLeavesAFaultyFile()
    {
        QFETCH(bool, isRules);
        QFETCH(QByteArray, text);
        ConfigMigration::setCorruptConfigHandling(ConfigMigration::CorruptConfigHandling::LeaveInPlace);
        const QString path = isRules ? ConfigDefaults::rulesFilePath() : ConfigDefaults::configFilePath();
        QVERIFY(writeAtomic(path, text));
        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QVERIFY(QFile::exists(path));
        QCOMPARE(readBytes(path), text);
        QVERIFY(!QFile::exists(path + QStringLiteral(".corrupt.bak")));
        QCOMPARE(ConfigMigration::takeFileMessages(), QStringList());
    }

    /// A wrong value in the file of an earlier version is limited as that version did it.
    void aMigrationGivesNoMessage()
    {
        const QString path = ConfigDefaults::configFilePath();
        QVERIFY(writeAtomic(path, bytes(withThreshold({{QStringLiteral("_version"), 11}}, 1000000))));
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QCOMPARE(thresholdIn(path), QJsonValue(ConfigDefaults::adjacentThresholdMax()));
        QVERIFY(startRuntime());
        QCOMPARE(m_runtime->settings()->adjacentThreshold(), ConfigDefaults::adjacentThresholdMax());
        settle();
        QCOMPARE(m_server->texts, QStringList());
    }

    /// The settings of one screen and the splits of a screen too.
    void aMigrationGivesNoMessageForAScreen()
    {
        const QString path = ConfigDefaults::configFilePath();
        const QString screen = QStringLiteral("Acme:DisplayA:1001");
        const QString split = ConfigDefaults::virtualScreenGroupPrefix() + screen;
        const QJsonObject perScreen{
            {QStringLiteral("Autotile"),
             QJsonObject{{screen, QJsonObject{{QStringLiteral("AutotileMasterCount"), 100000}}}}}};
        const QJsonObject root{{QStringLiteral("PerScreen"), perScreen},
                               {split, QJsonObject{{ConfigDefaults::virtualScreenCountKey(), 1000}}}};
        // The current version has the same entries as mistakes of the user.
        QCOMPARE(Settings().fileMistakes(root).size(), 2);
        QJsonObject old = root;
        old.insert(QStringLiteral("_version"), 11);
        QVERIFY(writeAtomic(path, bytes(old)));
        // The settings object above did the migration of this process already.
        ConfigMigration::resetMigrationGuardForTesting();
        QVERIFY(ConfigMigration::ensureJsonConfig());
        const QJsonObject migrated = readObject(path);
        QCOMPARE(Settings().fileMistakes(migrated).size(), 0);
        QCOMPARE(migrated.value(QStringLiteral("PerScreen"))
                     .toObject()
                     .value(QStringLiteral("Autotile"))
                     .toObject()
                     .value(screen)
                     .toObject()
                     .value(QStringLiteral("AutotileMasterCount")),
                 QJsonValue(ConfigDefaults::autotileMasterCountMax()));
        QVERIFY(startRuntime());
        settle();
        QCOMPARE(m_server->texts, QStringList());
    }

    /// The body of a notification is markup, and a message can hold names that the user wrote.
    void theTextIsNoMarkup()
    {
        QVERIFY(startRuntime());
        m_notification->show({QStringLiteral("rules.json: in the rule \"<b> & c\", priority must be a number.")});
        QTRY_COMPARE(m_server->texts.size(), 1);
        QCOMPARE(m_server->texts.constFirst(),
                 QStringLiteral("rules.json: in the rule &quot;&lt;b&gt; &amp; c&quot;, priority must be a number."));
    }
};

QTEST_MAIN(TestDaemonSettingsFile)
#include "test_daemon_settings_file.moc"
