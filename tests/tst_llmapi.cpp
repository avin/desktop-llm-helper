#include "chatmarkdown.h"
#include "llmapi.h"
#include "providertemplates.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QtTest>

using namespace LlmApi;

class TestLlmApi : public QObject {
    Q_OBJECT

private slots:
    void buildApiUrl_data() {
        QTest::addColumn<QString>("base");
        QTest::addColumn<QString>("endpoint");
        QTest::addColumn<QString>("expected");

        QTest::newRow("trailing slash") << "https://api.openai.com/v1/" << "chat/completions"
                                        << "https://api.openai.com/v1/chat/completions";
        QTest::newRow("no trailing slash") << "https://openrouter.ai/api/v1" << "models"
                                           << "https://openrouter.ai/api/v1/models";
        QTest::newRow("whitespace") << "  https://host/v1  " << "/models" << "https://host/v1/models";
        QTest::newRow("full chat endpoint pasted") << "https://host/v1/chat/completions" << "models"
                                                   << "https://host/v1/models";
        QTest::newRow("full models endpoint pasted") << "https://host/v1/models/" << "chat/completions"
                                                     << "https://host/v1/chat/completions";
        QTest::newRow("no scheme") << "api.example.com/v1" << "models" << "https://api.example.com/v1/models";
        QTest::newRow("localhost without scheme") << "localhost:11434/v1" << "models"
                                                  << "http://localhost:11434/v1/models";
        QTest::newRow("loopback without scheme") << "127.0.0.1:1234/v1" << "models"
                                                 << "http://127.0.0.1:1234/v1/models";
        QTest::newRow("query preserved") << "https://host/openai?api-version=1" << "chat/completions"
                                         << "https://host/openai/chat/completions?api-version=1";
        QTest::newRow("root") << "https://host" << "models" << "https://host/models";
        QTest::newRow("empty") << "" << "models" << "";
        QTest::newRow("unsupported scheme") << "ftp://host/v1" << "models" << "";
        QTest::newRow("garbage") << "http://" << "models" << "";
    }

    void buildApiUrl() {
        QFETCH(QString, base);
        QFETCH(QString, endpoint);
        QFETCH(QString, expected);
        QCOMPARE(LlmApi::buildApiUrl(base, endpoint).toString(), expected);
    }

    void proxyFromText_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("ok");
        QTest::addColumn<int>("type");
        QTest::addColumn<QString>("host");
        QTest::addColumn<int>("port");
        QTest::addColumn<QString>("user");
        QTest::addColumn<QString>("password");

        QTest::newRow("empty") << "" << true << int(QNetworkProxy::NoProxy) << "" << 0 << "" << "";
        QTest::newRow("host:port") << "proxy.local:3128" << true << int(QNetworkProxy::HttpProxy)
                                   << "proxy.local" << 3128 << "" << "";
        QTest::newRow("ip:port") << "10.0.0.1:8888" << true << int(QNetworkProxy::HttpProxy)
                                 << "10.0.0.1" << 8888 << "" << "";
        QTest::newRow("http default port") << "http://proxy" << true << int(QNetworkProxy::HttpProxy)
                                           << "proxy" << 8080 << "" << "";
        QTest::newRow("credentials") << "http://us%40er:p%3Ass@proxy:9000" << true
                                     << int(QNetworkProxy::HttpProxy) << "proxy" << 9000 << "us@er" << "p:ss";
        QTest::newRow("socks5") << "socks5://127.0.0.1:1080" << true << int(QNetworkProxy::Socks5Proxy)
                                << "127.0.0.1" << 1080 << "" << "";
        QTest::newRow("socks5h default port") << "socks5h://tor" << true << int(QNetworkProxy::Socks5Proxy)
                                              << "tor" << 1080 << "" << "";
        QTest::newRow("unknown scheme") << "ftp://proxy:21" << false << int(QNetworkProxy::NoProxy)
                                        << "" << 0 << "" << "";
        QTest::newRow("no host") << "http://:8080" << false << int(QNetworkProxy::NoProxy) << "" << 0 << "" << "";
    }

    void proxyFromText() {
        QFETCH(QString, text);
        QFETCH(bool, ok);
        QFETCH(int, type);
        QFETCH(QString, host);
        QFETCH(int, port);
        QFETCH(QString, user);
        QFETCH(QString, password);

        bool parsedOk = !ok;
        const QNetworkProxy proxy = LlmApi::proxyFromText(text, &parsedOk);
        QCOMPARE(parsedOk, ok);
        QCOMPARE(int(proxy.type()), type);
        if (type == int(QNetworkProxy::NoProxy))
            return;
        QCOMPARE(proxy.hostName(), host);
        QCOMPARE(int(proxy.port()), port);
        QCOMPARE(proxy.user(), user);
        QCOMPARE(proxy.password(), password);
    }

    void authorizationHeader() {
        QCOMPARE(LlmApi::authorizationHeader(QStringLiteral(" sk-1 \n")), QByteArray("Bearer sk-1"));
        QVERIFY(LlmApi::authorizationHeader(QStringLiteral("   ")).isEmpty());
    }

    void attributionHeadersOnlyForOpenRouter() {
        const auto headers = LlmApi::attributionHeaders(QUrl("https://openrouter.ai/api/v1/chat/completions"));
        QHash<QByteArray, QByteArray> byName;
        for (const auto &header : headers)
            byName.insert(header.first, header.second);
        QCOMPARE(byName.value("HTTP-Referer"), QByteArray("https://github.com/avin/desktop-llm-helper"));
        QCOMPARE(byName.value("X-OpenRouter-Title"), QByteArray("Desktop LLM Helper"));

        QVERIFY(!LlmApi::attributionHeaders(QUrl("https://API.OpenRouter.ai/v1")).isEmpty());
        QVERIFY(LlmApi::attributionHeaders(QUrl("https://api.openai.com/v1/chat/completions")).isEmpty());
        QVERIFY(LlmApi::attributionHeaders(QUrl("https://notopenrouter.ai/v1")).isEmpty());
        QVERIFY(LlmApi::attributionHeaders(QUrl("http://127.0.0.1:11434/v1")).isEmpty());
    }

    void providerTemplatesAreUsable() {
        QSet<QString> names;
        bool seenLocal = false;
        for (const ProviderTemplate &preset : providerTemplates()) {
            QVERIFY(!preset.name.trimmed().isEmpty());
            QVERIFY2(!names.contains(preset.name.toLower()), qPrintable(preset.name));
            names.insert(preset.name.toLower());
            // Локальные шаблоны идут последними: меню отделяет их одним разделителем.
            QVERIFY2(preset.local || !seenLocal, qPrintable(preset.name));
            seenLocal = seenLocal || preset.local;
            const QUrl chat = LlmApi::buildApiUrl(preset.apiEndpoint, QStringLiteral("chat/completions"));
            QVERIFY2(chat.isValid() && chat.path().endsWith(QLatin1String("/chat/completions")),
                     qPrintable(preset.name));
            QCOMPARE(chat.scheme(), preset.local ? QStringLiteral("http") : QStringLiteral("https"));
        }
        QVERIFY(names.size() >= 2);
    }

    void applyCharLimit() {
        QCOMPARE(LlmApi::applyCharLimit(QStringLiteral("abcdef"), 3), QStringLiteral("abc"));
        QCOMPARE(LlmApi::applyCharLimit(QStringLiteral("abcdef"), 0), QStringLiteral("abcdef"));
        QCOMPARE(LlmApi::applyCharLimit(QStringLiteral("ab"), 10), QStringLiteral("ab"));
    }

    void requestBodyWithoutModelOmitsModelAndParameters() {
        ModelSetup setup;
        setup.maxTokens = 42;
        setup.temperature = 0.25;
        setup.modelParameters = QJsonObject{{"top_p", 0.5}};

        const QJsonObject body = buildChatRequestBody({{"system", "sys"}, {"user", "hi"}}, setup, false);
        QVERIFY(!body.contains("model"));
        QVERIFY(!body.contains("top_p"));
        QVERIFY(!body.contains("stream"));
        QCOMPARE(body.value("max_tokens").toInt(), 42);
        QCOMPARE(body.value("temperature").toDouble(), 0.25);
        const QJsonArray messages = body.value("messages").toArray();
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages.at(0).toObject().value("role").toString(), QStringLiteral("system"));
        QCOMPARE(messages.at(1).toObject().value("content").toString(), QStringLiteral("hi"));
    }

    void requestBodyUsesModelSetup() {
        ModelSetup setup;
        setup.modelName = QStringLiteral(" model-a ");
        setup.maxTokens = 100;
        setup.temperature = 1.0;
        setup.modelParameters = QJsonObject{{"reasoning", QJsonObject{{"effort", "low"}}}, {"verbosity", "low"}};

        const QJsonObject body = buildChatRequestBody({}, setup, true);
        QCOMPARE(body.value("model").toString(), QStringLiteral("model-a"));
        QCOMPARE(body.value("verbosity").toString(), QStringLiteral("low"));
        QCOMPARE(body.value("reasoning").toObject().value("effort").toString(), QStringLiteral("low"));
        QCOMPARE(body.value("max_tokens").toInt(), 100);
        QCOMPARE(body.value("temperature").toDouble(), 1.0);
        QCOMPARE(body.value("stream").toBool(), true);
    }

    void effectiveModelSetupDoesNotMixCustomAndDefault() {
        AppSettings settings;
        settings.defaultModel.providerId = QStringLiteral("p1");
        settings.defaultModel.modelName = QStringLiteral("default-model");
        settings.defaultModel.modelParameters = QJsonObject{{"verbosity", "low"}};

        TaskDefinition task;
        task.customModel.providerId = QStringLiteral("p2");
        task.customModel.modelName = QStringLiteral("task-model");
        QVERIFY(effectiveModelSetup(task, settings) == settings.defaultModel);

        task.useCustomModel = true;
        const ModelSetup &custom = effectiveModelSetup(task, settings);
        QCOMPARE(custom.providerId, QStringLiteral("p2"));
        QCOMPARE(custom.modelName, QStringLiteral("task-model"));
        QVERIFY(custom.modelParameters.isEmpty());
    }

    void connectionTestBodyUsesModelWithoutLimits() {
        ModelSetup setup;
        setup.modelName = QStringLiteral(" default-model ");
        setup.modelParameters = QJsonObject{{"reasoning_effort", "low"}};

        const QJsonObject body = buildConnectionTestBody(setup);
        QCOMPARE(body.value("model").toString(), QStringLiteral("default-model"));
        QCOMPARE(body.value("reasoning_effort").toString(), QStringLiteral("low"));
        QVERIFY(!body.contains("max_tokens"));
        QVERIFY(!body.contains("temperature"));
        QVERIFY(!body.contains("stream"));
        const QJsonArray messages = body.value("messages").toArray();
        QCOMPARE(messages.size(), 1);
        QCOMPARE(messages.at(0).toObject().value("role").toString(), QStringLiteral("user"));
        QVERIFY(!messages.at(0).toObject().value("content").toString().isEmpty());
    }

    void connectionTestBodyWithoutModelHasNoModelParameters() {
        ModelSetup setup;
        setup.modelName = QStringLiteral("Default");
        setup.modelParameters = QJsonObject{{"verbosity", "low"}};
        const QJsonObject body = buildConnectionTestBody(setup);
        QVERIFY(!body.contains("model"));
        QVERIFY(!body.contains("verbosity"));
        QVERIFY(body.contains("messages"));
    }

    void initialMessagesWithoutPlaceholderUseSystemAndUserMessages() {
        const QList<ChatMessage> messages = buildInitialMessages(QStringLiteral("Explain."),
                                                                 QStringLiteral("abcdef"), 3);
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages.at(0).role, QStringLiteral("system"));
        QCOMPARE(messages.at(0).content, QStringLiteral("Explain."));
        QCOMPARE(messages.at(1).role, QStringLiteral("user"));
        QCOMPARE(messages.at(1).content, QStringLiteral("abc"));

        const QList<ChatMessage> noPrompt = buildInitialMessages(QStringLiteral("  "), QStringLiteral("x"), 0);
        QCOMPARE(noPrompt.size(), 1);
        QCOMPARE(noPrompt.at(0).role, QStringLiteral("user"));
    }

    void initialMessagesSubstituteTextIntoPrompt() {
        const QList<ChatMessage> messages = buildInitialMessages(
            QStringLiteral("Translate \"{{text}}\" and keep {{ text }} intact."), QStringLiteral("abcdef"), 3);
        QCOMPARE(messages.size(), 1);
        QCOMPARE(messages.at(0).role, QStringLiteral("user"));
        QCOMPARE(messages.at(0).content, QStringLiteral("Translate \"abc\" and keep abc intact."));
    }

    void initialMessagesInsertSelectedTextLiterally() {
        // Текст не должен раскрываться как шаблон замены и не подставляется повторно.
        const QString text = QStringLiteral("\\1 $1 {{text}}");
        const QList<ChatMessage> messages = buildInitialMessages(QStringLiteral("{{text}}!"), text, 0);
        QCOMPARE(messages.size(), 1);
        QCOMPARE(messages.at(0).content, text + QStringLiteral("!"));
    }

    void questionMessagesWrapSelectedTextAndAppendQuestion() {
        const QList<ChatMessage> messages = buildQuestionMessages(
            QStringLiteral("Be brief."), QStringLiteral("abcdef"), QStringLiteral("  What is it?  "), 3);
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages.at(0).role, QStringLiteral("system"));
        QCOMPARE(messages.at(0).content, QStringLiteral("Be brief."));
        QCOMPARE(messages.at(1).role, QStringLiteral("user"));
        QCOMPARE(messages.at(1).content, QStringLiteral("<selected_text>\nabc\n</selected_text>\n\nWha"));

        // Подстановка за один проход: %2 из выделения не заменяется вопросом.
        const QList<ChatMessage> literal = buildQuestionMessages(QString(), QStringLiteral("%2 %1"),
                                                                 QStringLiteral("q"), 0);
        QCOMPARE(literal.size(), 1);
        QCOMPARE(literal.at(0).content, QStringLiteral("<selected_text>\n%2 %1\n</selected_text>\n\nq"));
    }

    void questionMessagesWithoutQuestionMatchInitialMessages() {
        const QList<ChatMessage> messages = buildQuestionMessages(QStringLiteral("Explain."),
                                                                  QStringLiteral("text"), QStringLiteral(" "), 0);
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages.at(1).content, QStringLiteral("text"));
    }

    void questionMessagesWithoutSelectionSendOnlyQuestion() {
        const QList<ChatMessage> messages = buildQuestionMessages(QStringLiteral("Explain."), QString(),
                                                                  QStringLiteral("Hi"), 0);
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages.at(1).role, QStringLiteral("user"));
        QCOMPARE(messages.at(1).content, QStringLiteral("Hi"));
    }

    void questionMessagesAppendQuestionAfterPlaceholderPrompt() {
        const QList<ChatMessage> messages = buildQuestionMessages(
            QStringLiteral("Review: {{text}}"), QStringLiteral("code"), QStringLiteral("Any race?"), 0);
        QCOMPARE(messages.size(), 1);
        QCOMPARE(messages.at(0).role, QStringLiteral("user"));
        QCOMPARE(messages.at(0).content, QStringLiteral("Review: code\n\nAny race?"));
    }

    void extractCompletionText_data() {
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("finishReason");

        QTest::newRow("string content")
            << QByteArray(R"({"choices":[{"message":{"content":"Hello"},"finish_reason":"stop"}]})")
            << "Hello" << "stop";
        QTest::newRow("content parts")
            << QByteArray(R"({"choices":[{"message":{"content":[{"type":"text","text":"A"},{"type":"image_url"},{"type":"text","text":"B"}]}}]})")
            << "AB" << "";
        QTest::newRow("null content")
            << QByteArray(R"({"choices":[{"message":{"content":null},"finish_reason":"length"}]})")
            << "" << "length";
        QTest::newRow("legacy text") << QByteArray(R"({"choices":[{"text":"legacy"}]})") << "legacy" << "";
        QTest::newRow("no choices") << QByteArray(R"({"choices":[]})") << "" << "";
        QTest::newRow("not json") << QByteArray("oops") << "" << "";
    }

    void extractCompletionText() {
        QFETCH(QByteArray, body);
        QFETCH(QString, text);
        QFETCH(QString, finishReason);
        QString actualReason;
        QCOMPARE(LlmApi::extractCompletionText(body, &actualReason), text);
        QCOMPARE(actualReason, finishReason);
    }

    void extractErrorMessage_data() {
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<QString>("message");

        QTest::newRow("openai") << QByteArray(R"({"error":{"message":"Incorrect API key","type":"invalid_request_error"}})")
                                << "Incorrect API key";
        QTest::newRow("string error") << QByteArray(R"({"error":"model not found"})") << "model not found";
        QTest::newRow("openrouter raw")
            << QByteArray(R"({"error":{"message":"Provider returned error","metadata":{"raw":"quota exceeded"}}})")
            << "Provider returned error (quota exceeded)";
        QTest::newRow("message field") << QByteArray(R"({"message":"Too many requests"})") << "Too many requests";
        QTest::newRow("fastapi detail") << QByteArray(R"({"detail":"Not authenticated"})") << "Not authenticated";
        QTest::newRow("validation detail")
            << QByteArray(R"({"detail":[{"msg":"field required"},{"msg":"bad value"}]})")
            << "field required; bad value";
        QTest::newRow("array") << QByteArray(R"([{"error":{"message":"google style"}}])") << "google style";
        QTest::newRow("plain text") << QByteArray("  upstream   connect error  ") << "upstream connect error";
        QTest::newRow("html") << QByteArray("<html><body>502</body></html>") << "";
        QTest::newRow("empty") << QByteArray() << "";
        QTest::newRow("success body") << QByteArray(R"({"choices":[]})") << "";
    }

    void extractErrorMessage() {
        QFETCH(QByteArray, body);
        QFETCH(QString, message);
        QCOMPARE(LlmApi::extractErrorMessage(body), message);
    }

    void parseModelList() {
        const QByteArray body = R"({"data":[
            {"id":"b-model","name":"B","pricing":{"prompt":"0.000001","completion":0.000002},
             "supported_parameters":["reasoning","top_p","top_p"],"reasoning":{"supported_efforts":["low","high"]}},
            {"id":"a-model"},
            {"id":"a-model"},
            {"id":"Default"},
            {"id":"  "},
            "garbage"
        ]})";
        bool ok = false;
        const ModelInfoList models = LlmApi::parseModelList(body, &ok);
        QVERIFY(ok);
        QCOMPARE(models.size(), 2);
        QCOMPARE(models.at(0).id, QStringLiteral("b-model"));
        QCOMPARE(models.at(0).promptPrice, QStringLiteral("0.000001"));
        QCOMPARE(models.at(0).completionPrice, QStringLiteral("2e-06"));
        QCOMPARE(models.at(0).supportedParameters, (QStringList{"reasoning", "top_p"}));
        QCOMPARE(models.at(0).reasoningEfforts, (QStringList{"low", "high"}));
        QCOMPARE(models.at(1).id, QStringLiteral("a-model"));

        LlmApi::parseModelList(R"({"object":"error"})", &ok);
        QVERIFY(!ok);
        QCOMPARE(LlmApi::parseModelList(R"([{"id":"bare-array"}])", &ok).size(), 1);
        QVERIFY(ok);
    }

    void parameterFixes_data() {
        QTest::addColumn<QString>("error");
        QTest::addColumn<QString>("fix");
        const QString body = R"({"model":"o3","messages":[],"max_tokens":100,"temperature":0.5,"top_p":0.9})";
        QTest::newRow("openai max_tokens")
            << "Unsupported parameter: 'max_tokens' is not supported with this model. Use 'max_completion_tokens' instead."
            << "rename:max_tokens:max_completion_tokens";
        QTest::newRow("openai temperature")
            << "Unsupported value: 'temperature' does not support 0.5 with this model. Only the default (1) value is supported."
            << "remove:temperature";
        QTest::newRow("generic wording") << "top_p is not supported for this model" << "remove:top_p";
        QTest::newRow("protected parameter") << "Unsupported parameter: 'messages'" << "";
        QTest::newRow("unrelated error") << "Invalid API key" << "";
        QTest::newRow("parameter absent from body") << "Unsupported parameter: 'top_k'" << "";
        Q_UNUSED(body);
    }

    void parameterFixes() {
        QFETCH(QString, error);
        QFETCH(QString, fix);
        const QByteArray body = R"({"model":"o3","messages":[],"max_tokens":100,"temperature":0.5,"top_p":0.9})";
        QCOMPARE(parameterFixForError(error, body), fix);
    }

    void applyParameterFixes() {
        const QByteArray body = R"({"model":"o3","max_tokens":100,"temperature":0.5})";
        const QJsonObject fixed = QJsonDocument::fromJson(LlmApi::applyParameterFixes(
            body, {"rename:max_tokens:max_completion_tokens", "remove:temperature", "remove:absent"})).object();
        QCOMPARE(fixed, (QJsonObject{{"model", "o3"}, {"max_completion_tokens", 100}}));
        QCOMPARE(LlmApi::applyParameterFixes(body, {}), body);
        // Уже переименованный параметр больше не трогается.
        QVERIFY(parameterFixForError("Unsupported parameter: 'max_tokens'",
                                     R"({"max_tokens":1,"max_completion_tokens":1})") == "remove:max_tokens");
        QCOMPARE(parameterFixKey(QUrl("https://h/v1/chat/completions"), body),
                 QStringLiteral("https://h/v1/chat/completions|o3"));
    }

    void retryPolicy() {
        QVERIFY(isRetryableHttpStatus(429));
        QVERIFY(isRetryableHttpStatus(503));
        QVERIFY(isRetryableHttpStatus(529));
        QVERIFY(!isRetryableHttpStatus(400));
        QVERIFY(!isRetryableHttpStatus(401));
        QVERIFY(!isRetryableHttpStatus(404));
        QVERIFY(isRetryableNetworkError(QNetworkReply::RemoteHostClosedError));
        QVERIFY(!isRetryableNetworkError(QNetworkReply::HostNotFoundError));
        QVERIFY(!isRetryableNetworkError(QNetworkReply::OperationCanceledError));
    }

    void retryDelay() {
        const QDateTime now = QDateTime(QDate(2026, 1, 1), QTime(12, 0, 0), QTimeZone::UTC);
        QCOMPARE(retryDelayMs(1, 1000, QByteArray(), now), 1000);
        QCOMPARE(retryDelayMs(2, 1000, QByteArray(), now), 2000);
        QCOMPARE(retryDelayMs(3, 1000, QByteArray(), now), 4000);
        QCOMPARE(retryDelayMs(20, 1000, QByteArray(), now), 30000);
        QCOMPARE(retryDelayMs(1, 1000, "7", now), 7000);
        QCOMPARE(retryDelayMs(1, 1000, "0.5", now), 500);
        QCOMPARE(retryDelayMs(1, 1000, "0", now), 0);
        QCOMPARE(retryDelayMs(1, 1000, "120", now), -1);
        QCOMPARE(retryDelayMs(1, 1000, "Thu, 01 Jan 2026 12:00:03 GMT", now), 3000);
        QCOMPARE(retryDelayMs(1, 1000, "Thu, 01 Jan 2026 11:00:00 GMT", now), 0);
        QCOMPARE(retryDelayMs(1, 1000, "garbage", now), 1000);
    }

    void sseParserHandlesSplitLinesAndCrLf() {
        SseStreamParser parser;
        QList<SseStreamParser::Event> events = parser.feed("data: {\"choices\":[{\"delta\":{\"content\":\"He");
        QVERIFY(events.isEmpty());
        QVERIFY(!parser.sawStreamFormat());
        events = parser.feed("llo\"}}]}\r\n\r\n: comment\r\nevent: message\r\ndata: [DONE]\r\n");
        QCOMPARE(events.size(), 2);
        QCOMPARE(events.at(0).delta, QStringLiteral("Hello"));
        QVERIFY(events.at(1).done);
        QVERIFY(parser.sawStreamFormat());
    }

    void sseParserFlushesTrailingLineWithoutNewline() {
        SseStreamParser parser;
        QVERIFY(parser.feed("data: {\"choices\":[{\"delta\":{\"content\":\"tail\"},\"finish_reason\":\"length\"}]}").isEmpty());
        const QList<SseStreamParser::Event> events = parser.finish();
        QCOMPARE(events.size(), 1);
        QCOMPARE(events.at(0).delta, QStringLiteral("tail"));
        QCOMPARE(events.at(0).finishReason, QStringLiteral("length"));
    }

    void sseParserIgnoresRoleOnlyAndReasoningChunks() {
        SseStreamParser parser;
        const QList<SseStreamParser::Event> events = parser.feed(
            "data: {\"choices\":[{\"delta\":{\"role\":\"assistant\"}}]}\n"
            "data: {\"choices\":[{\"delta\":{\"reasoning\":\"thinking\"}}]}\n"
            "data: {\"choices\":[]}\n"
            "data: not json\n");
        QVERIFY(events.isEmpty());
        QVERIFY(parser.sawStreamFormat());
    }

    void sseParserReportsErrorEvents() {
        SseStreamParser parser;
        const QList<SseStreamParser::Event> events = parser.feed(
            "data: {\"error\":{\"message\":\"Rate limited\"}}\n"
            "data: {\"error\":{\"code\":500}}\n");
        QCOMPARE(events.size(), 2);
        QCOMPARE(events.at(0).error, QStringLiteral("Rate limited"));
        QVERIFY(!events.at(1).error.isEmpty());
    }

    void sseParserIgnoresNullErrorField() {
        SseStreamParser parser;
        const QList<SseStreamParser::Event> events = parser.feed(
            "data: {\"error\":null,\"choices\":[{\"delta\":{\"content\":\"hi\"}}]}\n"
            "data: {\"error\":{},\"choices\":[{\"delta\":{\"content\":\"!\"}}]}\n"
            "data: {\"error\":\"\",\"choices\":[{\"delta\":{\"content\":\"?\"}}]}\n");
        QCOMPARE(events.size(), 3);
        for (const SseStreamParser::Event &event : events)
            QVERIFY(event.error.isEmpty());
        QCOMPARE(events.at(0).delta, QStringLiteral("hi"));
        QVERIFY(LlmApi::extractErrorMessage(R"({"error":null,"choices":[]})").isEmpty());
    }

    void sseParserDetectsPlainJson() {
        SseStreamParser parser;
        QVERIFY(parser.feed("{\"choices\":[{\"message\":{\"content\":\"x\"}}]}\n").isEmpty());
        QVERIFY(parser.finish().isEmpty());
        QVERIFY(!parser.sawStreamFormat());
    }

    void normalizeAssistantBlock_data() {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QString>("expected");

        QTest::newRow("plain") << "Hello\r\nworld" << "Hello\nworld";
        QTest::newRow("closed fence") << "```cpp\nint x;\n```" << "```cpp\nint x;\n```";
        QTest::newRow("open fence") << "```cpp\nint x;" << "```cpp\nint x;\n```";
        QTest::newRow("open fence trailing newline") << "```\ncode\n" << "```\ncode\n```";
        QTest::newRow("tilde fence") << "~~~\ncode" << "~~~\ncode\n~~~";
        QTest::newRow("longer fence") << "````\n```\ninner" << "````\n```\ninner\n````";
        QTest::newRow("indented in list") << "1. Step\n    ```bash\n    ls" << "1. Step\n    ```bash\n    ls\n```";
        QTest::newRow("backticks inside tilde") << "~~~\n```\n~~~" << "~~~\n```\n~~~";
        QTest::newRow("info string is not a closer") << "```\na\n```python" << "```\na\n```python\n```";
    }

    void normalizeAssistantBlock() {
        QFETCH(QString, input);
        QFETCH(QString, expected);
        QCOMPARE(ChatMarkdown::normalizeAssistantBlock(input), expected);
    }

    void formatUserMessage() {
        QCOMPARE(ChatMarkdown::formatUserMessage(QStringLiteral("a\r\nb\rc")), QStringLiteral("a  \nb  \nc"));
    }
};

QTEST_GUILESS_MAIN(TestLlmApi)
#include "tst_llmapi.moc"
