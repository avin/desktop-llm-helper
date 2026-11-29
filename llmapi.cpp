#include "llmapi.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>
#include <QtGlobal>

namespace LlmApi {

namespace {
constexpr const char kDefaultModelLabel[] = "Default";
constexpr int kMaxRetryDelayMs = 30000;
constexpr int kMaxErrorTextLength = 500;

const QRegularExpression &textPlaceholderPattern() {
    static const QRegularExpression pattern(QStringLiteral(R"(\{\{\s*text\s*\}\})"));
    return pattern;
}

QString normalizeModelName(const QString &name) {
    const QString trimmed = name.trimmed();
    return trimmed == QLatin1String(kDefaultModelLabel) ? QString() : trimmed;
}

bool isLocalHost(const QString &hostAndRest) {
    const QString lower = hostAndRest.toLower();
    return lower.startsWith(QLatin1String("localhost")) || lower.startsWith(QLatin1String("127."))
        || lower.startsWith(QLatin1String("[::1]"));
}

// Текст из поля content: строка или массив частей [{type: "text", text: "..."}].
QString contentText(const QJsonValue &content) {
    if (content.isString())
        return content.toString();
    QString text;
    for (const QJsonValue &part : content.toArray()) {
        const QJsonObject object = part.toObject();
        const QString type = object.value("type").toString();
        if (type.isEmpty() || type == QLatin1String("text") || type == QLatin1String("output_text"))
            text += object.value("text").toString();
    }
    return text;
}

QString errorFromValue(const QJsonValue &value) {
    if (value.isString())
        return value.toString().trimmed();
    if (!value.isObject())
        return QString();
    const QJsonObject object = value.toObject();
    QString message = object.value("message").toString().trimmed();
    if (message.isEmpty())
        message = object.value("error").toString().trimmed();
    // OpenRouter кладет подробности ответа апстрима в metadata.raw.
    const QString raw = object.value("metadata").toObject().value("raw").toString().trimmed();
    if (!raw.isEmpty() && raw != message)
        message = message.isEmpty() ? raw : message + QStringLiteral(" (") + raw + QLatin1Char(')');
    return message;
}

// Некоторые провайдеры присылают "error": null или пустой объект в успешных ответах.
bool hasErrorValue(const QJsonValue &value) {
    if (value.isString())
        return !value.toString().trimmed().isEmpty();
    if (value.isObject())
        return !value.toObject().isEmpty();
    return false;
}

QString errorFromObject(const QJsonObject &object) {
    if (hasErrorValue(object.value("error")))
        return errorFromValue(object.value("error"));
    const QString message = object.value("message").toString().trimmed();
    if (!message.isEmpty())
        return message;
    const QJsonValue detail = object.value("detail");
    if (detail.isString())
        return detail.toString().trimmed();
    if (detail.isArray()) {
        QStringList parts;
        for (const QJsonValue &entry : detail.toArray()) {
            const QString part = entry.isObject() ? entry.toObject().value("msg").toString()
                                                  : entry.toString();
            if (!part.trimmed().isEmpty())
                parts.append(part.trimmed());
        }
        return parts.join(QStringLiteral("; "));
    }
    return QString();
}

QStringList parseStringList(const QJsonValue &value) {
    QStringList strings;
    for (const QJsonValue &entry : value.toArray()) {
        if (entry.isString() && !entry.toString().isEmpty())
            strings.append(entry.toString());
    }
    strings.removeDuplicates();
    return strings;
}

QString priceText(const QJsonValue &value) {
    if (value.isDouble())
        return QString::number(value.toDouble(), 'g', 12);
    return value.toString();
}
} // namespace

QUrl buildApiUrl(const QString &baseUrl, const QString &endpoint) {
    QString text = baseUrl.trimmed();
    if (text.isEmpty())
        return QUrl();
    if (!text.contains(QLatin1String("://")))
        text.prepend(isLocalHost(text) ? QStringLiteral("http://") : QStringLiteral("https://"));

    QUrl url(text, QUrl::StrictMode);
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || url.host().isEmpty()
        || (scheme != QLatin1String("http") && scheme != QLatin1String("https"))) {
        return QUrl();
    }

    QString path = url.path();
    while (path.endsWith('/'))
        path.chop(1);
    // Пользователи часто вставляют полный адрес эндпоинта вместо базового.
    for (const QLatin1String suffix : {QLatin1String("/chat/completions"), QLatin1String("/models")}) {
        if (path.endsWith(suffix, Qt::CaseInsensitive)) {
            path.chop(suffix.size());
            break;
        }
    }

    QString cleanEndpoint = endpoint;
    while (cleanEndpoint.startsWith('/'))
        cleanEndpoint.remove(0, 1);
    url.setPath(path + QLatin1Char('/') + cleanEndpoint);
    url.setFragment(QString());
    return url;
}

QNetworkProxy proxyFromText(const QString &text, bool *ok) {
    if (ok)
        *ok = true;
    QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return QNetworkProxy(QNetworkProxy::NoProxy);

    if (!trimmed.contains(QLatin1String("://")))
        trimmed.prepend(QStringLiteral("http://"));
    const QUrl url(trimmed, QUrl::StrictMode);
    const QString scheme = url.scheme().toLower();

    QNetworkProxy::ProxyType type = QNetworkProxy::HttpProxy;
    int defaultPort = 8080;
    if (scheme == QLatin1String("socks5") || scheme == QLatin1String("socks5h")
        || scheme == QLatin1String("socks")) {
        type = QNetworkProxy::Socks5Proxy;
        defaultPort = 1080;
    } else if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) {
        if (ok)
            *ok = false;
        return QNetworkProxy(QNetworkProxy::NoProxy);
    }

    if (!url.isValid() || url.host().isEmpty()) {
        if (ok)
            *ok = false;
        return QNetworkProxy(QNetworkProxy::NoProxy);
    }

    QNetworkProxy proxy(type, url.host(), static_cast<quint16>(url.port(defaultPort)));
    if (!url.userName().isEmpty()) {
        proxy.setUser(url.userName(QUrl::FullyDecoded));
        proxy.setPassword(url.password(QUrl::FullyDecoded));
    }
    return proxy;
}

QByteArray authorizationHeader(const QString &apiKey) {
    const QString key = apiKey.trimmed();
    if (key.isEmpty())
        return QByteArray();
    return "Bearer " + key.toUtf8();
}

QString applyCharLimit(const QString &text, int maxChars) {
    if (maxChars > 0 && text.size() > maxChars)
        return text.left(maxChars);
    return text;
}

QString resolveModelName(const TaskDefinition &task, const AppSettings &settings) {
    const QString taskModel = normalizeModelName(task.modelName);
    return taskModel.isEmpty() ? normalizeModelName(settings.modelName) : taskModel;
}

QList<ChatMessage> buildInitialMessages(const QString &prompt, const QString &selectedText, int maxChars) {
    const QString text = applyCharLimit(selectedText, maxChars);

    // Подстановка вручную: QString::replace с регулярным выражением раскрыл бы \1
    // из выделенного текста.
    QString filled;
    qsizetype last = 0;
    bool found = false;
    auto it = textPlaceholderPattern().globalMatch(prompt);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        filled += QStringView(prompt).mid(last, match.capturedStart() - last);
        filled += text;
        last = match.capturedEnd();
        found = true;
    }
    if (found) {
        filled += QStringView(prompt).mid(last);
        return {{QStringLiteral("user"), filled}};
    }

    QList<ChatMessage> messages;
    if (!prompt.trimmed().isEmpty())
        messages.append({QStringLiteral("system"), prompt});
    messages.append({QStringLiteral("user"), text});
    return messages;
}

QList<ChatMessage> buildQuestionMessages(const QString &prompt, const QString &selectedText,
                                         const QString &question, int maxChars) {
    QList<ChatMessage> messages = buildInitialMessages(prompt, selectedText, maxChars);
    const QString trimmedQuestion = question.trimmed();
    if (trimmedQuestion.isEmpty())
        return messages;

    const QString limitedQuestion = applyCharLimit(trimmedQuestion, maxChars);
    QString &content = messages.last().content;
    if (textPlaceholderPattern().match(prompt).hasMatch()) {
        content += QStringLiteral("\n\n") + limitedQuestion;
    } else if (content.isEmpty()) {
        content = limitedQuestion;
    } else {
        // Многоаргументный arg() подставляет за один проход: %2 из выделения не раскроется.
        content = QStringLiteral("<selected_text>\n%1\n</selected_text>\n\n%2").arg(content, limitedQuestion);
    }
    return messages;
}

QJsonObject buildChatRequestBody(const QList<ChatMessage> &messages,
                                 const TaskDefinition &task,
                                 const AppSettings &settings,
                                 bool stream) {
    QJsonObject body;
    const QString modelName = resolveModelName(task, settings);
    if (!modelName.isEmpty()) {
        // Задача без своей модели наследует параметры модели по умолчанию.
        if (normalizeModelName(task.modelName).isEmpty())
            body = settings.modelParameters;
        if (task.modelParameters.contains("reasoning"))
            body.remove("reasoning_effort");
        else if (task.modelParameters.contains("reasoning_effort"))
            body.remove("reasoning");
        for (auto it = task.modelParameters.constBegin(); it != task.modelParameters.constEnd(); ++it)
            body.insert(it.key(), it.value());
        body.insert("model", modelName);
    }

    QJsonArray messagesArray;
    for (const ChatMessage &message : messages) {
        messagesArray.append(QJsonObject{
            {"role", message.role},
            {"content", message.content}
        });
    }
    body.insert("messages", messagesArray);
    body.insert("max_tokens", task.maxTokens);
    body.insert("temperature", task.temperature);
    if (stream)
        body.insert("stream", true);
    return body;
}

QJsonObject buildConnectionTestBody(const AppSettings &settings) {
    QJsonObject body;
    const QString modelName = normalizeModelName(settings.modelName);
    if (!modelName.isEmpty()) {
        body = settings.modelParameters;
        body.insert("model", modelName);
    }
    body.insert("messages", QJsonArray{QJsonObject{
        {"role", "user"},
        {"content", "Reply with the single word OK."}
    }});
    return body;
}

QString extractCompletionText(const QByteArray &body, QString *finishReason) {
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (!doc.isObject())
        return QString();
    const QJsonArray choices = doc.object().value("choices").toArray();
    if (choices.isEmpty())
        return QString();
    const QJsonObject choice = choices.first().toObject();
    if (finishReason)
        *finishReason = choice.value("finish_reason").toString();
    QString text = contentText(choice.value("message").toObject().value("content"));
    if (text.isEmpty())
        text = choice.value("text").toString();
    return text;
}

QString extractErrorMessage(const QByteArray &body) {
    const QByteArray trimmed = body.trimmed();
    if (trimmed.isEmpty())
        return QString();

    const QJsonDocument doc = QJsonDocument::fromJson(trimmed);
    if (doc.isObject())
        return errorFromObject(doc.object());
    if (doc.isArray() && !doc.array().isEmpty() && doc.array().first().isObject())
        return errorFromObject(doc.array().first().toObject());
    if (!doc.isNull() || trimmed.startsWith('<'))
        return QString();

    QString text = QString::fromUtf8(trimmed).simplified();
    if (text.size() > kMaxErrorTextLength)
        text = text.left(kMaxErrorTextLength) + QStringLiteral("...");
    return text;
}

ModelInfoList parseModelList(const QByteArray &body, bool *ok) {
    ModelInfoList models;
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    const QJsonArray data = doc.isArray() ? doc.array() : doc.object().value("data").toArray();
    if (ok)
        *ok = doc.isArray() || (doc.isObject() && doc.object().value("data").isArray());

    QSet<QString> seenIds;
    for (const QJsonValue &value : data) {
        if (!value.isObject())
            continue;

        const QJsonObject object = value.toObject();
        const QString id = object.value("id").toString().trimmed();
        if (id.isEmpty() || id == QLatin1String(kDefaultModelLabel) || seenIds.contains(id))
            continue;

        ModelInfo model;
        model.id = id;
        model.name = object.value("name").toString();
        model.description = object.value("description").toString();
        model.knowledgeCutoff = object.value("knowledge_cutoff").toString();
        model.supportedParameters = parseStringList(object.value("supported_parameters"));
        model.reasoningEfforts = parseStringList(
            object.value("reasoning").toObject().value("supported_efforts"));

        const QJsonObject pricing = object.value("pricing").toObject();
        model.promptPrice = priceText(pricing.value("prompt"));
        model.completionPrice = priceText(pricing.value("completion"));
        model.inputCacheReadPrice = priceText(pricing.value("input_cache_read"));

        seenIds.insert(id);
        models.append(model);
    }
    return models;
}

QString parameterFixForError(const QString &errorMessage, const QByteArray &body) {
    const QJsonObject object = QJsonDocument::fromJson(body).object();
    if (object.isEmpty())
        return QString();

    // OpenAI: "Unsupported parameter: 'max_tokens' ..." / "Unsupported value: 'temperature' ...".
    static const QRegularExpression quoted(
        QStringLiteral("unsupported (?:parameter|value)s?:?\\s*['\"`]?([a-z_]+)"),
        QRegularExpression::CaseInsensitiveOption);
    QString parameter = quoted.match(errorMessage).captured(1).toLower();
    if (parameter.isEmpty()) {
        // Общие формулировки: "max_tokens is not supported", "temperature does not support ...".
        const QString lower = errorMessage.toLower();
        const bool unsupported = lower.contains(QLatin1String("not supported"))
            || lower.contains(QLatin1String("unsupported")) || lower.contains(QLatin1String("does not support"))
            || lower.contains(QLatin1String("only the default"));
        if (!unsupported)
            return QString();
        for (const QLatin1String name : {QLatin1String("max_tokens"), QLatin1String("temperature"),
                                         QLatin1String("top_p"), QLatin1String("top_k")}) {
            if (lower.contains(name)) {
                parameter = name;
                break;
            }
        }
    }

    static const QStringList kProtected{QStringLiteral("model"), QStringLiteral("messages"),
                                        QStringLiteral("stream")};
    if (parameter.isEmpty() || kProtected.contains(parameter) || !object.contains(parameter))
        return QString();
    if (parameter == QLatin1String("max_tokens") && !object.contains("max_completion_tokens"))
        return QStringLiteral("rename:max_tokens:max_completion_tokens");
    return QStringLiteral("remove:") + parameter;
}

QByteArray applyParameterFixes(const QByteArray &body, const QStringList &fixes) {
    if (fixes.isEmpty())
        return body;
    QJsonObject object = QJsonDocument::fromJson(body).object();
    if (object.isEmpty())
        return body;
    for (const QString &fix : fixes) {
        const QStringList parts = fix.split(QLatin1Char(':'));
        if (parts.value(0) == QLatin1String("remove") && parts.size() == 2) {
            object.remove(parts.at(1));
        } else if (parts.value(0) == QLatin1String("rename") && parts.size() == 3
                   && object.contains(parts.at(1))) {
            object.insert(parts.at(2), object.value(parts.at(1)));
            object.remove(parts.at(1));
        }
    }
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QString parameterFixKey(const QUrl &url, const QByteArray &body) {
    const QString model = QJsonDocument::fromJson(body).object().value("model").toString();
    return url.toString() + QLatin1Char('|') + model;
}

bool isRetryableHttpStatus(int statusCode) {
    switch (statusCode) {
    case 408: // Request Timeout
    case 425: // Too Early
    case 429: // Too Many Requests
    case 500:
    case 502:
    case 503:
    case 504:
    case 529: // Overloaded
        return true;
    default:
        return false;
    }
}

bool isRetryableNetworkError(QNetworkReply::NetworkError error) {
    switch (error) {
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::ProxyConnectionClosedError:
    case QNetworkReply::ProxyTimeoutError:
    case QNetworkReply::UnknownNetworkError:
        return true;
    default:
        return false;
    }
}

int retryDelayMs(int attempt, int baseDelayMs, const QByteArray &retryAfterHeader,
                 const QDateTime &now) {
    const int exponent = qBound(0, attempt - 1, 10);
    qint64 delay = qMin<qint64>(static_cast<qint64>(baseDelayMs) << exponent, kMaxRetryDelayMs);

    const QByteArray retryAfter = retryAfterHeader.trimmed();
    if (!retryAfter.isEmpty()) {
        bool isNumber = false;
        const double seconds = retryAfter.toDouble(&isNumber);
        qint64 requested = -1;
        if (isNumber) {
            requested = seconds > 0 ? static_cast<qint64>(seconds * 1000.0) : 0;
        } else {
            // HTTP-date всегда в GMT, а парсер RFC 2822 в Qt понимает только числовое смещение.
            QString date = QString::fromLatin1(retryAfter);
            if (date.endsWith(QLatin1String(" GMT")) || date.endsWith(QLatin1String(" UTC")))
                date = date.chopped(4) + QLatin1String(" +0000");
            const QDateTime at = QDateTime::fromString(date, Qt::RFC2822Date);
            if (at.isValid())
                requested = qMax<qint64>(0, now.msecsTo(at));
        }
        if (requested > kMaxRetryDelayMs)
            return -1;
        if (requested >= 0)
            delay = requested;
    }
    return static_cast<int>(delay);
}

QList<SseStreamParser::Event> SseStreamParser::feed(const QByteArray &chunk) {
    QList<Event> events;
    buffer.append(chunk);
    qsizetype start = 0;
    while (true) {
        const qsizetype lineEnd = buffer.indexOf('\n', start);
        if (lineEnd < 0)
            break;
        Event event;
        if (parseLine(buffer.mid(start, lineEnd - start), &event))
            events.append(event);
        start = lineEnd + 1;
    }
    buffer.remove(0, start);
    return events;
}

QList<SseStreamParser::Event> SseStreamParser::finish() {
    QList<Event> events;
    Event event;
    if (parseLine(buffer, &event))
        events.append(event);
    buffer.clear();
    return events;
}

void SseStreamParser::reset() {
    buffer.clear();
    streamFormat = false;
}

bool SseStreamParser::parseLine(const QByteArray &line, Event *event) {
    const QByteArray trimmed = line.trimmed();
    if (!trimmed.startsWith("data:"))
        return false;
    streamFormat = true;

    const QByteArray payload = trimmed.mid(5).trimmed();
    if (payload == "[DONE]") {
        event->done = true;
        return true;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(payload);
    if (!doc.isObject())
        return false;
    const QJsonObject object = doc.object();
    if (hasErrorValue(object.value("error"))) {
        event->error = errorFromValue(object.value("error"));
        if (event->error.isEmpty())
            event->error = QStringLiteral("The provider reported an error in the response stream.");
        return true;
    }

    const QJsonArray choices = object.value("choices").toArray();
    if (choices.isEmpty())
        return false;
    const QJsonObject choice = choices.first().toObject();
    event->finishReason = choice.value("finish_reason").toString();
    event->delta = contentText(choice.value("delta").toObject().value("content"));
    if (event->delta.isEmpty())
        event->delta = contentText(choice.value("message").toObject().value("content"));
    if (event->delta.isEmpty())
        event->delta = choice.value("text").toString();
    return !event->delta.isEmpty() || !event->finishReason.isEmpty();
}

} // namespace LlmApi
