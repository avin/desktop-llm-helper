#ifndef CHATWINDOW_H
#define CHATWINDOW_H

#include <QList>
#include <QString>
#include <QWidget>

#include "configstore.h"
#include "llmapi.h"
#include "llmrequest.h"

class MarkdownView;
class QPlainTextEdit;
class QPushButton;
class QTimer;

// Окно ответа задачи в режиме "Show Answer in Window": потоковый ответ и продолжение диалога.
class ChatWindow : public QWidget {
    Q_OBJECT

public:
    ChatWindow(const TaskDefinition &task, const AppSettings &settings, QWidget *parent = nullptr);

    void start(const QString &selectedText);
    void setChatFonts(const ChatFonts &fonts);
    bool isRequestInFlight() const { return requestInFlight; }

signals:
    void responsePrefsChanged(const QSize &size, int zoom);
    void closed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    struct Entry {
        enum class Kind { User, Assistant, Notice, Error };
        Kind kind;
        QString text;
    };

    void buildUi();
    void sendFollowUpMessage();
    void sendRequest();
    void cancelRequest();
    void handleTextReceived(const QString &delta);
    void handleRequestFinished(const LlmRequest::Result &result);
    void setRequestInFlight(bool inFlight);
    void updateActionButton();
    void updateInputHeight();
    void scheduleRender();
    void render();
    void handleUserScroll();
    void animateReplyIndicator();
    QString pendingReplyMarkdown() const;

    TaskDefinition task;
    AppSettings settings;
    LlmRequest *request;
    MarkdownView *view = nullptr;
    QPlainTextEdit *input = nullptr;
    QPushButton *actionButton = nullptr;
    QTimer *renderTimer;
    QTimer *replyIndicatorTimer;

    QList<LlmApi::ChatMessage> history;
    QList<Entry> transcript;
    QString pendingText;
    int replyDotCount = 3;
    bool requestInFlight = false;
    bool replyIndicatorVisible = false;
    bool scrollDragActive = false;
    bool renderPending = false;
    bool anchorNextResponse = false;
    int scrollAnchorPosition = 0;
    int scrollAnchorOffset = 0;
};

#endif // CHATWINDOW_H
