#include "configstore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QStandardPaths>

#include <windows.h>
#include <dpapi.h>

namespace {
constexpr const char kDefaultModelName[] = "Default";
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

QString normalizeModelName(const QString &value) {
    if (value == QLatin1String(kDefaultModelName))
        return QString();
    return value;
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

TaskDefinition taskFromJson(const QJsonObject &obj) {
    TaskDefinition task;
    task.name = obj.value("name").toString();
    task.prompt = obj.value("prompt").toString();
    task.modelName = normalizeModelName(obj.value("modelName").toString());
    task.modelParameters = modelParametersFromJson(obj);
    task.hotkey = obj.value("hotkey").toString();
    task.showInMenu = obj.value("showInMenu").toBool(true);
    task.insertMode = obj.value("insert").toBool(true);
    task.waitForQuestion = obj.value("waitForQuestion").toBool(false);
    const TaskDefinition defaults;
    const int maxTokens = obj.value("maxTokens").toInt(defaults.maxTokens);
    task.maxTokens = maxTokens > 0 ? maxTokens : defaults.maxTokens;
    task.temperature = qBound(0.0, obj.value("temperature").toDouble(defaults.temperature), 2.0);
    const int width = obj.value("responseWidth").toInt(defaults.responseWidth);
    const int height = obj.value("responseHeight").toInt(defaults.responseHeight);
    task.responseWidth = width > 0 ? width : defaults.responseWidth;
    task.responseHeight = height > 0 ? height : defaults.responseHeight;
    task.responseZoom = qBound(TaskDefinition::MinResponseZoom, obj.value("responseZoom").toInt(0),
                               TaskDefinition::MaxResponseZoom);
    return task;
}

QJsonObject taskToJson(const TaskDefinition &task) {
    QJsonObject obj{
        {"name", task.name},
        {"prompt", task.prompt},
        {"showInMenu", task.showInMenu},
        {"insert", task.insertMode},
        {"waitForQuestion", task.waitForQuestion},
        {"maxTokens", task.maxTokens},
        {"temperature", task.temperature},
        {"responseWidth", task.responseWidth},
        {"responseHeight", task.responseHeight},
        {"responseZoom", task.responseZoom}
    };
    if (!task.modelName.isEmpty())
        obj.insert("modelName", task.modelName);
    if (!task.hotkey.isEmpty())
        obj.insert("hotkey", task.hotkey);
    if (!task.modelParameters.isEmpty())
        obj.insert("modelParameters", task.modelParameters);
    return obj;
}
} // namespace

QString ConfigStore::configFilePath() {
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                              + QDir::separator()
                              + QCoreApplication::applicationName();
    QDir().mkpath(configDir);
    return configDir + QDir::separator() + "config.json";
}

AppConfig ConfigStore::defaultConfig() {
    AppConfig config;
    config.settings.apiEndpoint = "https://api.openai.com/v1/";
    config.settings.modelName = "";
    config.settings.apiKey = "YOUR_API_KEY_HERE";
    config.settings.proxy = "";
    config.settings.hotkey = "Ctrl+Shift+Space";
    config.settings.maxChars = 10000;

    TaskDefinition task;
    task.name = QString::fromUtf8("\xF0\x9F\xA7\xA0 Explain");
    task.prompt = "Explain the meaning of what will be written. The explanation should be brief, in 1-4 sentences.";
    task.insertMode = false;
    task.maxTokens = 2000;
    task.temperature = 0.5;
    config.tasks.append(task);
    return config;
}

AppConfig ConfigStore::fromJson(const QJsonDocument &doc, bool *ok) {
    if (ok)
        *ok = false;

    AppConfig config;
    if (doc.isNull() || !doc.isObject())
        return config;

    const QJsonObject root = doc.object();
    const QJsonObject settings = root.value("settings").toObject();

    config.settings.apiEndpoint = settings.value("apiEndpoint").toString();
    config.settings.modelName = normalizeModelName(settings.value("modelName").toString());
    if (!config.settings.modelName.isEmpty())
        config.settings.modelParameters = modelParametersFromJson(settings);
    // Зашифрованный ключ имеет приоритет; открытый поддерживается для старых файлов и экспорта.
    // Ключ, зашифрованный другим пользователем или на другом компьютере, не расшифруется:
    // тогда он остается пустым, и пользователь вводит его заново.
    const QString protectedKey = settings.value("apiKeyProtected").toString();
    if (protectedKey.isEmpty() || !unprotectSecret(QByteArray::fromBase64(protectedKey.toLatin1()),
                                                   &config.settings.apiKey)) {
        config.settings.apiKey = settings.value("apiKey").toString();
    }
    config.settings.proxy = settings.value("proxy").toString();
    config.settings.hotkey = settings.value("hotkey").toString();
    config.settings.maxChars = qMax(0, settings.value("maxChars").toInt());
    auto &fonts = config.settings.chatFonts;
    fonts.messageFamily = settings.value("chatMessageFont").toString(fonts.messageFamily);
    fonts.codeFamily = settings.value("chatCodeFont").toString(fonts.codeFamily);

    const QJsonArray tasksArray = root.value("tasks").toArray();
    for (const QJsonValue &value : tasksArray) {
        if (value.isObject())
            config.tasks.append(taskFromJson(value.toObject()));
    }

    if (ok)
        *ok = true;
    return config;
}

QJsonDocument ConfigStore::toJson(const AppConfig &config, SecretStorage storage) {
    QJsonObject settings{
        {"apiEndpoint", config.settings.apiEndpoint},
        {"modelName", config.settings.modelName},
        {"proxy", config.settings.proxy},
        {"hotkey", config.settings.hotkey},
        {"maxChars", config.settings.maxChars},
        {"chatMessageFont", config.settings.chatFonts.messageFamily},
        {"chatCodeFont", config.settings.chatFonts.codeFamily}
    };
    if (!config.settings.modelParameters.isEmpty())
        settings.insert("modelParameters", config.settings.modelParameters);

    const QByteArray protectedKey = storage == SecretStorage::Protected && !config.settings.apiKey.isEmpty()
        ? protectSecret(config.settings.apiKey) : QByteArray();
    if (!protectedKey.isEmpty())
        settings.insert("apiKeyProtected", QString::fromLatin1(protectedKey.toBase64()));
    else
        settings.insert("apiKey", config.settings.apiKey);

    QJsonArray tasksArray;
    for (const TaskDefinition &task : config.tasks)
        tasksArray.append(taskToJson(task));

    QJsonObject root{
        {"settings", settings},
        {"tasks", tasksArray}
    };

    return QJsonDocument(root);
}

bool ConfigStore::loadFromFile(const QString &path, AppConfig *config) {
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
    const AppConfig parsed = fromJson(doc, &ok);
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
