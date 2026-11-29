#include "chatwindow.h"

#include "apptheme.h"
#include "chatmarkdown.h"
#include "markdownview.h"
#include "screenutils.h"

#include <QAbstractTextDocumentLayout>
#include <QCloseEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
constexpr int kRenderIntervalMs = 50;
constexpr int kReplyIndicatorIntervalMs = 500;
constexpr int kMaxInputLines = 5;
constexpr int kDefaultWidth = 600;
constexpr int kDefaultHeight = 320;
constexpr int kQuoteCollapsedLines = 2;
constexpr int kQuoteExpandedMaxLines = 10;
constexpr int kQuoteHistoryLines = 3;
constexpr int kQuoteHistoryLineChars = 120;

const QString kSendGlyph = QStringLiteral("➜");
const QString kStopGlyph = QStringLiteral("■");

// Начинает новый пустой абзац, чтобы соседние сообщения не склеивались в один блок.
void startNewBlock(QTextCursor &cursor) {
    if (cursor.block().length() > 1)
        cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
}
} // namespace

ChatWindow::ChatWindow(const TaskDefinition &taskDefinition, const AppSettings &appSettings,
                       QWidget *parent)
    : QWidget(parent, Qt::Window)
    , task(taskDefinition)
    , settings(appSettings)
    , request(new LlmRequest(this))
    , renderTimer(new QTimer(this))
    , replyIndicatorTimer(new QTimer(this)) {
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("LLM Response"));
    setMinimumSize(320, 160);
    buildUi();

    renderTimer->setSingleShot(true);
    renderTimer->setInterval(kRenderIntervalMs);
    connect(renderTimer, &QTimer::timeout, this, &ChatWindow::render);
    replyIndicatorTimer->setInterval(kReplyIndicatorIntervalMs);
    connect(replyIndicatorTimer, &QTimer::timeout, this, &ChatWindow::animateReplyIndicator);

    connect(request, &LlmRequest::textReceived, this, &ChatWindow::handleTextReceived);
    connect(request, &LlmRequest::finished, this, &ChatWindow::handleRequestFinished);

    view->setChatFonts(settings.chatFonts);
    view->setZoomSteps(task.responseZoom);
    connect(view, &MarkdownView::zoomStepsChanged, this, [this](int zoom) {
        emit responsePrefsChanged(size(), zoom);
    });
    resize(task.responseWidth > 0 ? task.responseWidth : kDefaultWidth,
           task.responseHeight > 0 ? task.responseHeight : kDefaultHeight);
    moveNearCursor(this);
}

void ChatWindow::buildUi() {
    auto *layout = new QVBoxLayout(this);

    view = new MarkdownView(this);
    view->setObjectName(QStringLiteral("chatView"));
    layout->addWidget(view, 1);

    QScrollBar *bar = view->verticalScrollBar();
    connect(bar, &QScrollBar::actionTriggered, this, &ChatWindow::handleUserScroll);
    connect(bar, &QScrollBar::sliderPressed, this, [this]() { scrollDragActive = true; });
    connect(bar, &QScrollBar::sliderReleased, this, [this]() {
        scrollDragActive = false;
        if (renderPending)
            render();
    });

    auto *inputRow = new QWidget(this);
    auto *inputLayout = new QHBoxLayout(inputRow);
    inputLayout->setContentsMargins(0, 0, 0, 0);
    inputLayout->setSpacing(6);

    input = new QPlainTextEdit(inputRow);
    input->setObjectName(QStringLiteral("chatInput"));
    input->setPlaceholderText(tr("Type a follow-up message"));
    input->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    input->setTabChangesFocus(true);
    input->installEventFilter(this);
    connect(input, &QPlainTextEdit::textChanged, this, &ChatWindow::updateActionButton);
    connect(input->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
            this, &ChatWindow::updateInputHeight);
    inputLayout->addWidget(input, 1);

    actionButton = new QPushButton(kSendGlyph, inputRow);
    actionButton->setObjectName(QStringLiteral("chatActionButton"));
    QFont actionFont = actionButton->font();
    actionFont.setFamilies({QStringLiteral("Segoe UI Symbol"), QStringLiteral("Segoe MDL2 Assets"),
                            QStringLiteral("Segoe UI")});
    actionFont.setPointSize(13);
    actionButton->setFont(actionFont);
    actionButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    actionButton->setFixedWidth(44);
    connect(actionButton, &QPushButton::clicked, this, [this]() {
        if (requestInFlight)
            cancelRequest();
        else
            sendFollowUpMessage();
    });
    inputLayout->addWidget(actionButton, 0);

    buildQuoteChip();
    layout->addWidget(quoteChip, 0);
    layout->addWidget(inputRow, 0);

    applyThemeStyles();
    updateInputHeight();
    updateActionButton();
}

void ChatWindow::buildQuoteChip() {
    // Цитата выделения над полем ввода: пользователь дописывает к ней вопрос и отправляет.
    quoteChip = new QFrame(this);
    quoteChip->setObjectName(QStringLiteral("quoteChip"));
    auto *chipLayout = new QHBoxLayout(quoteChip);
    chipLayout->setContentsMargins(8, 4, 2, 4);
    chipLayout->setSpacing(4);

    quoteScroll = new QScrollArea(quoteChip);
    quoteScroll->setFrameShape(QFrame::NoFrame);
    quoteScroll->setWidgetResizable(true);
    quoteScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    quoteScroll->setStyleSheet(
        QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));

    quoteLabel = new QLabel(quoteScroll);
    quoteLabel->setObjectName(QStringLiteral("quoteLabel"));
    quoteLabel->setTextFormat(Qt::PlainText);
    quoteLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    quoteLabel->setCursor(Qt::PointingHandCursor);
    quoteLabel->installEventFilter(this);
    quoteScroll->setWidget(quoteLabel);
    chipLayout->addWidget(quoteScroll, 1);

    auto *removeButton = new QToolButton(quoteChip);
    removeButton->setObjectName(QStringLiteral("quoteRemoveButton"));
    removeButton->setText(QStringLiteral("✕"));
    removeButton->setToolTip(tr("Remove quote"));
    removeButton->setAutoRaise(true);
    removeButton->setFocusPolicy(Qt::NoFocus);
    connect(removeButton, &QToolButton::clicked, this, &ChatWindow::removeQuote);
    chipLayout->addWidget(removeButton, 0, Qt::AlignTop);

    quoteChip->hide();
}

void ChatWindow::applyThemeStyles() {
    const QPalette pal = palette();
    const ThemeColors &c = AppTheme::colors(pal);
    input->setStyleSheet(QStringLiteral("QPlainTextEdit { background-color: %1; border: 1px solid %2; padding: 4px; }")
                             .arg(pal.color(QPalette::Base).name(), pal.color(QPalette::Mid).name()));

    QColor disabledText = c.buttonText;
    disabledText.setAlpha(110);
    QColor disabledBackground = c.buttonBackground;
    disabledBackground.setAlpha(160);
    actionButton->setStyleSheet(
        QStringLiteral("QPushButton { text-align: center; padding: 0 0 2px 0; border: 1px solid %1;"
                       "  background-color: %2; color: %3; }"
                       "QPushButton:hover:enabled { background-color: %4; }"
                       "QPushButton:pressed:enabled { background-color: %5; }"
                       "QPushButton:disabled { color: %6; border: 1px solid %7; background-color: %8; }")
            .arg(c.strongBorder.name(), c.buttonBackground.name(), c.buttonText.name(),
                 c.buttonHover.name(), c.buttonPressed.name(), disabledText.name(QColor::HexArgb),
                 c.disabledBorder.name(), disabledBackground.name(QColor::HexArgb)));

    quoteChip->setStyleSheet(
        QStringLiteral("QFrame#quoteChip { background-color: %1; border-left: 3px solid %2; }")
            .arg(c.subtleBackground.name(), c.strongBorder.name()));
    quoteLabel->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(c.mutedText.name()));
}

void ChatWindow::setQuote(const QString &text) {
    quoteText = text.trimmed().isEmpty() ? QString() : text;
    quoteExpanded = false;
    quoteChip->setVisible(!quoteText.isEmpty());
    updateQuoteView();
    updateInputPlaceholder();
    updateActionButton();
}

void ChatWindow::removeQuote() {
    setQuote(QString());
    input->setFocus(Qt::OtherFocusReason);
}

void ChatWindow::toggleQuoteExpanded() {
    quoteExpanded = !quoteExpanded;
    updateQuoteView();
}

void ChatWindow::updateQuoteView() {
    if (quoteText.isEmpty())
        return;
    const QFontMetrics metrics(quoteLabel->font());
    const int lineHeight = metrics.lineSpacing();
    const int width = qMax(50, quoteScroll->viewport()->width());

    if (quoteExpanded) {
        quoteLabel->setWordWrap(true);
        quoteLabel->setText(quoteText);
        quoteLabel->setToolTip(tr("Click to collapse"));
        quoteScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        const int fullHeight = quoteLabel->heightForWidth(width);
        quoteScroll->setFixedHeight(qMin(fullHeight, lineHeight * kQuoteExpandedMaxLines));
        return;
    }

    // Свернутая цитата: первые строки, каждая обрезана по ширине с многоточием.
    bool truncated = false;
    QStringList lines = ChatMarkdown::quoteLines(quoteText, kQuoteCollapsedLines, &truncated);
    for (int i = 0; i < lines.size(); ++i) {
        QString line = lines.at(i);
        if (truncated && i == lines.size() - 1)
            line += QStringLiteral(" ...");
        lines[i] = metrics.elidedText(line, Qt::ElideRight, width);
    }
    quoteLabel->setWordWrap(false);
    quoteLabel->setText(lines.join(QLatin1Char('\n')));
    quoteLabel->setToolTip(tr("Click to show the full text"));
    quoteScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    quoteScroll->verticalScrollBar()->setValue(0);
    quoteScroll->setFixedHeight(lineHeight * qMax(1, int(lines.size())) + 2);
}

void ChatWindow::updateInputPlaceholder() {
    if (!waitingForQuestion)
        input->setPlaceholderText(tr("Type a follow-up message"));
    else if (quoteText.isEmpty())
        input->setPlaceholderText(tr("Type a message"));
    else
        input->setPlaceholderText(tr("Ask about the quoted text, or press Enter to send it as is"));
}

void ChatWindow::start(const QString &selectedText) {
    transcript.clear();
    waitingForQuestion = task.waitForQuestion;
    if (waitingForQuestion)
        setQuote(LlmApi::applyCharLimit(selectedText, settings.maxChars));
    else
        history = LlmApi::buildInitialMessages(task.prompt, selectedText, settings.maxChars);

    show();
    // Размер рамки окна известен только после показа.
    keepOnScreen(this);
    raise();
    activateWindow();
    input->setFocus(Qt::OtherFocusReason);
    if (waitingForQuestion) {
        // Ширина области цитаты известна только после компоновки показанного окна.
        QTimer::singleShot(0, this, &ChatWindow::updateQuoteView);
        return;
    }
    sendRequest();
}

void ChatWindow::setChatFonts(const ChatFonts &fonts) {
    settings.chatFonts = fonts;
    view->setChatFonts(fonts);
}

void ChatWindow::sendFollowUpMessage() {
    if (requestInFlight)
        return;
    const QString text = input->toPlainText().trimmed();
    if (waitingForQuestion) {
        sendFirstQuestion(text);
        return;
    }
    if (text.isEmpty())
        return;

    const QString limited = LlmApi::applyCharLimit(text, settings.maxChars);
    history.append({QStringLiteral("user"), limited});
    transcript.append({Entry::Kind::User, limited});
    input->clear();
    sendRequest();
}

void ChatWindow::sendFirstQuestion(const QString &question) {
    if (question.isEmpty() && quoteText.isEmpty())
        return;
    history = LlmApi::buildQuestionMessages(task.prompt, quoteText, question, settings.maxChars);
    transcript.append({Entry::Kind::User, LlmApi::applyCharLimit(question, settings.maxChars), quoteText});
    waitingForQuestion = false;
    quoteText.clear();
    quoteChip->hide();
    input->clear();
    updateInputPlaceholder();
    sendRequest();
}

void ChatWindow::sendRequest() {
    pendingText.clear();
    // Начало нового ответа удерживается у верхнего края, пока пользователь не прокрутит сам.
    anchorNextResponse = true;
    scrollAnchorOffset = qRound(view->document()->documentMargin());
    replyIndicatorVisible = true;
    replyDotCount = 3;
    replyIndicatorTimer->start();
    setRequestInFlight(true);
    render();
    request->start(LlmRequest::chatCompletionOptions(history, task, settings, true));
}

void ChatWindow::cancelRequest() {
    request->cancel();
}

void ChatWindow::handleTextReceived(const QString &delta) {
    pendingText += delta;
    if (replyIndicatorVisible) {
        replyIndicatorVisible = false;
        replyIndicatorTimer->stop();
    }
    scheduleRender();
}

void ChatWindow::handleRequestFinished(const LlmRequest::Result &result) {
    replyIndicatorVisible = false;
    replyIndicatorTimer->stop();

    const bool hasText = !result.text.trimmed().isEmpty();
    if (hasText) {
        transcript.append({Entry::Kind::Assistant, ChatMarkdown::normalizeAssistantBlock(result.text)});
        history.append({QStringLiteral("assistant"), result.text});
    }

    switch (result.status) {
    case LlmRequest::Status::Success:
        if (result.finishReason == QLatin1String("length")) {
            transcript.append({Entry::Kind::Notice,
                               tr("The response was cut off because it reached the max tokens limit.")});
        }
        break;
    case LlmRequest::Status::Canceled:
        transcript.append({Entry::Kind::Notice, tr("Response canceled.")});
        break;
    case LlmRequest::Status::Failed:
        transcript.append({Entry::Kind::Error, result.errorMessage});
        break;
    }

    pendingText.clear();
    setRequestInFlight(false);
    render();
}

void ChatWindow::setRequestInFlight(bool inFlight) {
    requestInFlight = inFlight;
    updateActionButton();
    if (!inFlight && isActiveWindow())
        input->setFocus(Qt::OtherFocusReason);
}

void ChatWindow::updateActionButton() {
    if (requestInFlight) {
        actionButton->setText(kStopGlyph);
        actionButton->setToolTip(tr("Stop (Esc)"));
        actionButton->setEnabled(true);
        return;
    }
    actionButton->setText(kSendGlyph);
    actionButton->setToolTip(tr("Send (Enter)"));
    // Пока окно ждет вопроса, Enter без текста отправляет одну цитату, как обычная задача.
    const bool canSendQuote = waitingForQuestion && !quoteText.isEmpty();
    actionButton->setEnabled(canSendQuote || !input->toPlainText().trimmed().isEmpty());
}

void ChatWindow::updateInputHeight() {
    // Рамка и отступы из таблицы стилей учитываются только после полировки виджета.
    input->ensurePolished();
    QTextDocument *doc = input->document();
    int visualLines = 0;
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        const QTextLayout *layout = block.layout();
        visualLines += layout ? qMax(1, layout->lineCount()) : 1;
    }
    // Полоса прокрутки нужна, только когда текст не помещается в максимальную высоту.
    input->setVerticalScrollBarPolicy(visualLines > kMaxInputLines ? Qt::ScrollBarAsNeeded
                                                                   : Qt::ScrollBarAlwaysOff);
    visualLines = qBound(1, visualLines, kMaxInputLines);

    const int lineHeight = QFontMetrics(input->font()).lineSpacing();
    const int padding = input->frameWidth() * 2 + qRound(doc->documentMargin()) * 2 + 4;
    const int targetHeight = lineHeight * visualLines + padding;
    if (input->height() != targetHeight)
        input->setFixedHeight(targetHeight);
    actionButton->setFixedHeight(targetHeight);
}

void ChatWindow::scheduleRender() {
    // Во время стриминга перестраиваем документ не чаще раза в kRenderIntervalMs.
    if (!renderTimer->isActive())
        renderTimer->start();
}

void ChatWindow::render() {
    renderTimer->stop();
    QScrollBar *bar = view->verticalScrollBar();
    if (scrollDragActive || bar->isSliderDown()) {
        renderPending = true;
        return;
    }
    renderPending = false;

    QTextDocument *doc = view->document();
    doc->clear();
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    for (const Entry &entry : transcript) {
        switch (entry.kind) {
        case Entry::Kind::User: {
            QStringList parts;
            if (!entry.quote.isEmpty())
                parts.append(ChatMarkdown::formatQuotePreview(entry.quote, kQuoteHistoryLines,
                                                              kQuoteHistoryLineChars));
            if (!entry.text.isEmpty())
                parts.append(ChatMarkdown::formatUserMessage(entry.text));
            view->insertUserMessage(cursor, parts.join(QLatin1String("\n\n")));
            break;
        }
        case Entry::Kind::Assistant:
            view->insertMarkdownBlock(cursor, entry.text);
            break;
        case Entry::Kind::Notice:
            startNewBlock(cursor);
            cursor.insertHtml(QStringLiteral("<p style=\"color:%1;\"><i>%2</i></p>")
                                  .arg(AppTheme::colors(view->palette()).mutedText.name(),
                                       entry.text.toHtmlEscaped()));
            break;
        case Entry::Kind::Error:
            startNewBlock(cursor);
            cursor.insertHtml(QStringLiteral("<p style=\"color:%1;\"><b>%2</b> %3</p>")
                                  .arg(AppTheme::colors(view->palette()).errorText.name(),
                                       tr("Error:").toHtmlEscaped(), entry.text.toHtmlEscaped()));
            break;
        }
    }

    const QString pending = pendingReplyMarkdown();
    if (!pending.isEmpty())
        startNewBlock(cursor);
    if (anchorNextResponse) {
        scrollAnchorPosition = cursor.position();
        anchorNextResponse = false;
    }
    if (!pending.isEmpty())
        view->insertMarkdownBlock(cursor, pending);
    cursor.endEditBlock();
    view->applyBlockStyles();

    QTextCursor anchor(doc);
    anchor.setPosition(qBound(0, scrollAnchorPosition, doc->characterCount() - 1));
    const int anchorTop = view->cursorRect(anchor).top();
    bar->setValue(bar->value() + anchorTop - scrollAnchorOffset);
}

void ChatWindow::handleUserScroll() {
    QScrollBar *bar = view->verticalScrollBar();
    // Позиция ползунка меняется раньше, чем прокручивается область просмотра.
    const int delta = bar->sliderPosition() - bar->value();
    if (delta == 0)
        return;
    const QTextCursor cursor = view->cursorForPosition(QPoint(0, delta));
    anchorNextResponse = false;
    scrollAnchorPosition = cursor.position();
    scrollAnchorOffset = view->cursorRect(cursor).top() - delta;
}

void ChatWindow::animateReplyIndicator() {
    if (!replyIndicatorVisible)
        return;
    replyDotCount = (replyDotCount % 3) + 1;
    render();
}

QString ChatWindow::pendingReplyMarkdown() const {
    QString text = ChatMarkdown::normalizeAssistantBlock(pendingText);
    if (replyIndicatorVisible) {
        if (!text.isEmpty() && !text.endsWith(QLatin1String("\n\n")))
            text += QLatin1String("\n\n");
        text += tr("Replying") + QString(replyDotCount, QLatin1Char('.'));
    }
    return text;
}

bool ChatWindow::eventFilter(QObject *watched, QEvent *event) {
    // Высота зависит от рамки и шрифта, которые меняются при полировке и показе виджета,
    // а сигнал documentSizeChanged в этом случае не приходит.
    if (watched == input && (event->type() == QEvent::Show || event->type() == QEvent::StyleChange
                             || event->type() == QEvent::FontChange)) {
        QTimer::singleShot(0, this, &ChatWindow::updateInputHeight);
    }
    if (watched == quoteLabel && event->type() == QEvent::MouseButtonRelease
        && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        toggleQuoteExpanded();
        return true;
    }
    if (watched == input && event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        const bool isEnter = keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter;
        if (isEnter && !keyEvent->modifiers().testFlag(Qt::ShiftModifier)) {
            sendFollowUpMessage();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ChatWindow::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        // Esc сначала останавливает ответ, повторное нажатие закрывает окно.
        if (requestInFlight)
            cancelRequest();
        else
            close();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void ChatWindow::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() != QEvent::PaletteChange || !quoteLabel)
        return;
    applyThemeStyles();
    // Дочерние виджеты получают новую палитру позже окна: перестраиваем документ после них.
    scheduleRender();
}

void ChatWindow::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    if (quoteChip->isVisible())
        QTimer::singleShot(0, this, &ChatWindow::updateQuoteView);
    if (isVisible())
        emit responsePrefsChanged(event->size(), view->zoomSteps());
}

void ChatWindow::closeEvent(QCloseEvent *event) {
    request->cancel();
    emit closed();
    QWidget::closeEvent(event);
}
