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

    void defaultConfigHasOneProviderUsedByDefaultModel() {
        const AppConfig config = ConfigStore::defaultConfig();
        QCOMPARE(config.settings.providers.size(), 1);
        QVERIFY(!config.settings.providers.first().id.isEmpty());
        QCOMPARE(config.settings.defaultModel.providerId, config.settings.providers.first().id);
        QVERIFY(!config.tasks.first().useCustomModel);
    }

    void roundTripPreservesAllFields() {
        AppConfig config;
        ProviderDefinition first;
        first.id = QStringLiteral("p1");
        first.name = QStringLiteral("OpenRouter");
        first.apiEndpoint = QStringLiteral("https://host/v1");
        first.apiKey = QStringLiteral("key");
        first.proxy = QStringLiteral("socks5://p:1080");
        ProviderDefinition second;
        second.id = QStringLiteral("p2");
        second.name = QStringLiteral("Local");
        second.apiEndpoint = QStringLiteral("localhost:1234/v1");
        config.settings.providers = {first, second};
        config.settings.defaultModel.providerId = QStringLiteral("p1");
        config.settings.defaultModel.modelName = QStringLiteral("model-a");
        config.settings.defaultModel.maxTokens = 4000;
        config.settings.defaultModel.temperature = 0.3;
        config.settings.defaultModel.modelParameters = QJsonObject{{"verbosity", "high"}, {"top_p", 0.9}};
        config.settings.hotkey = QStringLiteral("Alt+Q");
        config.settings.maxChars = 5000;
        config.settings.chatFonts.messageFamily = QStringLiteral("Arial");
        config.settings.chatFonts.codeFamily = QStringLiteral("Courier New");

        TaskDefinition task;
        task.name = QStringLiteral("Translate");
        task.prompt = QStringLiteral("Translate to English");
        task.hotkey = QStringLiteral("Ctrl+Alt+T");
        task.showInMenu = false;
        task.insertMode = false;
        task.waitForQuestion = true;
        task.useCustomModel = true;
        task.customModel.providerId = QStringLiteral("p2");
        task.customModel.modelName = QStringLiteral("model-b");
        task.customModel.maxTokens = 1234;
        task.customModel.temperature = 1.5;
        task.customModel.modelParameters = QJsonObject{{"reasoning", QJsonObject{{"effort", "low"}}}, {"top_k", 20}};
        task.responseWidth = 800;
        task.responseHeight = 500;
        task.responseZoom = -3;
        config.tasks = {task, TaskDefinition()};

        bool ok = false;
        bool converted = true;
        const AppConfig loaded = ConfigStore::fromJson(ConfigStore::toJson(config), &ok, &converted);
        QVERIFY(ok);
        QVERIFY(!converted);
        QCOMPARE(loaded.settings.providers.size(), 2);
        for (int i = 0; i < 2; ++i) {
            const ProviderDefinition &expected = config.settings.providers.at(i);
            const ProviderDefinition &actual = loaded.settings.providers.at(i);
            QCOMPARE(actual.id, expected.id);
            QCOMPARE(actual.name, expected.name);
            QCOMPARE(actual.apiEndpoint, expected.apiEndpoint);
            QCOMPARE(actual.apiKey, expected.apiKey);
            QCOMPARE(actual.proxy, expected.proxy);
        }
        QVERIFY(loaded.settings.defaultModel == config.settings.defaultModel);
        QCOMPARE(loaded.settings.hotkey, config.settings.hotkey);
        QCOMPARE(loaded.settings.maxChars, config.settings.maxChars);
        QCOMPARE(loaded.settings.chatFonts.messageFamily, config.settings.chatFonts.messageFamily);
        QCOMPARE(loaded.settings.chatFonts.codeFamily, config.settings.chatFonts.codeFamily);

        QCOMPARE(loaded.tasks.size(), 2);
        const TaskDefinition &loadedTask = loaded.tasks.first();
        QCOMPARE(loadedTask.name, task.name);
        QCOMPARE(loadedTask.prompt, task.prompt);
        QCOMPARE(loadedTask.hotkey, task.hotkey);
        QCOMPARE(loadedTask.showInMenu, task.showInMenu);
        QCOMPARE(loadedTask.insertMode, task.insertMode);
        QCOMPARE(loadedTask.waitForQuestion, task.waitForQuestion);
        QVERIFY(loadedTask.useCustomModel);
        QVERIFY(loadedTask.customModel == task.customModel);
        QCOMPARE(loadedTask.responseWidth, task.responseWidth);
        QCOMPARE(loadedTask.responseHeight, task.responseHeight);
        QCOMPARE(loadedTask.responseZoom, task.responseZoom);
        QVERIFY(!loaded.tasks.at(1).useCustomModel);
    }

    void fromJsonSanitizesValues() {
        const QJsonObject model{
            {"provider", "p1"},
            {"modelName", "Default"},
            {"maxTokens", -5},
            {"temperature", 9.0},
            {"modelParameters", QJsonObject{{"unknown", 1}, {"top_p", "not a number"}, {"verbosity", "low"}}}
        };
        const QJsonObject task{
            {"responseWidth", 0},
            {"responseHeight", -1},
            {"responseZoom", 500},
            {"customModel", model}
        };
        const QJsonObject root{
            {"version", 2},
            {"settings", QJsonObject{
                {"providers", QJsonArray{QJsonObject{{"id", "p1"}, {"name", "A"}}}},
                {"defaultModel", model},
                {"maxChars", -10}}},
            {"tasks", QJsonArray{task, "not an object"}}
        };
        bool ok = false;
        const AppConfig config = ConfigStore::fromJson(QJsonDocument(root), &ok);
        QVERIFY(ok);
        QVERIFY(config.settings.defaultModel.modelName.isEmpty());
        QCOMPARE(config.settings.maxChars, 0);
        QCOMPARE(config.tasks.size(), 1);
        const TaskDefinition &loaded = config.tasks.first();
        QVERIFY(loaded.useCustomModel);
        QVERIFY(loaded.customModel.modelName.isEmpty());
        QCOMPARE(loaded.customModel.maxTokens, ModelSetup::DefaultMaxTokens);
        QCOMPARE(loaded.customModel.temperature, 2.0);
        QCOMPARE(loaded.customModel.modelParameters, (QJsonObject{{"verbosity", "low"}}));
        QCOMPARE(loaded.responseWidth, TaskDefinition().responseWidth);
        QCOMPARE(loaded.responseHeight, TaskDefinition().responseHeight);
        QCOMPARE(loaded.responseZoom, TaskDefinition::MaxResponseZoom);
        QVERIFY(loaded.showInMenu);
        QVERIFY(loaded.insertMode);
        QVERIFY(!loaded.waitForQuestion);
    }

    void fromJsonRepairsProviderReferences() {
        const QJsonObject root{
            {"version", 2},
            {"settings", QJsonObject{
                {"providers", QJsonArray{
                    QJsonObject{{"id", "p1"}, {"name", "Same"}},
                    QJsonObject{{"id", "p1"}, {"name", "same"}},
                    QJsonObject{{"name", ""}}}},
                {"defaultModel", QJsonObject{{"provider", "missing"}}}}},
            {"tasks", QJsonArray{QJsonObject{{"customModel", QJsonObject{{"provider", "gone"}}}}}}
        };
        const AppConfig config = ConfigStore::fromJson(QJsonDocument(root));
        const QList<ProviderDefinition> &providers = config.settings.providers;
        QCOMPARE(providers.size(), 3);
        QCOMPARE(providers.at(0).id, QStringLiteral("p1"));
        QVERIFY(providers.at(1).id != QStringLiteral("p1"));
        QVERIFY(!providers.at(2).id.isEmpty());
        QCOMPARE(providers.at(0).name, QStringLiteral("Same"));
        QCOMPARE(providers.at(1).name, QStringLiteral("same 2"));
        QCOMPARE(providers.at(2).name, QStringLiteral("Provider"));
        QCOMPARE(config.settings.defaultModel.providerId, QStringLiteral("p1"));
        QCOMPARE(config.tasks.first().customModel.providerId, QStringLiteral("p1"));

        const AppConfig empty = ConfigStore::fromJson(QJsonDocument(QJsonObject{{"version", 2}}));
        QCOMPARE(empty.settings.providers.size(), 1);
        QCOMPARE(empty.settings.defaultModel.providerId, empty.settings.providers.first().id);
    }

    void legacyConfigIsConverted() {
        const QJsonObject settings{
            {"apiEndpoint", "https://openrouter.ai/api/v1"},
            {"apiKey", "legacy-key"},
            {"proxy", "host:8080"},
            {"modelName", "default-model"},
            {"modelParameters", QJsonObject{{"reasoning", QJsonObject{{"effort", "low"}}}, {"verbosity", "low"}}},
            {"hotkey", "Alt+Q"},
            {"maxChars", 300}
        };
        const QJsonArray tasks{
            // Модель по умолчанию без своих параметров: задает токены и температуру по умолчанию.
            QJsonObject{{"name", "Plain"}, {"maxTokens", 3000}, {"temperature", 0.7}},
            // Та же модель, но другие токены: становится своей настройкой.
            QJsonObject{{"name", "Long"}, {"maxTokens", 9000}, {"temperature", 0.7}},
            // Свои параметры поверх параметров по умолчанию.
            QJsonObject{{"name", "Effort"}, {"maxTokens", 3000}, {"temperature", 0.7},
                        {"modelParameters", QJsonObject{{"reasoning_effort", "high"}}}},
            // Своя модель: ее параметры не смешиваются с параметрами по умолчанию.
            QJsonObject{{"name", "Own"}, {"modelName", "own-model"}, {"maxTokens", 100}, {"temperature", 1.0},
                        {"modelParameters", QJsonObject{{"top_k", 5}}}, {"hotkey", "Ctrl+1"}}
        };

        bool ok = false;
        bool converted = false;
        const AppConfig config = ConfigStore::fromJson(
            QJsonDocument(QJsonObject{{"settings", settings}, {"tasks", tasks}}), &ok, &converted);
        QVERIFY(ok);
        QVERIFY(converted);

        QCOMPARE(config.settings.providers.size(), 1);
        const ProviderDefinition &provider = config.settings.providers.first();
        QCOMPARE(provider.name, QStringLiteral("openrouter.ai"));
        QCOMPARE(provider.apiEndpoint, QStringLiteral("https://openrouter.ai/api/v1"));
        QCOMPARE(provider.apiKey, QStringLiteral("legacy-key"));
        QCOMPARE(provider.proxy, QStringLiteral("host:8080"));
        QCOMPARE(config.settings.hotkey, QStringLiteral("Alt+Q"));
        QCOMPARE(config.settings.maxChars, 300);

        const ModelSetup &defaults = config.settings.defaultModel;
        QCOMPARE(defaults.providerId, provider.id);
        QCOMPARE(defaults.modelName, QStringLiteral("default-model"));
        QCOMPARE(defaults.maxTokens, 3000);
        QCOMPARE(defaults.temperature, 0.7);
        QCOMPARE(defaults.modelParameters, settings.value("modelParameters").toObject());

        QCOMPARE(config.tasks.size(), 4);
        QVERIFY(!config.tasks.at(0).useCustomModel);

        const TaskDefinition &longTask = config.tasks.at(1);
        QVERIFY(longTask.useCustomModel);
        QCOMPARE(longTask.customModel.modelName, QStringLiteral("default-model"));
        QCOMPARE(longTask.customModel.maxTokens, 9000);
        QCOMPARE(longTask.customModel.modelParameters, defaults.modelParameters);

        const TaskDefinition &effortTask = config.tasks.at(2);
        QVERIFY(effortTask.useCustomModel);
        QCOMPARE(effortTask.customModel.modelParameters,
                 (QJsonObject{{"reasoning_effort", "high"}, {"verbosity", "low"}}));

        const TaskDefinition &ownTask = config.tasks.at(3);
        QVERIFY(ownTask.useCustomModel);
        QCOMPARE(ownTask.customModel.providerId, provider.id);
        QCOMPARE(ownTask.customModel.modelName, QStringLiteral("own-model"));
        QCOMPARE(ownTask.customModel.maxTokens, 100);
        QCOMPARE(ownTask.customModel.temperature, 1.0);
        QCOMPARE(ownTask.customModel.modelParameters, (QJsonObject{{"top_k", 5}}));
        QCOMPARE(ownTask.hotkey, QStringLiteral("Ctrl+1"));
    }

    void legacyConfigWithoutDefaultModelUsesNoParameters() {
        const QJsonObject settings{{"apiEndpoint", "localhost:1234/v1"}, {"modelName", "Default"}};
        const QJsonArray tasks{QJsonObject{{"name", "A"}, {"modelParameters", QJsonObject{{"top_p", 0.5}}}}};
        const AppConfig config = ConfigStore::fromJson(
            QJsonDocument(QJsonObject{{"settings", settings}, {"tasks", tasks}}));
        QCOMPARE(config.settings.providers.first().name, QStringLiteral("localhost"));
        QVERIFY(config.settings.defaultModel.modelName.isEmpty());
        QCOMPARE(config.settings.defaultModel.maxTokens, ModelSetup::DefaultMaxTokens);
        // Без модели старый запрос не содержал параметров: задача совпадает с настройкой по умолчанию.
        QVERIFY(!config.tasks.first().useCustomModel);
    }

    void providerNameFromUrl_data() {
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("name");
        QTest::newRow("api prefix") << "https://api.openai.com/v1" << "openai.com";
        QTest::newRow("no scheme") << "openrouter.ai/api/v1" << "openrouter.ai";
        QTest::newRow("www") << "http://www.example.com" << "example.com";
        QTest::newRow("empty") << "" << "Provider";
    }

    void providerNameFromUrl() {
        QFETCH(QString, url);
        QFETCH(QString, name);
        QCOMPARE(ConfigStore::providerNameFromUrl(url), name);
    }

    void apiKeyIsEncryptedInConfigButPlainInExport() {
        AppConfig config = ConfigStore::defaultConfig();
        config.settings.providers.first().apiKey = QStringLiteral("sk-secret-value");

        auto storedProvider = [](const QJsonDocument &doc) {
            return doc.object().value("settings").toObject().value("providers").toArray().first().toObject();
        };
        const QJsonObject stored = storedProvider(ConfigStore::toJson(config));
        QVERIFY(!stored.contains("apiKey"));
        QVERIFY(!stored.value("apiKeyProtected").toString().isEmpty());
        QVERIFY(!ConfigStore::toJson(config).toJson().contains("sk-secret-value"));
        bool ok = false;
        QCOMPARE(ConfigStore::fromJson(ConfigStore::toJson(config), &ok).settings.providers.first().apiKey,
                 QStringLiteral("sk-secret-value"));
        QVERIFY(ok);

        const QJsonDocument exportedDoc = ConfigStore::toJson(config, ConfigStore::SecretStorage::Portable);
        const QJsonObject exported = storedProvider(exportedDoc);
        QCOMPARE(exported.value("apiKey").toString(), QStringLiteral("sk-secret-value"));
        QVERIFY(!exported.contains("apiKeyProtected"));
        QCOMPARE(ConfigStore::fromJson(exportedDoc).settings.providers.first().apiKey,
                 QStringLiteral("sk-secret-value"));
    }

    void apiKeyFallsBackWhenProtectedBlobIsUnreadable() {
        // Например, файл скопирован с другого компьютера: DPAPI-блоб не расшифровывается.
        auto loadKey = [](const QJsonObject &provider) {
            const QJsonObject root{{"version", 2},
                                   {"settings", QJsonObject{{"providers", QJsonArray{provider}}}}};
            return ConfigStore::fromJson(QJsonDocument(root)).settings.providers.first().apiKey;
        };
        QCOMPARE(loadKey(QJsonObject{{"apiKeyProtected", QStringLiteral("bm90IGEgYmxvYg==")}, {"apiKey", "legacy"}}),
                 QStringLiteral("legacy"));
        QVERIFY(loadKey(QJsonObject{{"apiKeyProtected", QStringLiteral("bm90IGEgYmxvYg==")}}).isEmpty());
        // Пустой ключ не шифруется.
        AppConfig config = ConfigStore::defaultConfig();
        config.settings.providers.first().apiKey.clear();
        const QJsonObject provider = ConfigStore::toJson(config).object().value("settings").toObject()
                                         .value("providers").toArray().first().toObject();
        QCOMPARE(provider.value("apiKey").toString(), QString());
        QVERIFY(!provider.contains("apiKeyProtected"));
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
        config.settings.providers.first().apiKey = QStringLiteral("saved-key");
        QVERIFY(ConfigStore::saveToFile(path, config));

        AppConfig loaded;
        bool converted = true;
        QVERIFY(ConfigStore::loadFromFile(path, &loaded, &converted));
        QVERIFY(!converted);
        QCOMPARE(loaded.settings.providers.first().apiKey, QStringLiteral("saved-key"));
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
