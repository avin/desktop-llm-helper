#ifndef MARKDOWNVIEW_H
#define MARKDOWNVIEW_H

#include <QTextBrowser>

#include "configstore.h"

class MarkdownCodeHighlighter;
class QPainter;
class QTextCursor;

// Просмотр ответа модели: Markdown, подсветка кода, "пузыри" сообщений пользователя, масштаб.
class MarkdownView : public QTextBrowser {
    Q_OBJECT

public:
    static constexpr int MinZoom = TaskDefinition::MinResponseZoom;
    static constexpr int MaxZoom = TaskDefinition::MaxResponseZoom;

    explicit MarkdownView(QWidget *parent = nullptr);

    void setChatFonts(const ChatFonts &fonts);
    void setZoomSteps(int steps);
    int zoomSteps() const { return zoom; }

    void insertUserMessage(QTextCursor &cursor, const QString &markdown);
    // Вставляет Markdown с нового абзаца, сохраняя формат первого блока.
    void insertMarkdownBlock(QTextCursor &cursor, const QString &markdown);
    // Оформление, которого нет в Markdown-импорте Qt: блоки кода и цитаты. Вызывать после вставки.
    void applyBlockStyles();

signals:
    void zoomStepsChanged(int steps);

protected:
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    void applyThemeColors();
    qreal userMessageLeftMargin() const;
    void paintQuoteBars(QPainter &painter, const QRect &area);

    MarkdownCodeHighlighter *highlighter = nullptr;
    QString codeFamily;
    int zoom = 0;
    int wheelAccumulator = 0;
};

#endif // MARKDOWNVIEW_H
