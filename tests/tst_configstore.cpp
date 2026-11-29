#include "configstore.h"
#include "hotkeymanager.h"

#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QtTest>

class TestConfigStore : public QObject {
    Q_OBJECT

private slots:
    void defaultConfigHasExplainTask() {
        const AppConfig config = ConfigStore::defaultConfig();
        QCOMPARE(config.settings.hotkey, QStringLiteral("Ctrl+Shift+Space"));
        QCOMPARE(config.settings.maxChars, 10000);
        QCOMPARE(config.tasks.size(), 1);
        QVERIFY(config.tasks.first().name.endsWith(QStringLiteral("Explain")));
        QVERIFY(!config.tasks.first().insertMode);
    }

    void roundTripPreservesAllFields() {
        AppConfig config;
        config.settings.apiEndpoint = QStringLiteral("https://host/v1");
        config.settings.modelName = QStringLiteral("model-a");
        config.settings.apiKey = QStringLiteral("key");
        config.settings.proxy = QStringLiteral("socks5://p:1080");
        config.settings.hotkey = QStringLiteral("Alt+Q");
        config.settings.maxChars = 5000;
        config.settings.modelParameters = QJsonObject{{"verbosity", "high"}, {"top_p", 0.9}};
        config.settings.chatFonts.messageFamily = QStringLiteral("Arial");
        config.settings.chatFonts.codeFamily = QStringLiteral("Courier New");

        TaskDefinition task;
        task.name = QStringLiteral("Translate");
        task.prompt = QStringLiteral("Translate to English");
        task.modelName = QStringLiteral("model-b");
        task.hotkey = QStringLiteral("Ctrl+Alt+T");
        task.showInMenu = false;
        task.insertMode = false;
        task.waitForQuestion = true;
        task.maxTokens = 1234;
        task.temperature = 1.5;
        task.responseWidth = 800;
        task.responseHeight = 500;
        task.responseZoom = -3;
        task.modelParameters = QJsonObject{{"reasoning", QJsonObject{{"effort", "low"}}}, {"top_k", 20}};
        config.tasks = {task, TaskDefinition()};

        bool ok = false;
        const AppConfig loaded = ConfigStore::fromJson(ConfigStore::toJson(config), &ok);
        QVERIFY(ok);
        QCOMPARE(loaded.settings.apiEndpoint, config.settings.apiEndpoint);
        QCOMPARE(loaded.settings.modelName, config.settings.modelName);
        QCOMPARE(loaded.settings.apiKey, config.settings.apiKey);
        QCOMPARE(loaded.settings.proxy, config.settings.proxy);
        QCOMPARE(loaded.settings.hotkey, config.settings.hotkey);
        QCOMPARE(loaded.settings.maxChars, config.settings.maxChars);
        QCOMPARE(loaded.settings.modelParameters, config.settings.modelParameters);
        QCOMPARE(loaded.settings.chatFonts.messageFamily, config.settings.chatFonts.messageFamily);
        QCOMPARE(loaded.settings.chatFonts.codeFamily, config.settings.chatFonts.codeFamily);

        QCOMPARE(loaded.tasks.size(), 2);
        const TaskDefinition &first = loaded.tasks.first();
        QCOMPARE(first.name, task.name);
        QCOMPARE(first.prompt, task.prompt);
        QCOMPARE(first.modelName, task.modelName);
        QCOMPARE(first.hotkey, task.hotkey);
        QCOMPARE(first.showInMenu, task.showInMenu);
        QCOMPARE(first.insertMode, task.insertMode);
        QCOMPARE(first.waitForQuestion, task.waitForQuestion);
        QCOMPARE(first.maxTokens, task.maxTokens);
        QCOMPARE(first.temperature, task.temperature);
        QCOMPARE(first.responseWidth, task.responseWidth);
        QCOMPARE(first.responseHeight, task.responseHeight);
        QCOMPARE(first.responseZoom, task.responseZoom);
        QCOMPARE(first.modelParameters, task.modelParameters);
        QVERIFY(loaded.tasks.at(1).modelName.isEmpty());
    }

    void fromJsonSanitizesValues() {
        const QJsonObject task{
            {"modelName", "Default"},
            {"maxTokens", -5},
            {"temperature", 9.0},
            {"responseWidth", 0},
            {"responseHeight", -1},
            {"responseZoom", 500},
            {"modelParameters", QJsonObject{{"unknown", 1}, {"top_p", "not a number"}, {"verbosity", "low"}}}
        };
        const QJsonObject root{
            {"settings", QJsonObject{{"modelName", "Default"}, {"maxChars", -10}}},
            {"tasks", QJsonArray{task, "not an object"}}
        };
        bool ok = false;
        const AppConfig config = ConfigStore::fromJson(QJsonDocument(root), &ok);
        QVERIFY(ok);
        QVERIFY(config.settings.modelName.isEmpty());
        QCOMPARE(config.settings.maxChars, 0);
        QCOMPARE(config.tasks.size(), 1);
        const TaskDefinition &loaded = config.tasks.first();
        QVERIFY(loaded.modelName.isEmpty());
        QCOMPARE(loaded.maxTokens, TaskDefinition().maxTokens);
        QCOMPARE(loaded.temperature, 2.0);
        QCOMPARE(loaded.responseWidth, TaskDefinition().responseWidth);
        QCOMPARE(loaded.responseHeight, TaskDefinition().responseHeight);
        QCOMPARE(loaded.responseZoom, TaskDefinition::MaxResponseZoom);
        QCOMPARE(loaded.modelParameters, (QJsonObject{{"verbosity", "low"}}));
        QVERIFY(loaded.showInMenu);
        QVERIFY(loaded.insertMode);
        QVERIFY(!loaded.waitForQuestion);
    }

    void apiKeyIsEncryptedInConfigButPlainInExport() {
        AppConfig config = ConfigStore::defaultConfig();
        config.settings.apiKey = QStringLiteral("sk-secret-value");

        const QJsonObject stored = ConfigStore::toJson(config).object().value("settings").toObject();
        QVERIFY(!stored.contains("apiKey"));
        QVERIFY(!stored.value("apiKeyProtected").toString().isEmpty());
        QVERIFY(!QJsonDocument(stored).toJson().contains("sk-secret-value"));
        bool ok = false;
        QCOMPARE(ConfigStore::fromJson(ConfigStore::toJson(config), &ok).settings.apiKey,
                 QStringLiteral("sk-secret-value"));
        QVERIFY(ok);

        const QJsonObject exported = ConfigStore::toJson(config, ConfigStore::SecretStorage::Portable)
                                         .object().value("settings").toObject();
        QCOMPARE(exported.value("apiKey").toString(), QStringLiteral("sk-secret-value"));
        QVERIFY(!exported.contains("apiKeyProtected"));
        QCOMPARE(ConfigStore::fromJson(QJsonDocument(QJsonObject{{"settings", exported}})).settings.apiKey,
                 QStringLiteral("sk-secret-value"));
    }

    void apiKeyFallsBackWhenProtectedBlobIsUnreadable() {
        // Например, файл скопирован с другого компьютера: DPAPI-блоб не расшифровывается.
        const QJsonObject settings{{"apiKeyProtected", QStringLiteral("bm90IGEgYmxvYg==")}, {"apiKey", "legacy"}};
        QCOMPARE(ConfigStore::fromJson(QJsonDocument(QJsonObject{{"settings", settings}})).settings.apiKey,
                 QStringLiteral("legacy"));
        const QJsonObject onlyBroken{{"apiKeyProtected", QStringLiteral("bm90IGEgYmxvYg==")}};
        QVERIFY(ConfigStore::fromJson(QJsonDocument(QJsonObject{{"settings", onlyBroken}})).settings.apiKey.isEmpty());
        // Пустой ключ не шифруется.
        AppConfig config;
        QCOMPARE(ConfigStore::toJson(config).object().value("settings").toObject().value("apiKey").toString(),
                 QString());
    }

    void fromJsonRejectsNonObject() {
        bool ok = true;
        ConfigStore::fromJson(QJsonDocument(QJsonArray{1, 2}), &ok);
        QVERIFY(!ok);
        ConfigStore::fromJson(QJsonDocument(), &ok);
        QVERIFY(!ok);
    }

    void saveAndLoadFile() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("config.json"));
        AppConfig config = ConfigStore::defaultConfig();
        config.settings.apiKey = QStringLiteral("saved-key");
        QVERIFY(ConfigStore::saveToFile(path, config));

        AppConfig loaded;
        QVERIFY(ConfigStore::loadFromFile(path, &loaded));
        QCOMPARE(loaded.settings.apiKey, QStringLiteral("saved-key"));
        QCOMPARE(loaded.tasks.size(), 1);
    }

    void loadRejectsCorruptOrMissingFile() {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("broken.json"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"settings\": {");
        file.close();

        AppConfig config = ConfigStore::defaultConfig();
        QVERIFY(!ConfigStore::loadFromFile(path, &config));
        QCOMPARE(config.tasks.size(), 1); // не изменен при ошибке
        QVERIFY(!ConfigStore::loadFromFile(dir.filePath(QStringLiteral("missing.json")), &config));
        QVERIFY(!ConfigStore::loadFromFile(path, nullptr));
        QVERIFY(!ConfigStore::saveToFile(QString(), config));
    }

    void hotkeyCodeParsing_data() {
        QTest::addColumn<QString>("sequence");
        QTest::addColumn<uint>("code");

        QTest::newRow("default") << "Ctrl+Shift+Space" << uint(((MOD_CONTROL | MOD_SHIFT) << 16) | VK_SPACE);
        QTest::newRow("case and spaces") << " ctrl + alt + f5 " << uint(((MOD_CONTROL | MOD_ALT) << 16) | VK_F5);
        QTest::newRow("meta alias") << "Meta+A" << uint((MOD_WIN << 16) | 'A');
        QTest::newRow("named key") << "Shift+Page Down" << uint((MOD_SHIFT << 16) | VK_NEXT);
        QTest::newRow("escape alias") << "Ctrl+Escape" << uint((MOD_CONTROL << 16) | VK_ESCAPE);
        QTest::newRow("digit") << "Alt+1" << uint((MOD_ALT << 16) | '1');
        QTest::newRow("no modifiers") << "F12" << uint(VK_F12);
        QTest::newRow("unknown modifier") << "Hyper+A" << 0u;
        QTest::newRow("unknown key") << "Ctrl+Foo" << 0u;
        QTest::newRow("F25") << "F25" << 0u;
        QTest::newRow("empty") << "" << 0u;
    }

    void hotkeyCodeParsing() {
        QFETCH(QString, sequence);
        QFETCH(uint, code);
        QCOMPARE(uint(HotkeyManager::hotkeyCode(sequence)), code);
    }
};

QTEST_GUILESS_MAIN(TestConfigStore)
#include "tst_configstore.moc"
