#ifndef CHATMARKDOWN_H
#define CHATMARKDOWN_H

#include <QString>

namespace ChatMarkdown {

// Нормализует переводы строк и закрывает незакрытый блок кода (``` или ~~~).
QString normalizeAssistantBlock(const QString &markdown);
// Сохраняет одиночные переводы строк пользовательского сообщения при рендеринге Markdown.
QString formatUserMessage(const QString &text);

} // namespace ChatMarkdown

#endif // CHATMARKDOWN_H
