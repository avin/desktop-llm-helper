#include "chatmarkdown.h"

#include <QRegularExpression>
#include <QStringList>

namespace ChatMarkdown {

namespace {
QString normalizeNewlines(QString text) {
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return text;
}
} // namespace

QString normalizeAssistantBlock(const QString &markdown) {
    QString normalized = normalizeNewlines(markdown);

    // Открывающая граница может быть ``` или ~~~ (3+ символа); закрывающая должна
    // использовать тот же символ, быть не короче открывающей и не иметь info-строки.
    // Отступ не ограничен: модели часто выводят блоки кода внутри элементов списка.
    static const QRegularExpression fencePattern(QStringLiteral("^[ \\t]*(`{3,}|~{3,})(.*)$"));
    QString openFence;
    const QStringList lines = normalized.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QRegularExpressionMatch match = fencePattern.match(line);
        if (!match.hasMatch())
            continue;
        const QString fence = match.captured(1);
        if (openFence.isEmpty()) {
            openFence = fence;
        } else if (fence.at(0) == openFence.at(0) && fence.size() >= openFence.size()
                   && match.captured(2).trimmed().isEmpty()) {
            openFence.clear();
        }
    }

    if (!openFence.isEmpty()) {
        if (!normalized.endsWith(QLatin1Char('\n')))
            normalized += QLatin1Char('\n');
        normalized += openFence;
    }
    return normalized;
}

QString formatUserMessage(const QString &text) {
    return normalizeNewlines(text).replace(QLatin1String("\n"), QLatin1String("  \n"));
}

} // namespace ChatMarkdown
