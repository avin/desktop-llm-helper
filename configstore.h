#ifndef CONFIGSTORE_H
#define CONFIGSTORE_H

#include <QJsonDocument>
#include <QtGlobal>
#include <QJsonObject>
#include <QList>
#include <QString>

struct ChatFonts {
    static constexpr int pointSize = 12;
    QString messageFamily = QStringLiteral("Segoe UI");
    QString codeFamily = QStringLiteral("Consolas");
};

// Протокол взаимодействия с провайдером. Пока поддерживается только OpenAI-совместимый
// (chat/completions); новые типы добавляются сюда и в LlmApi.
enum class ProviderType { OpenAiCompatible };

struct ProviderDefinition {
    // Постоянный идентификатор: задачи ссылаются на провайдера по нему, а не по имени.
    QString id;
    QString name;
    ProviderType type = ProviderType::OpenAiCompatible;
    QString apiEndpoint;
    QString apiKey;
    QString proxy;
};

// Связка "провайдер + модель + параметры": по умолчанию в настройках или своя у задачи.
struct ModelSetup {
    static constexpr int DefaultMaxTokens = 2000;
    static constexpr double DefaultTemperature = 0.5;

    QString providerId;
    QString modelName;
    int maxTokens = DefaultMaxTokens;
    double temperature = DefaultTemperature;
    QJsonObject modelParameters;

    bool operator==(const ModelSetup &other) const {
        return providerId == other.providerId && modelName == other.modelName
            && maxTokens == other.maxTokens && qFuzzyCompare(temperature + 1.0, other.temperature + 1.0)
            && modelParameters == other.modelParameters;
    }
    bool operator!=(const ModelSetup &other) const { return !(*this == other); }
};

struct AppSettings {
    QList<ProviderDefinition> providers;
    ModelSetup defaultModel;
    QString hotkey;
    int maxChars = 0;
    ChatFonts chatFonts;

    // nullptr, если провайдера с таким id нет.
    const ProviderDefinition *findProvider(const QString &id) const;
};

struct TaskDefinition {
    static constexpr int MinResponseZoom = -8;
    static constexpr int MaxResponseZoom = 24;

    QString name;
    QString prompt;
    QString hotkey;
    bool showInMenu = true;
    bool insertMode = true;
    // Только для режима окна: окно открывается с цитатой выделения и ждет вопроса пользователя.
    bool waitForQuestion = false;
    // false: задача целиком использует настройку модели по умолчанию, customModel не учитывается.
    bool useCustomModel = false;
    ModelSetup customModel;
    int responseWidth = 600;
    int responseHeight = 320;
    int responseZoom = 0;
};

struct AppConfig {
    AppSettings settings;
    QList<TaskDefinition> tasks;
};

class ConfigStore {
public:
    // Protected: ключ API шифруется DPAPI и читается только этим пользователем Windows.
    // Portable: ключ хранится открытым текстом, чтобы файл можно было перенести (экспорт).
    enum class SecretStorage { Protected, Portable };

    static QString configFilePath();
    static AppConfig defaultConfig();
    static QString newProviderId();
    // Имя провайдера по адресу сервиса: домен без "api." и "www.".
    static QString providerNameFromUrl(const QString &url);
    // Файлы старого формата (один провайдер в settings) конвертируются при чтении;
    // converted сообщает об этом, чтобы вызывающий сохранил резервную копию.
    static AppConfig fromJson(const QJsonDocument &doc, bool *ok = nullptr, bool *converted = nullptr);
    static QJsonDocument toJson(const AppConfig &config, SecretStorage storage = SecretStorage::Protected);
    static bool loadFromFile(const QString &path, AppConfig *config, bool *converted = nullptr);
    static bool saveToFile(const QString &path, const AppConfig &config,
                           SecretStorage storage = SecretStorage::Protected);
};

#endif // CONFIGSTORE_H
