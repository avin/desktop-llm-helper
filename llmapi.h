#ifndef LLMAPI_H
#define LLMAPI_H

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPair>
#include <QString>
#include <QUrl>

#include "configstore.h"
#include "modelinfo.h"

// Чистые функции протокола OpenAI-совместимого API. Без UI и без сетевого ввода-вывода,
// поэтому покрываются юнит-тестами.
namespace LlmApi {

struct ChatMessage {
    QString role;
    QString content;
};

// Строит URL эндпоинта. Принимает базовый адрес с полным путем эндпоинта или без схемы.
QUrl buildApiUrl(const QString &baseUrl, const QString &endpoint);

// Разбирает строку прокси: "host:port", "http://user:pass@host:port", "socks5://host:port".
// Пустая строка означает прямое соединение.
QNetworkProxy proxyFromText(const QString &text, bool *ok = nullptr);

QByteArray authorizationHeader(const QString &apiKey);
// Заголовки атрибуции приложения для OpenRouter: по ним запросы попадают в статистику
// и рейтинг приложений на openrouter.ai. Другим провайдерам ничего не добавляется.
QList<QPair<QByteArray, QByteArray>> attributionHeaders(const QUrl &url);
QString applyCharLimit(const QString &text, int maxChars);
// Настройка модели, с которой выполняется задача: своя или по умолчанию.
const ModelSetup &effectiveModelSetup(const TaskDefinition &task, const AppSettings &settings);
// Первые сообщения диалога задачи. Если инструкция содержит {{text}} (пробелы внутри скобок
// допускаются), выделенный текст подставляется в нее и все уходит одним сообщением user.
// Иначе инструкция идет системным сообщением, а текст - отдельным сообщением user.
QList<ChatMessage> buildInitialMessages(const QString &prompt, const QString &selectedText, int maxChars);
// Первые сообщения задачи, которая ждет вопроса пользователя. Пустой вопрос дает то же, что
// buildInitialMessages. Иначе вопрос дописывается к сообщению user: после подставленной
// инструкции или после выделенного текста, обернутого в теги <selected_text>.
QList<ChatMessage> buildQuestionMessages(const QString &prompt, const QString &selectedText,
                                         const QString &question, int maxChars);
QJsonObject buildChatRequestBody(const QList<ChatMessage> &messages, const ModelSetup &setup, bool stream);
// Проверка подключения: короткий запрос к модели с ее параметрами.
// Без max_tokens и temperature: reasoning-модель не обрывается на рассуждении,
// и запрос не требует исправления параметров.
QJsonObject buildConnectionTestBody(const ModelSetup &setup);

// Текст ответа из нестримингового JSON chat/completions.
QString extractCompletionText(const QByteArray &body, QString *finishReason = nullptr);
// Сообщение об ошибке из тела ответа провайдера; пустая строка, если его нет.
QString extractErrorMessage(const QByteArray &body);

ModelInfoList parseModelList(const QByteArray &body, bool *ok = nullptr);

// Исправление тела запроса по ошибке провайдера о неподдерживаемом параметре.
// Например, reasoning-модели OpenAI отклоняют max_tokens (нужен max_completion_tokens)
// и temperature, отличную от значения по умолчанию.
// Формат исправления: "rename:<old>:<new>" или "remove:<name>". Пустая строка, если исправить нечего.
QString parameterFixForError(const QString &errorMessage, const QByteArray &body);
QByteArray applyParameterFixes(const QByteArray &body, const QStringList &fixes);
// Ключ, под которым запоминаются исправления: один и тот же эндпоинт и модель.
QString parameterFixKey(const QUrl &url, const QByteArray &body);

bool isRetryableHttpStatus(int statusCode);
bool isRetryableNetworkError(QNetworkReply::NetworkError error);
// Задержка перед повтором номер attempt (с 1). -1, если сервер просит ждать слишком долго.
int retryDelayMs(int attempt, int baseDelayMs, const QByteArray &retryAfterHeader,
                 const QDateTime &now = QDateTime::currentDateTimeUtc());

// Инкрементальный разбор Server-Sent Events от chat/completions со stream=true.
class SseStreamParser {
public:
    struct Event {
        QString delta;
        QString finishReason;
        QString error;
        bool done = false;
    };

    QList<Event> feed(const QByteArray &chunk);
    QList<Event> finish();
    bool sawStreamFormat() const { return streamFormat; }
    void reset();

private:
    bool parseLine(const QByteArray &line, Event *event);

    QByteArray buffer;
    bool streamFormat = false;
};

} // namespace LlmApi

#endif // LLMAPI_H
