#include "llmrequest.h"

#include <QHash>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

namespace {
constexpr int kMaxParameterFixes = 3;
constexpr int kConnectionTestTimeoutMs = 60000;

// Исправления параметров, которые уже понадобились для пары "эндпоинт + модель".
// Следующие запросы сразу отправляются исправленными, без лишнего ответа 400.
QHash<QString, QStringList> &learnedParameterFixes() {
    static QHash<QString, QStringList> fixes;
    return fixes;
}

bool isSuccessStatus(int statusCode) {
    // 0 означает, что HTTP-статус недоступен (например, у не-HTTP ответа).
    return statusCode == 0 || (statusCode >= 200 && statusCode < 300);
}
} // namespace

LlmRequest::LlmRequest(QObject *parent)
    : QObject(parent)
    , manager(new QNetworkAccessManager(this))
    , retryTimer(new QTimer(this)) {
    retryTimer->setSingleShot(true);
    connect(retryTimer, &QTimer::timeout, this, &LlmRequest::sendAttempt);
}

LlmRequest::~LlmRequest() {
    if (reply) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

LlmRequest::Options LlmRequest::chatCompletionOptions(const QList<LlmApi::ChatMessage> &messages,
                                                      const ProviderDefinition &provider,
                                                      const ModelSetup &setup,
                                                      bool stream) {
    Options result;
    result.url = LlmApi::buildApiUrl(provider.apiEndpoint, QStringLiteral("chat/completions"));
    result.body = QJsonDocument(LlmApi::buildChatRequestBody(messages, setup, stream))
                      .toJson(QJsonDocument::Compact);
    result.authorization = LlmApi::authorizationHeader(provider.apiKey);
    result.proxy = provider.proxy;
    result.stream = stream;
    return result;
}

LlmRequest::Options LlmRequest::chatCompletionOptions(const QList<LlmApi::ChatMessage> &messages,
                                                      const TaskDefinition &task,
                                                      const AppSettings &settings,
                                                      bool stream) {
    const ModelSetup &setup = LlmApi::effectiveModelSetup(task, settings);
    // Провайдера нет только в испорченном конфиге: пустой адрес даст понятную ошибку запроса.
    const ProviderDefinition *provider = settings.findProvider(setup.providerId);
    return chatCompletionOptions(messages, provider ? *provider : ProviderDefinition(), setup, stream);
}

LlmRequest::Options LlmRequest::connectionTestOptions(const ProviderDefinition &provider, const ModelSetup &setup) {
    Options result;
    result.url = LlmApi::buildApiUrl(provider.apiEndpoint, QStringLiteral("chat/completions"));
    result.body = QJsonDocument(LlmApi::buildConnectionTestBody(setup)).toJson(QJsonDocument::Compact);
    result.authorization = LlmApi::authorizationHeader(provider.apiKey);
    result.proxy = provider.proxy;
    result.maxAttempts = 1;
    result.transferTimeoutMs = kConnectionTestTimeoutMs;
    return result;
}

void LlmRequest::start(const Options &requestOptions) {
    if (reply) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
        reply.clear();
    }
    retryTimer->stop();

    ++generation;
    options = requestOptions;
    options.maxAttempts = qMax(1, options.maxAttempts);
    parameterFixKey = LlmApi::parameterFixKey(options.url, options.body);
    options.body = LlmApi::applyParameterFixes(options.body, learnedParameterFixes().value(parameterFixKey));
    parameterFixCount = 0;
    attempt = 0;
    text.clear();
    active = true;
    canceled = false;

    bool proxyOk = false;
    manager->setProxy(LlmApi::proxyFromText(options.proxy, &proxyOk));
    QString error;
    if (!options.url.isValid() || options.url.isEmpty())
        error = tr("The API endpoint URL is invalid. Check the provider's API base URL in Settings.");
    else if (!proxyOk)
        error = tr("The proxy setting is invalid. Use host:port, http://host:port or socks5://host:port.");

    if (!error.isEmpty()) {
        // Ошибка сообщается асинхронно, как и любой другой результат запроса.
        const int startGeneration = generation;
        QTimer::singleShot(0, this, [this, error, startGeneration]() {
            if (active && generation == startGeneration)
                complete(canceled ? Status::Canceled : Status::Failed, error);
        });
        return;
    }
    sendAttempt();
}

void LlmRequest::cancel() {
    if (!active)
        return;
    canceled = true;
    if (reply) {
        reply->abort();
        return;
    }
    // Ожидание повтора или отложенная ошибка конфигурации: завершаем сразу.
    retryTimer->stop();
    ++generation;
    complete(Status::Canceled);
}

void LlmRequest::sendAttempt() {
    if (!active)
        return;
    ++attempt;
    parser.reset();
    responseBody.clear();
    finishReason.clear();
    streamError.clear();
    streamDone = false;

    QNetworkRequest request(options.url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json"));
    if (options.stream)
        request.setRawHeader("Accept", "text/event-stream");
    if (!options.authorization.isEmpty())
        request.setRawHeader("Authorization", options.authorization);
    for (const auto &header : LlmApi::attributionHeaders(options.url))
        request.setRawHeader(header.first, header.second);
    if (options.transferTimeoutMs > 0)
        request.setTransferTimeout(options.transferTimeoutMs);

    reply = manager->post(request, options.body);
    connect(reply, &QNetworkReply::readyRead, this, &LlmRequest::handleReadyRead);
    connect(reply, &QNetworkReply::finished, this, &LlmRequest::handleReplyFinished);
}

void LlmRequest::handleReadyRead() {
    // После abort() ответ уже закрыт, а finished приходит синхронно.
    if (!reply || !reply->isOpen())
        return;
    const QByteArray chunk = reply->readAll();
    if (chunk.isEmpty())
        return;
    responseBody.append(chunk);
    processEvents(parser.feed(chunk));
    if (streamDone && reply)
        finishAfterDoneMarker();
}

void LlmRequest::finishAfterDoneMarker() {
    // Сервер может не закрывать соединение после "data: [DONE]": ответ уже полный.
    QNetworkReply *doneReply = reply.data();
    const int httpStatus = doneReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!isSuccessStatus(httpStatus))
        return;
    doneReply->disconnect(this);
    doneReply->abort();
    doneReply->deleteLater();
    reply.clear();
    completeSuccessfulResponse(httpStatus);
}

void LlmRequest::processEvents(const QList<LlmApi::SseStreamParser::Event> &events) {
    for (const LlmApi::SseStreamParser::Event &event : events) {
        // Обработчик textReceived мог отменить запрос.
        if (!active || canceled || streamDone)
            return;
        if (event.done) {
            streamDone = true;
            return;
        }
        if (!event.error.isEmpty())
            streamError = event.error;
        if (!event.finishReason.isEmpty())
            finishReason = event.finishReason;
        if (!event.delta.isEmpty()) {
            text += event.delta;
            emit textReceived(event.delta);
        }
    }
}

void LlmRequest::handleReplyFinished() {
    QNetworkReply *finishedReply = reply.data();
    if (!finishedReply)
        return;
    handleReadyRead();
    if (reply != finishedReply)
        return; // завершено по маркеру [DONE]
    processEvents(parser.finish());

    const QNetworkReply::NetworkError error = finishedReply->error();
    const QString errorString = finishedReply->errorString();
    const int httpStatus = finishedReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString reason = finishedReply->attribute(QNetworkRequest::HttpReasonPhraseAttribute)
                               .toString().trimmed();
    const QByteArray retryAfter = finishedReply->rawHeader("Retry-After");
    finishedReply->disconnect(this);
    finishedReply->deleteLater();
    reply.clear();

    if (canceled) {
        complete(Status::Canceled);
        return;
    }

    if ((error == QNetworkReply::NoError || streamDone) && isSuccessStatus(httpStatus)) {
        completeSuccessfulResponse(httpStatus);
        return;
    }

    const QString apiError = LlmApi::extractErrorMessage(responseBody);
    if ((httpStatus == 400 || httpStatus == 422) && text.isEmpty() && parameterFixCount < kMaxParameterFixes) {
        const QString fix = LlmApi::parameterFixForError(apiError, options.body);
        if (!fix.isEmpty()) {
            ++parameterFixCount;
            --attempt; // исправление запроса не расходует попытки повтора
            learnedParameterFixes()[parameterFixKey].append(fix);
            options.body = LlmApi::applyParameterFixes(options.body, {fix});
            sendAttempt();
            return;
        }
    }

    const bool timedOut = error == QNetworkReply::OperationCanceledError
                          || error == QNetworkReply::TimeoutError;
    const bool retryable = httpStatus > 0 ? LlmApi::isRetryableHttpStatus(httpStatus)
                                          : LlmApi::isRetryableNetworkError(error);
    if (retryable && text.isEmpty() && attempt < options.maxAttempts) {
        const int delay = LlmApi::retryDelayMs(attempt, options.retryBaseDelayMs, retryAfter);
        if (delay >= 0) {
            emit retryScheduled(attempt, delay);
            retryTimer->start(delay);
            return;
        }
    }

    QString message;
    if (httpStatus >= 300) {
        message = QStringLiteral("HTTP %1").arg(httpStatus);
        if (!reason.isEmpty())
            message += QLatin1Char(' ') + reason;
        message += QStringLiteral(": ") + (apiError.isEmpty() ? errorString : apiError);
    } else if (timedOut) {
        message = tr("The request timed out.");
    } else {
        message = apiError.isEmpty() ? errorString : apiError;
    }
    complete(Status::Failed, message, httpStatus);
}

void LlmRequest::completeSuccessfulResponse(int httpStatus) {
    if (!streamError.isEmpty()) {
        complete(Status::Failed, streamError, httpStatus);
        return;
    }
    if (!parser.sawStreamFormat())
        text = LlmApi::extractCompletionText(responseBody, &finishReason);
    if (text.isEmpty()) {
        const QString apiError = parser.sawStreamFormat()
            ? QString() : LlmApi::extractErrorMessage(responseBody);
        complete(Status::Failed,
                 apiError.isEmpty() ? tr("The response did not contain any assistant text.") : apiError,
                 httpStatus);
        return;
    }
    complete(Status::Success, QString(), httpStatus);
}

void LlmRequest::complete(Status status, const QString &errorMessage, int httpStatus) {
    Result result;
    result.status = status;
    result.text = text;
    result.finishReason = finishReason;
    result.errorMessage = errorMessage;
    result.httpStatus = httpStatus;

    active = false;
    canceled = false;
    text.clear();
    responseBody.clear();
    // Обработчик может сразу запустить следующий запрос на этом же объекте.
    emit finished(result);
}
