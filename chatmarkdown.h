#ifndef CHATMARKDOWN_H
#define CHATMARKDOWN_H

#include <QString>
#include <QStringList>

namespace ChatMarkdown {

// Нормализует переводы строк и закрывает незакрытый блок кода (``` или ~~~).
QString normalizeAssistantBlock(const QString &markdown);
// Сохраняет одиночные переводы строк пользовательского сообщения при рендеринге Markdown.
QString formatUserMessage(const QString &text);
// Первые непустые строки цитаты без крайних пробелов. *truncated - остались ли еще строки.
QStringList quoteLines(const QString &text, int maxLines, bool *truncated = nullptr);
// Короткое превью цитаты для истории: блок цитаты Markdown из первых строк, длинные строки
// обрезаются. Символы разметки экранируются, чтобы код из выделения не превращался в форматирование.
QString formatQuotePreview(const QString &text, int maxLines, int maxLineChars);

} // namespace ChatMarkdown

#endif // CHATMARKDOWN_H
