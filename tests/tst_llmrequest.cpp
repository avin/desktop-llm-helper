#include "fakehttpserver.h"
#include "llmrequest.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QtTest>

namespace {
QByteArray sseDelta(const QString &text, const QString &finishReason = QString()) {
    QJsonObject choice{{"delta", QJsonObject{{"content", text}}}};
    if (!finishReason.isEmpty())
        choice.insert("finish_reason", finishReason);
    const QJsonObject payload{{"choices", QJsonArray{choice}}};
    return "data: " + QJsonDocument(payload).toJson(QJsonDocument::Compact) + "\n\n";
}

QByteArray completionJson(const QString &text) {
    const QJsonObject payload{{"choices", QJsonArray{QJsonObject{
        {"message", QJsonObject{{"role", "assistant"}, {"content", text}}},
        {"finish_reason", "stop"}}}}};
    return QJsonDocument(payload).toJson(QJsonDocument::Compact);
}

LlmRequest::Result waitForResult(QSignalSpy &spy, int timeoutMs = 10000) {
    if (spy.isEmpty() && !spy.wait(timeoutMs))
        return LlmRequest::Result{LlmRequest::Status::Failed, {}, {}, QStringLiteral("<test timeout>"), -1};
    return spy.takeFirst().at(0).value<LlmRequest::Result>();
}
} // namespace

class TestLlmRequest : public QObject {
    Q_OBJECT

private:
    LlmRequest::Options options(bool stream) const {
        LlmRequest::Options result;
        result.url = QUrl(server->baseUrl() + QStringLiteral("/chat/completions"));
        result.body = R"({"messages":[]})";
        result.authorization = "Bearer test-key";
        result.stream = stream;
        result.retryBaseDelayMs = 10;
        return result;
    }

    FakeHttpServer *server = nullptr;

private slots:
    void init() {
        server = new FakeHttpServer;
        QVERIFY(server->listen());
    }

    void cleanup() {
        delete server;
        server = nullptr;
    }

    void streamsDeltasAcrossArbitraryChunkBoundaries() {
        // Ответ режется посреди строки и посреди многобайтового UTF-8 символа.
        const QByteArray stream = sseDelta(QStringLiteral("Привет, ")) + ": keep-alive comment\n\n"
            + sseDelta(QStringLiteral("мир!"), QStringLiteral("stop")) + "data: [DONE]\n\n";
        const qsizetype cyrillicMiddle = stream.indexOf("\xD0\x9F") + 1;
        server->enqueue(FakeHttpServer::sse({stream.left(5), stream.mid(5, cyrillicMiddle - 5),
                                             stream.mid(cyrillicMiddle, 40), stream.mid(cyrillicMiddle + 40)},
                                            5));

        LlmRequest request;
        QSignalSpy textSpy(&request, &LlmRequest::textReceived);
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(options(true));
        QVERIFY(request.isActive());
        const LlmRequest::Result result = waitForResult(finishedSpy);

        QCOMPARE(result.status, LlmRequest::Status::Success);
        QCOMPARE(result.text, QStringLiteral("Привет, мир!"));
        QCOMPARE(result.finishReason, QStringLiteral("stop"));
        QString streamed;
        for (const QList<QVariant> &arguments : std::as_const(textSpy))
            streamed += arguments.at(0).toString();
        QCOMPARE(streamed, result.text);
        QVERIFY(!request.isActive());

        QCOMPARE(server->requests.size(), 1);
        const FakeHttpServer::Request &sent = server->requests.first();
        QCOMPARE(sent.method, QByteArray("POST"));
        QCOMPARE(sent.path, QByteArray("/v1/chat/completions"));
        QCOMPARE(sent.headers.value("authorization"), QByteArray("Bearer test-key"));
        QCOMPARE(sent.headers.value("content-type"), QByteArray("application/json"));
        QCOMPARE(sent.body, QByteArray(R"({"messages":[]})"));
    }

    void parsesNonStreamingCompletion() {
        server->enqueue(FakeHttpServer::json(200, completionJson(QStringLiteral("Done."))));
        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(options(false));
        const LlmRequest::Result result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Success);
        QCOMPARE(result.text, QStringLiteral("Done."));
    }

    void fallsBackToJsonWhenServerIgnoresStreamFlag() {
        server->enqueue(FakeHttpServer::json(200, completionJson(QStringLiteral("Plain JSON"))));
        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(options(true));
        const LlmRequest::Result result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Success);
        QCOMPARE(result.text, QStringLiteral("Plain JSON"));
    }

    void reportsApiErrorMessageWithoutRetryingClientErrors() {
        server->enqueue(FakeHttpServer::json(
            400, R"({"error":{"message":"Unsupported parameter: 'max_tokens'","type":"invalid_request_error"}})",
            "Bad Request"));
        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        QSignalSpy retrySpy(&request, &LlmRequest::retryScheduled);
        request.start(options(true));
        const LlmRequest::Result result = waitForResult(finishedSpy);

        QCOMPARE(result.status, LlmRequest::Status::Failed);
        QCOMPARE(result.httpStatus, 400);
        QVERIFY2(result.errorMessage.contains(QStringLiteral("HTTP 400")), qPrintable(result.errorMessage));
        QVERIFY2(result.errorMessage.contains(QStringLiteral("Unsupported parameter")),
                 qPrintable(result.errorMessage));
        QCOMPARE(retrySpy.count(), 0);
        QCOMPARE(server->requests.size(), 1);
    }

    void adaptsToUnsupportedParametersAndRemembersFix() {
        server->enqueue(FakeHttpServer::json(400,
            R"({"error":{"message":"Unsupported parameter: 'max_tokens' is not supported with this model. Use 'max_completion_tokens' instead.","param":"max_tokens"}})",
            "Bad Request"));
        server->enqueue(FakeHttpServer::json(400,
            R"({"error":{"message":"Unsupported value: 'temperature' does not support 0.5 with this model. Only the default (1) value is supported."}})",
            "Bad Request"));
        server->enqueue(FakeHttpServer::json(200, completionJson(QStringLiteral("reasoned"))));
        server->enqueue(FakeHttpServer::json(200, completionJson(QStringLiteral("again"))));

        LlmRequest::Options requestOptions = options(false);
        requestOptions.body = R"({"model":"o3-test","messages":[],"max_tokens":50,"temperature":0.5})";
        requestOptions.maxAttempts = 1; // исправления параметров не расходуют попытки
        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(requestOptions);
        LlmRequest::Result result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Success);
        QCOMPARE(result.text, QStringLiteral("reasoned"));
        QCOMPARE(server->requests.size(), 3);
        const QJsonObject finalBody = QJsonDocument::fromJson(server->requests.at(2).body).object();
        QCOMPARE(finalBody.value("max_completion_tokens").toInt(), 50);
        QVERIFY(!finalBody.contains("max_tokens"));
        QVERIFY(!finalBody.contains("temperature"));

        // Следующий запрос к той же модели сразу уходит исправленным.
        request.start(requestOptions);
        result = waitForResult(finishedSpy);
        QCOMPARE(result.text, QStringLiteral("again"));
        QCOMPARE(server->requests.size(), 4);
        QCOMPARE(server->requests.at(3).body, server->requests.at(2).body);
    }

    void retriesOverloadedServiceAndHonorsRetryAfter() {
        FakeHttpServer::Response overloaded = FakeHttpServer::json(503, R"({"error":"overloaded"})",
                                                                   "Service Unavailable");
        overloaded.headers.append(qMakePair(QByteArray("Retry-After"), QByteArray("0")));
        server->enqueue(overloaded);
        server->enqueue(FakeHttpServer::json(429, R"({"error":"slow down"})", "Too Many Requests"));
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("ok")), "data: [DONE]\n\n"}));

        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        QSignalSpy retrySpy(&request, &LlmRequest::retryScheduled);
        request.start(options(true));
        const LlmRequest::Result result = waitForResult(finishedSpy);

        QCOMPARE(result.status, LlmRequest::Status::Success);
        QCOMPARE(result.text, QStringLiteral("ok"));
        QCOMPARE(server->requests.size(), 3);
        QCOMPARE(retrySpy.count(), 2);
        QCOMPARE(retrySpy.at(0).at(1).toInt(), 0); // Retry-After: 0
        QCOMPARE(retrySpy.at(1).at(1).toInt(), 20); // экспоненциальная задержка: 10 * 2
        QCOMPARE(server->requests.at(2).body, server->requests.at(0).body);
    }

    void givesUpAfterMaxAttempts() {
        for (int i = 0; i < 3; ++i)
            server->enqueue(FakeHttpServer::json(502, "<html>Bad gateway</html>", "Bad Gateway"));
        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(options(false));
        const LlmRequest::Result result = waitForResult(finishedSpy);

        QCOMPARE(result.status, LlmRequest::Status::Failed);
        QCOMPARE(server->requests.size(), 3);
        QVERIFY2(result.errorMessage.startsWith(QStringLiteral("HTTP 502")), qPrintable(result.errorMessage));
    }

    void reportsErrorEventInsideStreamKeepingPartialText() {
        server->enqueue(FakeHttpServer::sse({
            sseDelta(QStringLiteral("Partial ")),
            R"(data: {"error":{"code":502,"message":"Upstream provider failed"},"choices":[{"delta":{"content":""},"finish_reason":"error"}]})"
            "\n\n"}));
        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(options(true));
        const LlmRequest::Result result = waitForResult(finishedSpy);

        QCOMPARE(result.status, LlmRequest::Status::Failed);
        QCOMPARE(result.text, QStringLiteral("Partial "));
        QCOMPARE(result.errorMessage, QStringLiteral("Upstream provider failed"));
    }

    void treatsResponseWithoutAssistantTextAsError() {
        server->enqueue(FakeHttpServer::json(200, R"({"choices":[{"message":{"role":"assistant","content":null}}]})"));
        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(options(false));
        const LlmRequest::Result result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Failed);
        QVERIFY(!result.errorMessage.isEmpty());
    }

    void reportsErrorObjectReturnedWithHttp200() {
        server->enqueue(FakeHttpServer::json(200, R"({"error":{"message":"Invalid API key"}})"));
        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(options(false));
        const LlmRequest::Result result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Failed);
        QCOMPARE(result.errorMessage, QStringLiteral("Invalid API key"));
    }

    void cancelDuringStreamKeepsPartialText() {
        QList<QByteArray> chunks;
        for (int i = 0; i < 50; ++i)
            chunks.append(sseDelta(QStringLiteral("x")));
        server->enqueue(FakeHttpServer::sse(chunks, 50));

        LlmRequest request;
        QSignalSpy textSpy(&request, &LlmRequest::textReceived);
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(options(true));
        QVERIFY(textSpy.wait(5000));
        request.cancel();
        const LlmRequest::Result result = waitForResult(finishedSpy);

        QCOMPARE(result.status, LlmRequest::Status::Canceled);
        QVERIFY(!result.text.isEmpty());
        QVERIFY(result.text.size() < 50);
        QVERIFY(!request.isActive());
    }

    void completesOnDoneMarkerEvenIfConnectionStaysOpen() {
        FakeHttpServer::Response response = FakeHttpServer::sse({sseDelta(QStringLiteral("complete")),
                                                                 "data: [DONE]\n\n"});
        response.keepOpen = true;
        server->enqueue(response);

        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        QElapsedTimer timer;
        timer.start();
        request.start(options(true));
        const LlmRequest::Result result = waitForResult(finishedSpy, 5000);
        QCOMPARE(result.status, LlmRequest::Status::Success);
        QCOMPARE(result.text, QStringLiteral("complete"));
        QVERIFY(timer.elapsed() < 5000);
    }

    void ignoresChunksAfterDoneMarker() {
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("a")) + "data: [DONE]\n\n"
                                             + sseDelta(QStringLiteral("junk"))}));
        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(options(true));
        const LlmRequest::Result result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Success);
        QCOMPARE(result.text, QStringLiteral("a"));
    }

    void cancelFromTextHandlerStopsFurtherDeltas() {
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("1")) + sseDelta(QStringLiteral("2"))
                                             + sseDelta(QStringLiteral("3"))}));
        LlmRequest request;
        int deltas = 0;
        connect(&request, &LlmRequest::textReceived, this, [&]() {
            ++deltas;
            request.cancel();
        });
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(options(true));
        const LlmRequest::Result result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Canceled);
        QCOMPARE(deltas, 1);
        QCOMPARE(finishedSpy.count(), 0);
    }

    void cancelWhileWaitingForRetry() {
        FakeHttpServer::Response overloaded = FakeHttpServer::json(503, "{}", "Service Unavailable");
        overloaded.headers.append(qMakePair(QByteArray("Retry-After"), QByteArray("5")));
        server->enqueue(overloaded);

        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        QSignalSpy retrySpy(&request, &LlmRequest::retryScheduled);
        request.start(options(false));
        QVERIFY(retrySpy.wait(5000));
        request.cancel();
        QCOMPARE(finishedSpy.count(), 1);
        QCOMPARE(waitForResult(finishedSpy).status, LlmRequest::Status::Canceled);
        QCOMPARE(server->requests.size(), 1);
    }

    void failsOnTransferTimeout() {
        FakeHttpServer::Response hang;
        hang.hang = true;
        server->enqueue(hang);
        LlmRequest::Options requestOptions = options(false);
        requestOptions.transferTimeoutMs = 300;

        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(requestOptions);
        const LlmRequest::Result result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Failed);
        QCOMPARE(result.errorMessage, QStringLiteral("The request timed out."));
        QCOMPARE(server->requests.size(), 1);
    }

    void reportsInvalidEndpointAsynchronously() {
        LlmRequest::Options requestOptions = options(false);
        requestOptions.url = QUrl();
        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(requestOptions);
        QCOMPARE(finishedSpy.count(), 0);
        const LlmRequest::Result result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Failed);
        QVERIFY(result.errorMessage.contains(QStringLiteral("endpoint")));
    }

    void reportsInvalidProxy() {
        LlmRequest::Options requestOptions = options(false);
        requestOptions.proxy = QStringLiteral("ftp://proxy:21");
        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(requestOptions);
        const LlmRequest::Result result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Failed);
        QVERIFY(result.errorMessage.contains(QStringLiteral("proxy")));
        QCOMPARE(server->requests.size(), 0);
    }

    void restartFromFinishedHandlerWorks() {
        server->enqueue(FakeHttpServer::json(200, completionJson(QStringLiteral("first"))));
        server->enqueue(FakeHttpServer::json(200, completionJson(QStringLiteral("second"))));

        LlmRequest request;
        QStringList texts;
        connect(&request, &LlmRequest::finished, this, [&](const LlmRequest::Result &result) {
            texts.append(result.text);
            if (texts.size() == 1)
                request.start(options(false));
        });
        request.start(options(false));
        QTRY_COMPARE_WITH_TIMEOUT(texts.size(), 2, 10000);
        QCOMPARE(texts, (QStringList{QStringLiteral("first"), QStringLiteral("second")}));
    }

    void buildsChatCompletionOptionsFromSettings() {
        ProviderDefinition provider;
        provider.id = QStringLiteral("p1");
        provider.apiEndpoint = QStringLiteral("api.example.com/v1/chat/completions");
        provider.apiKey = QStringLiteral("  secret \n");
        AppSettings settings;
        settings.providers = {provider};
        settings.defaultModel.providerId = provider.id;
        settings.defaultModel.modelName = QStringLiteral("gpt-test");
        TaskDefinition task;
        const LlmRequest::Options result = LlmRequest::chatCompletionOptions(
            {{QStringLiteral("user"), QStringLiteral("hi")}}, task, settings, true);
        QCOMPARE(result.url, QUrl(QStringLiteral("https://api.example.com/v1/chat/completions")));
        QCOMPARE(result.authorization, QByteArray("Bearer secret"));
        QVERIFY(result.stream);
        const QJsonObject body = QJsonDocument::fromJson(result.body).object();
        QCOMPARE(body.value("model").toString(), QStringLiteral("gpt-test"));
        QCOMPARE(body.value("stream").toBool(), true);
    }

    void taskWithCustomModelUsesItsOwnProvider() {
        server->enqueue(FakeHttpServer::json(200, completionJson(QStringLiteral("custom"))));
        ProviderDefinition unreachable;
        unreachable.id = QStringLiteral("default");
        unreachable.apiEndpoint = QStringLiteral("http://127.0.0.1:1/v1");
        unreachable.apiKey = QStringLiteral("default-key");
        ProviderDefinition local;
        local.id = QStringLiteral("local");
        local.apiEndpoint = server->baseUrl();
        local.apiKey = QStringLiteral("custom-key");
        AppSettings settings;
        settings.providers = {unreachable, local};
        settings.defaultModel.providerId = unreachable.id;
        settings.defaultModel.modelName = QStringLiteral("default-model");
        settings.defaultModel.modelParameters = QJsonObject{{"verbosity", "low"}};

        TaskDefinition task;
        task.useCustomModel = true;
        task.customModel.providerId = local.id;
        task.customModel.modelName = QStringLiteral("custom-model");
        task.customModel.maxTokens = 77;
        task.customModel.temperature = 1.25;

        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(LlmRequest::chatCompletionOptions(
            {{QStringLiteral("user"), QStringLiteral("hi")}}, task, settings, false));
        const LlmRequest::Result result = waitForResult(finishedSpy);

        QCOMPARE(result.status, LlmRequest::Status::Success);
        QCOMPARE(result.text, QStringLiteral("custom"));
        QCOMPARE(server->requests.size(), 1);
        const FakeHttpServer::Request &sent = server->requests.first();
        QCOMPARE(sent.headers.value("authorization"), QByteArray("Bearer custom-key"));
        const QJsonObject body = QJsonDocument::fromJson(sent.body).object();
        QCOMPARE(body.value("model").toString(), QStringLiteral("custom-model"));
        QCOMPARE(body.value("max_tokens").toInt(), 77);
        QCOMPARE(body.value("temperature").toDouble(), 1.25);
        // Своя настройка задачи ничего не наследует от модели по умолчанию.
        QVERIFY(!body.contains("verbosity"));
    }

    void connectionTestSendsShortRequestToModel() {
        server->enqueue(FakeHttpServer::json(200, completionJson(QStringLiteral("OK"))));
        ProviderDefinition provider;
        provider.apiEndpoint = server->baseUrl();
        provider.apiKey = QStringLiteral("test-key");
        ModelSetup setup;
        setup.modelName = QStringLiteral("gpt-test");

        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(LlmRequest::connectionTestOptions(provider, setup));
        const LlmRequest::Result result = waitForResult(finishedSpy);

        QCOMPARE(result.status, LlmRequest::Status::Success);
        QCOMPARE(result.text, QStringLiteral("OK"));
        QCOMPARE(server->requests.size(), 1);
        const FakeHttpServer::Request &sent = server->requests.first();
        QCOMPARE(sent.path, QByteArray("/v1/chat/completions"));
        QCOMPARE(sent.headers.value("authorization"), QByteArray("Bearer test-key"));
        const QJsonObject body = QJsonDocument::fromJson(sent.body).object();
        QCOMPARE(body.value("model").toString(), QStringLiteral("gpt-test"));
        QVERIFY(!body.contains("max_tokens"));
        QVERIFY(!body.contains("stream"));
    }

    void connectionTestReportsAuthErrorWithoutRetrying() {
        server->enqueue(FakeHttpServer::json(
            401, R"({"error":{"message":"Incorrect API key provided.","type":"invalid_request_error"}})",
            "Unauthorized"));
        // Даже повторяемая ошибка не повторяется: проверка должна ответить быстро.
        server->enqueue(FakeHttpServer::json(503, R"({"error":{"message":"overloaded"}})", "Service Unavailable"));
        ProviderDefinition provider;
        provider.apiEndpoint = server->baseUrl();
        provider.apiKey = QStringLiteral("wrong-key");
        ModelSetup setup;
        setup.modelName = QStringLiteral("gpt-test");

        LlmRequest request;
        QSignalSpy finishedSpy(&request, &LlmRequest::finished);
        request.start(LlmRequest::connectionTestOptions(provider, setup));
        LlmRequest::Result result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Failed);
        QCOMPARE(result.httpStatus, 401);
        QVERIFY2(result.errorMessage.contains(QStringLiteral("Incorrect API key")), qPrintable(result.errorMessage));

        request.start(LlmRequest::connectionTestOptions(provider, setup));
        result = waitForResult(finishedSpy);
        QCOMPARE(result.status, LlmRequest::Status::Failed);
        QCOMPARE(result.httpStatus, 503);
        QCOMPARE(server->requests.size(), 2);
    }
};

QTEST_GUILESS_MAIN(TestLlmRequest)
#include "tst_llmrequest.moc"
