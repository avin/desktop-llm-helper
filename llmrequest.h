#ifndef LLMREQUEST_H
#define LLMREQUEST_H

#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include "llmapi.h"

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

// Один запрос chat/completions: асинхронно, в UI-потоке, с повторами при перегрузке сервиса.
class LlmRequest : public QObject {
    Q_OBJECT

public:
    struct Options {
        QUrl url;
        QByteArray body;
        QByteArray authorization;
        QString proxy;
        bool stream = false;
        int maxAttempts = 3;
        int retryBaseDelayMs = 1000;
        // Таймаут неактивности: запрос прерывается, если данных нет дольше этого времени.
        int transferTimeoutMs = 300000;
    };

    enum class Status { Success, Canceled, Failed };

    struct Result {
        Status status = Status::Failed;
        QString text;
        QString finishReason;
        QString errorMessage;
        int httpStatus = 0;
    };

    explicit LlmRequest(QObject *parent = nullptr);
    ~LlmRequest() override;

    static Options chatCompletionOptions(const QList<LlmApi::ChatMessage> &messages,
                                         const ProviderDefinition &provider,
                                         const ModelSetup &setup,
                                         bool stream);
    // Запрос задачи: провайдер и модель берутся из ее настройки (своей или по умолчанию).
    static Options chatCompletionOptions(const QList<LlmApi::ChatMessage> &messages,
                                         const TaskDefinition &task,
                                         const AppSettings &settings,
                                         bool stream);
    // Проверка подключения: одна попытка без повторов и короткий таймаут.
    static Options connectionTestOptions(const ProviderDefinition &provider, const ModelSetup &setup);

    void start(const Options &options);
    void cancel();
    bool isActive() const { return active; }

signals:
    void textReceived(const QString &delta);
    void retryScheduled(int attempt, int delayMs);
    void finished(const LlmRequest::Result &result);

private:
    void sendAttempt();
    void handleReadyRead();
    void handleReplyFinished();
    void finishAfterDoneMarker();
    void completeSuccessfulResponse(int httpStatus);
    void processEvents(const QList<LlmApi::SseStreamParser::Event> &events);
    void complete(Status status, const QString &errorMessage = QString(), int httpStatus = 0);

    QNetworkAccessManager *manager = nullptr;
    QPointer<QNetworkReply> reply;
    QTimer *retryTimer = nullptr;
    Options options;
    LlmApi::SseStreamParser parser;
    QByteArray responseBody;
    QString text;
    QString finishReason;
    QString streamError;
    QString parameterFixKey;
    int parameterFixCount = 0;
    int attempt = 0;
    int generation = 0;
    bool active = false;
    bool canceled = false;
    bool streamDone = false;
};

Q_DECLARE_METATYPE(LlmRequest::Result)

#endif // LLMREQUEST_H
