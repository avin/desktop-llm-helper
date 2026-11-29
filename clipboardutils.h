#ifndef CLIPBOARDUTILS_H
#define CLIPBOARDUTILS_H

#include <QString>

#include <memory>

class QMimeData;

namespace ClipboardUtils {

// Снимок содержимого буфера обмена для последующего восстановления.
class Snapshot {
public:
    Snapshot();
    ~Snapshot();

    void save();
    void restore() const;
    void clear();
    bool isValid() const { return valid; }

private:
    std::unique_ptr<QMimeData> data;
    bool wasEmpty = true;
    bool valid = false;
};

// Помещает текст в буфер; excludeFromHistory скрывает его из истории буфера Windows (Win+V).
bool setText(const QString &text, bool excludeFromHistory);

// Копирует выделение активного приложения через Ctrl+C и возвращает текст.
// Пустая строка, если выделения нет или приложение не ответило за timeoutMs.
QString captureSelectedText(int timeoutMs = 1000);

// Вставляет содержимое буфера в активное приложение через Ctrl+V.
void sendPasteShortcut();

} // namespace ClipboardUtils

#endif // CLIPBOARDUTILS_H
