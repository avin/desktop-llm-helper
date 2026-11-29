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

struct AppSettings {
    QString apiEndpoint;
    QString modelName;
    QString apiKey;
    QString proxy;
    QString hotkey;
    int maxChars = 0;
    QJsonObject modelParameters;
    ChatFonts chatFonts;
};

struct TaskDefinition {
    static constexpr int MinResponseZoom = -8;
    static constexpr int MaxResponseZoom = 24;

    QString name;
    QString prompt;
    QString modelName;
    QString hotkey;
    bool showInMenu = true;
    bool insertMode = true;
    // Только для режима окна: окно открывается с цитатой выделения и ждет вопроса пользователя.
    bool waitForQuestion = false;
    int maxTokens = 2000;
    double temperature = 0.5;
    int responseWidth = 600;
    int responseHeight = 320;
    int responseZoom = 0;
    QJsonObject modelParameters;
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
    static AppConfig fromJson(const QJsonDocument &doc, bool *ok = nullptr);
    static QJsonDocument toJson(const AppConfig &config, SecretStorage storage = SecretStorage::Protected);
    static bool loadFromFile(const QString &path, AppConfig *config);
    static bool saveToFile(const QString &path, const AppConfig &config,
                           SecretStorage storage = SecretStorage::Protected);
};

#endif // CONFIGSTORE_H
