#include "configstore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>

#include <windows.h>
#include <dpapi.h>

namespace {
constexpr int kFormatVersion = 2;
constexpr const char kDefaultModelName[] = "Default";
constexpr const char kOpenAiCompatibleType[] = "openai-compatible";
// Дополнительная энтропия DPAPI: другие программы того же пользователя не расшифруют ключ
// простым вызовом CryptUnprotectData без знания этой строки.
constexpr char kSecretEntropy[] = "DesktopLLMHelper.apiKey.v1";

QByteArray protectSecret(const QString &secret) {
    const QByteArray plain = secret.toUtf8();
    DATA_BLOB input{static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE *>(const_cast<char *>(plain.data()))};
    DATA_BLOB entropy{static_cast<DWORD>(sizeof(kSecretEntropy) - 1),
                      reinterpret_cast<BYTE *>(const_cast<char *>(kSecretEntropy))};
    DATA_BLOB output{};
    if (!CryptProtectData(&input, L"DesktopLLMHelper API key", &entropy, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &output)) {
        return QByteArray();
    }
    const QByteArray result(reinterpret_cast<const char *>(output.pbData), static_cast<qsizetype>(output.cbData));
    LocalFree(output.pbData);
    return result;
}

bool unprotectSecret(const QByteArray &protectedData, QString *secret) {
    DATA_BLOB input{static_cast<DWORD>(protectedData.size()),
                    reinterpret_cast<BYTE *>(const_cast<char *>(protectedData.data()))};
    DATA_BLOB entropy{static_cast<DWORD>(sizeof(kSecretEntropy) - 1),
                      reinterpret_cast<BYTE *>(const_cast<char *>(kSecretEntropy))};
    DATA_BLOB output{};
    if (!CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output))
        return false;
    *secret = QString::fromUtf8(reinterpret_cast<const char *>(output.pbData), static_cast<qsizetype>(output.cbData));
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return true;
}

// Зашифрованный ключ имеет приоритет; открытый поддерживается для старых файлов и экспорта.
// Ключ, зашифрованный другим пользователем или на другом компьютере, не расшифруется:
// тогда он остается пустым, и пользователь вводит его заново.
QString apiKeyFromJson(const QJsonObject &obj) {
    QString key;
    const QString protectedKey = obj.value("apiKeyProtected").toString();
    if (protectedKey.isEmpty() || !unprotectSecret(QByteArray::fromBase64(protectedKey.toLatin1()), &key))
        key = obj.value("apiKey").toString();
    return key;
}

void apiKeyToJson(const QString &key, ConfigStore::SecretStorage storage, QJsonObject *obj) {
    const QByteArray protectedKey = storage == ConfigStore::SecretStorage::Protected && !key.isEmpty()
        ? protectSecret(key) : QByteArray();
    if (!protectedKey.isEmpty())
        obj->insert("apiKeyProtected", QString::fromLatin1(protectedKey.toBase64()));
    else
        obj->insert("apiKey", key);
}

QString normalizeModelName(const QString &value) {
    const QString trimmed = value.trimmed();
    if (trimmed == QLatin1String(kDefaultModelName))
        return QString();
    return trimmed;
}

QJsonObject modelParametersFromJson(const QJsonObject &obj) {
    QJsonObject parameters;

    const QJsonObject saved = obj.value("modelParameters").toObject();
    const QJsonValue effort = saved.value("reasoning").toObject().value("effort");
    if (effort.isString())
        parameters.insert("reasoning", QJsonObject{{"effort", effort}});
    else if (saved.value("reasoning_effort").isString())
        parameters.insert("reasoning_effort", saved.value("reasoning_effort"));
    if (saved.value("verbosity").isString())
        parameters.insert("verbosity", saved.value("verbosity"));
    for (const auto *key : {"top_p", "top_k"}) {
        if (saved.value(key).isDouble())
            parameters.insert(key, saved.value(key));
    }
    return parameters;
}

int maxTokensFromJson(const QJsonObject &obj) {
    const int maxTokens = obj.value("maxTokens").toInt(ModelSetup::DefaultMaxTokens);
    return maxTokens > 0 ? maxTokens : ModelSetup::DefaultMaxTokens;
}

double temperatureFromJson(const QJsonObject &obj) {
    return qBound(0.0, obj.value("temperature").toDouble(ModelSetup::DefaultTemperature), 2.0);
}

ModelSetup modelSetupFromJson(const QJsonObject &obj) {
    ModelSetup setup;
    setup.providerId = obj.value("provider").toString();
    setup.modelName = normalizeModelName(obj.value("modelName").toString());
    setup.maxTokens = maxTokensFromJson(obj);
    setup.temperature = temperatureFromJson(obj);
    setup.modelParameters = modelParametersFromJson(obj);
    return setup;
}

QJsonObject modelSetupToJson(const ModelSetup &setup) {
    QJsonObject obj{
        {"provider", setup.providerId},
        {"modelName", setup.modelName},
        {"maxTokens", setup.maxTokens},
        {"temperature", setup.temperature}
    };
    if (!setup.modelParameters.isEmpty())
        obj.insert("modelParameters", setup.modelParameters);
    return obj;
}

ProviderDefinition providerFromJson(const QJsonObject &obj) {
    ProviderDefinition provider;
    provider.id = obj.value("id").toString();
    provider.name = obj.value("name").toString().trimmed();
    // Неизвестный тип (файл из более новой версии) читается как OpenAI-совместимый.
    provider.type = ProviderType::OpenAiCompatible;
    provider.apiEndpoint = obj.value("apiEndpoint").toString();
    provider.apiKey = apiKeyFromJson(obj);
    provider.proxy = obj.value("proxy").toString();
    return provider;
}

QJsonObject providerToJson(const ProviderDefinition &provider, ConfigStore::SecretStorage storage) {
    QJsonObject obj{
        {"id", provider.id},
        {"name", provider.name},
        {"type", kOpenAiCompatibleType},
        {"apiEndpoint", provider.apiEndpoint},
        {"proxy", provider.proxy}
    };
    apiKeyToJson(provider.apiKey, storage, &obj);
    return obj;
}

void readTaskCommon(const QJsonObject &obj, TaskDefinition *task) {
    task->name = obj.value("name").toString();
    task->prompt = obj.value("prompt").toString();
    task->hotkey = obj.value("hotkey").toString();
    task->showInMenu = obj.value("showInMenu").toBool(true);
    task->insertMode = obj.value("insert").toBool(true);
    task->waitForQuestion = obj.value("waitForQuestion").toBool(false);
    const TaskDefinition defaults;
    const int width = obj.value("responseWidth").toInt(defaults.responseWidth);
    const int height = obj.value("responseHeight").toInt(defaults.responseHeight);
    task->responseWidth = width > 0 ? width : defaults.responseWidth;
    task->responseHeight = height > 0 ? height : defaults.responseHeight;
    task->responseZoom = qBound(TaskDefinition::MinResponseZoom, obj.value("responseZoom").toInt(0),
                                TaskDefinition::MaxResponseZoom);
}

TaskDefinition taskFromJson(const QJsonObject &obj) {
    TaskDefinition task;
    readTaskCommon(obj, &task);
    const QJsonValue custom = obj.value("customModel");
    task.useCustomModel = custom.isObject();
    if (task.useCustomModel)
        task.customModel = modelSetupFromJson(custom.toObject());
    return task;
}

QJsonObject taskToJson(const TaskDefinition &task) {
    QJsonObject obj{
        {"name", task.name},
        {"prompt", task.prompt},
        {"showInMenu", task.showInMenu},
        {"insert", task.insertMode},
        {"waitForQuestion", task.waitForQuestion},
        {"responseWidth", task.responseWidth},
        {"responseHeight", task.responseHeight},
        {"responseZoom", task.responseZoom}
    };
    if (!task.hotkey.isEmpty())
        obj.insert("hotkey", task.hotkey);
    if (task.useCustomModel)
        obj.insert("customModel", modelSetupToJson(task.customModel));
    return obj;
}

// Старый формат: один провайдер прямо в settings, у задачи своя модель или наследование
// модели и параметров по умолчанию. Каждая задача сохраняет прежнее поведение запросов.
AppConfig convertLegacyConfig(const QJsonObject &root) {
    const QJsonObject settings = root.value("settings").toObject();

    AppConfig config;
    ProviderDefinition provider;
    provider.id = ConfigStore::newProviderId();
    provider.apiEndpoint = settings.value("apiEndpoint").toString();
    provider.name = ConfigStore::providerNameFromUrl(provider.apiEndpoint);
    provider.apiKey = apiKeyFromJson(settings);
    provider.proxy = settings.value("proxy").toString();
    config.settings.providers.append(provider);

    const QString defaultModelName = normalizeModelName(settings.value("modelName").toString());
    const QJsonObject defaultParameters = defaultModelName.isEmpty()
        ? QJsonObject() : modelParametersFromJson(settings);

    struct LegacyTask {
        QJsonObject json;
        QString modelName;
    };
    QList<LegacyTask> legacyTasks;
    for (const QJsonValue &value : root.value("tasks").toArray()) {
        if (value.isObject()) {
            const QJsonObject obj = value.toObject();
            legacyTasks.append({obj, normalizeModelName(obj.value("modelName").toString())});
        }
    }

    ModelSetup &defaults = config.settings.defaultModel;
    defaults.providerId = provider.id;
    defaults.modelName = defaultModelName;
    defaults.modelParameters = defaultParameters;
    // Раньше токены и температура задавались только в задачах: берем их у первой задачи,
    // которая использовала модель по умолчанию.
    for (const LegacyTask &legacy : legacyTasks) {
        if (legacy.modelName.isEmpty()) {
            defaults.maxTokens = maxTokensFromJson(legacy.json);
            defaults.temperature = temperatureFromJson(legacy.json);
            break;
        }
    }

    for (const LegacyTask &legacy : legacyTasks) {
        TaskDefinition task;
        readTaskCommon(legacy.json, &task);

        ModelSetup effective;
        effective.providerId = provider.id;
        effective.maxTokens = maxTokensFromJson(legacy.json);
        effective.temperature = temperatureFromJson(legacy.json);
        const QJsonObject taskParameters = modelParametersFromJson(legacy.json);
        if (!legacy.modelName.isEmpty()) {
            effective.modelName = legacy.modelName;
            effective.modelParameters = taskParameters;
        } else if (!defaultModelName.isEmpty()) {
            // Прежнее слияние: параметры по умолчанию, поверх них параметры задачи.
            effective.modelName = defaultModelName;
            QJsonObject merged = defaultParameters;
            if (taskParameters.contains("reasoning"))
                merged.remove("reasoning_effort");
            else if (taskParameters.contains("reasoning_effort"))
                merged.remove("reasoning");
            for (auto it = taskParameters.constBegin(); it != taskParameters.constEnd(); ++it)
                merged.insert(it.key(), it.value());
            effective.modelParameters = merged;
        }

        task.useCustomModel = effective != defaults;
        if (task.useCustomModel)
            task.customModel = effective;
        config.tasks.append(task);
    }
    return config;
}

// Ссылки на несуществующих провайдеров (файл правили вручную) ведут на первого провайдера.
void normalizeProviderReferences(AppConfig *config) {
    QList<ProviderDefinition> &providers = config->settings.providers;
    QSet<QString> ids;
    for (ProviderDefinition &provider : providers) {
        if (provider.id.isEmpty() || ids.contains(provider.id))
            provider.id = ConfigStore::newProviderId();
        ids.insert(provider.id);
    }
    if (providers.isEmpty()) {
        ProviderDefinition provider;
        provider.id = ConfigStore::newProviderId();
        providers.append(provider);
        ids.insert(provider.id);
    }

    // Имена должны быть уникальными: по ним провайдер выбирается в списках.
    QSet<QString> names;
    for (ProviderDefinition &provider : providers) {
        const QString base = provider.name.isEmpty() ? QStringLiteral("Provider") : provider.name;
        QString name = base;
        for (int n = 2; names.contains(name.toLower()); ++n)
            name = QStringLiteral("%1 %2").arg(base).arg(n);
        provider.name = name;
        names.insert(name.toLower());
    }

    const QString fallback = providers.first().id;
    if (!ids.contains(config->settings.defaultModel.providerId))
        config->settings.defaultModel.providerId = fallback;
    for (TaskDefinition &task : config->tasks) {
        if (task.useCustomModel && !ids.contains(task.customModel.providerId))
            task.customModel.providerId = fallback;
    }
}
} // namespace

const ProviderDefinition *AppSettings::findProvider(const QString &id) const {
    for (const ProviderDefinition &provider : providers) {
        if (provider.id == id)
            return &provider;
    }
    return nullptr;
}

QString ConfigStore::configFilePath() {
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                              + QDir::separator()
                              + QCoreApplication::applicationName();
    QDir().mkpath(configDir);
    return configDir + QDir::separator() + "config.json";
}

QString ConfigStore::newProviderId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString ConfigStore::providerNameFromUrl(const QString &url) {
    QString text = url.trimmed();
    if (!text.contains(QLatin1String("://")))
        text.prepend(QStringLiteral("https://"));
    QString host = QUrl(text).host().toLower();
    for (const QLatin1String prefix : {QLatin1String("api."), QLatin1String("www.")}) {
        if (host.startsWith(prefix) && host.size() > prefix.size()) {
            host.remove(0, prefix.size());
            break;
        }
    }
    return host.isEmpty() ? QStringLiteral("Provider") : host;
}

AppConfig ConfigStore::defaultConfig() {
    AppConfig config;
    ProviderDefinition provider;
    provider.id = newProviderId();
    provider.name = QStringLiteral("OpenAI");
    provider.apiEndpoint = "https://api.openai.com/v1/";
    provider.apiKey = "YOUR_API_KEY_HERE";
    config.settings.providers.append(provider);
    config.settings.defaultModel.providerId = provider.id;
    config.settings.hotkey = "Ctrl+Shift+Space";
    config.settings.maxChars = 10000;

    TaskDefinition task;
    task.name = QString::fromUtf8("\xF0\x9F\xA7\xA0 Explain");
    task.prompt = "Explain the meaning of what will be written. The explanation should be brief, in 1-4 sentences.";
    task.insertMode = false;
    config.tasks.append(task);
    return config;
}

AppConfig ConfigStore::fromJson(const QJsonDocument &doc, bool *ok, bool *converted) {
    if (ok)
        *ok = false;
    if (converted)
        *converted = false;

    AppConfig config;
    if (doc.isNull() || !doc.isObject())
        return config;

    const QJsonObject root = doc.object();
    const QJsonObject settings = root.value("settings").toObject();
    const bool legacy = root.value("version").toInt(1) < kFormatVersion;
    if (legacy) {
        config = convertLegacyConfig(root);
    } else {
        for (const QJsonValue &value : settings.value("providers").toArray()) {
            if (value.isObject())
                config.settings.providers.append(providerFromJson(value.toObject()));
        }
        config.settings.defaultModel = modelSetupFromJson(settings.value("defaultModel").toObject());
        for (const QJsonValue &value : root.value("tasks").toArray()) {
            if (value.isObject())
                config.tasks.append(taskFromJson(value.toObject()));
        }
    }

    config.settings.hotkey = settings.value("hotkey").toString();
    config.settings.maxChars = qMax(0, settings.value("maxChars").toInt());
    auto &fonts = config.settings.chatFonts;
    fonts.messageFamily = settings.value("chatMessageFont").toString(fonts.messageFamily);
    fonts.codeFamily = settings.value("chatCodeFont").toString(fonts.codeFamily);
    normalizeProviderReferences(&config);

    if (ok)
        *ok = true;
    if (converted)
        *converted = legacy;
    return config;
}

QJsonDocument ConfigStore::toJson(const AppConfig &config, SecretStorage storage) {
    QJsonArray providersArray;
    for (const ProviderDefinition &provider : config.settings.providers)
        providersArray.append(providerToJson(provider, storage));

    const QJsonObject settings{
        {"providers", providersArray},
        {"defaultModel", modelSetupToJson(config.settings.defaultModel)},
        {"hotkey", config.settings.hotkey},
        {"maxChars", config.settings.maxChars},
        {"chatMessageFont", config.settings.chatFonts.messageFamily},
        {"chatCodeFont", config.settings.chatFonts.codeFamily}
    };

    QJsonArray tasksArray;
    for (const TaskDefinition &task : config.tasks)
        tasksArray.append(taskToJson(task));

    const QJsonObject root{
        {"version", kFormatVersion},
        {"settings", settings},
        {"tasks", tasksArray}
    };
    return QJsonDocument(root);
}

bool ConfigStore::loadFromFile(const QString &path, AppConfig *config, bool *converted) {
    if (converted)
        *converted = false;
    if (!config || path.trimmed().isEmpty())
        return false;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    const QByteArray payload = file.readAll();
    file.close();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return false;

    bool ok = false;
    const AppConfig parsed = fromJson(doc, &ok, converted);
    if (!ok)
        return false;

    *config = parsed;
    return true;
}

bool ConfigStore::saveToFile(const QString &path, const AppConfig &config, SecretStorage storage) {
    if (path.trimmed().isEmpty())
        return false;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;

    const QJsonDocument doc = toJson(config, storage);
    if (file.write(doc.toJson()) < 0)
        return false;

    return file.commit();
}
