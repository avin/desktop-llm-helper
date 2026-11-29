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

QString escapeMarkdown(const QString &text) {
    QString escaped;
    escaped.reserve(text.size() * 2);
    for (const QChar ch : text) {
        // CommonMark позволяет экранировать обратной косой чертой любой знак ASCII.
        if (ch.unicode() < 128 && (ch.isPunct() || ch.isSymbol()))
            escaped += QLatin1Char('\\');
        escaped += ch;
    }
    return escaped;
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

QStringList quoteLines(const QString &text, int maxLines, bool *truncated) {
    QStringList lines;
    bool more = false;
    const QStringList all = normalizeNewlines(text).split(QLatin1Char('\n'));
    for (const QString &line : all) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;
        if (lines.size() == maxLines) {
            more = true;
            break;
        }
        lines.append(trimmed);
    }
    if (truncated)
        *truncated = more;
    return lines;
}

QString formatQuotePreview(const QString &text, int maxLines, int maxLineChars) {
    bool truncated = false;
    const QStringList lines = quoteLines(text, maxLines, &truncated);
    QStringList quoted;
    for (int i = 0; i < lines.size(); ++i) {
        QString line = lines.at(i);
        const bool cut = line.size() > maxLineChars;
        if (cut)
            line = line.left(maxLineChars).trimmed();
        QString formatted = QStringLiteral("> ") + escapeMarkdown(line);
        if (cut || (truncated && i == lines.size() - 1))
            formatted += QLatin1String("...");
        quoted.append(formatted);
    }
    return quoted.join(QLatin1String("  \n"));
}

} // namespace ChatMarkdown
