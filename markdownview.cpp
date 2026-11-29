#include "markdownview.h"

#include "apptheme.h"

#include <QAbstractTextDocumentLayout>
#include <QDesktopServices>
#include <QPaintEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QTextFragment>
#include <QTextList>
#include <QTextFrame>
#include <QWheelEvent>

namespace {
constexpr int kUserMessageFrame = QTextFormat::UserProperty;
constexpr qreal kUserMessageSpacing = 8;
constexpr qreal kCodeBlockMargin = 8.0;
constexpr int kWheelStep = 120;
constexpr int kQuoteIndent = 14;
constexpr int kQuoteBarWidth = 3;
constexpr int kQuoteBarGap = 10; // от полосы цитаты до начала текста

int quoteLevel(const QTextBlock &block) {
    return block.blockFormat().intProperty(QTextFormat::BlockQuoteLevel);
}

bool isCodeBlock(const QTextBlock &block) {
    const QTextBlockFormat format = block.blockFormat();
    if (format.hasProperty(QTextFormat::BlockCodeFence) || format.hasProperty(QTextFormat::BlockCodeLanguage))
        return true;
    return block.charFormat().fontFixedPitch();
}

QFont resolveBaseTextFont(QTextDocument *doc) {
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        if (isCodeBlock(block))
            continue;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || fragment.charFormat().fontFixedPitch())
                continue;
            const QFont font = fragment.charFormat().font();
            if (font.pointSizeF() > 0 || font.pixelSize() > 0)
                return font;
        }
    }
    return doc->defaultFont();
}

QString markdownCss(const QPalette &palette) {
    const ThemeColors &c = AppTheme::colors(palette);
    return QStringLiteral(
               "body { color: %1; }"
               "a { color: %2; text-decoration: none; }"
               "a:hover { text-decoration: underline; }"
               "p { margin: 8px 0; }"
               "h1 { font-size: 20pt; border-bottom: 1px solid %3; padding-bottom: 4px; }"
               "h2 { font-size: 16pt; border-bottom: 1px solid %3; padding-bottom: 2px; }"
               "h3 { font-size: 14pt; }"
               "ul, ol { margin-left: 20px; }"
               "pre { border: 1px solid %3; padding: 8px; margin: 12px 0; }"
               "blockquote { color: %1; border-left: 4px solid %4; background-color: %5;"
               "  margin: 8px 0; padding: 6px 10px; border-radius: 4px; }"
               "table { border-collapse: collapse; }"
               "th, td { border: 1px solid %3; padding: 4px 8px; }"
               "hr { border: 0; border-top: 1px solid %3; margin: 12px 0; }")
        .arg(palette.color(QPalette::Text).name(), c.link.name(), c.border.name(),
             c.blockquoteBorder.name(), c.blockquoteBackground.name());
}
} // namespace

class MarkdownCodeHighlighter : public QSyntaxHighlighter {
public:
    explicit MarkdownCodeHighlighter(QTextDocument *parent)
        : QSyntaxHighlighter(parent)
        , keywordPattern(QStringLiteral(
              "\\b(auto|bool|break|case|catch|class|const|continue|def|default|"
              "delete|do|else|enum|export|extends|false|final|finally|for|"
              "foreach|from|function|if|implements|import|inline|interface|"
              "lambda|let|namespace|new|nullptr|null|operator|private|protected|"
              "public|return|static|struct|switch|template|this|throw|true|try|"
              "typedef|typename|using|var|virtual|void|volatile|while)\\b"))
        , stringPatterns{QRegularExpression(QStringLiteral(R"("([^"\\]|\\.)*")")),
                         QRegularExpression(QStringLiteral(R"('([^'\\]|\\.)*')"))}
        , numberPattern(QStringLiteral("\\b\\d+(?:\\.\\d+)?\\b"))
        , lineCommentPatterns{QRegularExpression(QStringLiteral("//[^\\n]*")),
                              QRegularExpression(QStringLiteral("#[^\\n]*"))}
        , blockCommentStart(QStringLiteral("/\\*"))
        , blockCommentEnd(QStringLiteral("\\*/")) {
        keywordFormat.setFontWeight(QFont::Bold);
    }

    void setColors(const ThemeColors &colors) {
        keywordFormat.setForeground(colors.syntaxKeyword);
        stringFormat.setForeground(colors.syntaxString);
        numberFormat.setForeground(colors.syntaxNumber);
        commentFormat.setForeground(colors.syntaxComment);
        rehighlight();
    }

protected:
    void highlightBlock(const QString &text) override {
        setCurrentBlockState(0);
        if (!isCodeBlock(currentBlock()))
            return;

        applyPattern(text, keywordPattern, keywordFormat);
        for (const QRegularExpression &pattern : stringPatterns)
            applyPattern(text, pattern, stringFormat);
        applyPattern(text, numberPattern, numberFormat);
        for (const QRegularExpression &pattern : lineCommentPatterns)
            applyPattern(text, pattern, commentFormat);

        qsizetype start = 0;
        if (previousBlockState() != 1) {
            const QRegularExpressionMatch match = blockCommentStart.match(text);
            start = match.hasMatch() ? match.capturedStart() : -1;
        }
        while (start >= 0) {
            const QRegularExpressionMatch endMatch = blockCommentEnd.match(text, start);
            qsizetype length = 0;
            if (endMatch.hasMatch()) {
                length = endMatch.capturedEnd() - start;
            } else {
                setCurrentBlockState(1);
                length = text.length() - start;
            }
            setFormat(static_cast<int>(start), static_cast<int>(length), commentFormat);
            const QRegularExpressionMatch next = blockCommentStart.match(text, start + length);
            start = next.hasMatch() ? next.capturedStart() : -1;
        }
    }

private:
    void applyPattern(const QString &text, const QRegularExpression &pattern,
                      const QTextCharFormat &format) {
        auto it = pattern.globalMatch(text);
        while (it.hasNext()) {
            const QRegularExpressionMatch match = it.next();
            setFormat(static_cast<int>(match.capturedStart()), static_cast<int>(match.capturedLength()),
                      format);
        }
    }

    QRegularExpression keywordPattern;
    QList<QRegularExpression> stringPatterns;
    QRegularExpression numberPattern;
    QList<QRegularExpression> lineCommentPatterns;
    QRegularExpression blockCommentStart;
    QRegularExpression blockCommentEnd;
    QTextCharFormat keywordFormat;
    QTextCharFormat stringFormat;
    QTextCharFormat numberFormat;
    QTextCharFormat commentFormat;
};

MarkdownView::MarkdownView(QWidget *parent)
    : QTextBrowser(parent) {
    setReadOnly(true);
    // QTextBrowser сам переходит по ссылкам и заменяет документ: для чата это потеря истории.
    setOpenLinks(false);
    connect(this, &QTextBrowser::anchorClicked, this, [](const QUrl &url) {
        const QString scheme = url.scheme().toLower();
        if (scheme == QLatin1String("http") || scheme == QLatin1String("https")
            || scheme == QLatin1String("mailto")) {
            QDesktopServices::openUrl(url);
        }
    });

    QFont baseFont = font();
    baseFont.setPointSize(ChatFonts::pointSize);
    setFont(baseFont);
    document()->setDefaultFont(baseFont);
    document()->setDocumentMargin(8);
    highlighter = new MarkdownCodeHighlighter(document());
    applyThemeColors();
    setChatFonts(ChatFonts());
}

void MarkdownView::applyThemeColors() {
    // Уже вставленный HTML сохраняет старые цвета: владелец перестраивает документ сам.
    document()->setDefaultStyleSheet(markdownCss(palette()));
    highlighter->setColors(AppTheme::colors(palette()));
}

void MarkdownView::setChatFonts(const ChatFonts &fonts) {
    QFont messageFont = font();
    messageFont.setFamilies({fonts.messageFamily, QStringLiteral("Noto Sans"),
                             QStringLiteral("Helvetica"), QStringLiteral("Arial")});
    setFont(messageFont);
    document()->setDefaultFont(messageFont);
    codeFamily = fonts.codeFamily;
    applyBlockStyles();
}

void MarkdownView::setZoomSteps(int steps) {
    const int clamped = qBound(MinZoom, steps, MaxZoom);
    const int delta = clamped - zoom;
    if (delta == 0)
        return;
    if (delta > 0)
        zoomIn(delta);
    else
        zoomOut(-delta);
    zoom = clamped;
    applyBlockStyles();
}

void MarkdownView::insertUserMessage(QTextCursor &cursor, const QString &markdown) {
    QTextFrameFormat format;
    format.setProperty(kUserMessageFrame, true);
    format.setLeftMargin(userMessageLeftMargin());
    format.setTopMargin(kUserMessageSpacing);
    format.setBottomMargin(kUserMessageSpacing);
    format.setPadding(12);
    QTextFrame *frame = cursor.insertFrame(format);
    cursor = frame->firstCursorPosition();
    insertMarkdownBlock(cursor, markdown);
    cursor.movePosition(QTextCursor::End);
}

void MarkdownView::insertMarkdownBlock(QTextCursor &cursor, const QString &markdown) {
    if (cursor.block().length() > 1)
        cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());

    // Вставка фрагмента сливает его первый блок с текущим и теряет формат этого блока:
    // заголовок становится абзацем, первая строка блока кода теряет оформление,
    // а перед списком появляется пустой абзац. Восстанавливаем структуру вручную.
    QTextDocument source;
    source.setMarkdown(markdown, QTextDocument::MarkdownDialectGitHub);
    const QTextBlock first = source.begin();
    const int start = cursor.position();
    if (!first.textList())
        cursor.setBlockFormat(first.blockFormat());
    cursor.insertFragment(QTextDocumentFragment(&source));
    if (first.textList()) {
        const QTextBlock stray = document()->findBlock(start);
        const QTextBlock next = stray.next();
        if (stray.length() == 1 && next.isValid() && next.textList()) {
            QTextCursor merge(next);
            merge.deletePreviousChar();
        }
    }
}

void MarkdownView::applyBlockStyles() {
    QTextDocument *doc = document();
    QTextCharFormat codeFormat;
    codeFormat.setFontFamilies({codeFamily});
    codeFormat.setFontFixedPitch(true);
    const ThemeColors &colors = AppTheme::colors(palette());
    codeFormat.setBackground(colors.codeBackground);
    const QFont baseFont = resolveBaseTextFont(doc);
    if (baseFont.pointSizeF() > 0)
        codeFormat.setFontPointSize(baseFont.pointSizeF());
    else if (baseFont.pixelSize() > 0)
        codeFormat.setProperty(QTextFormat::FontPixelSize, baseFont.pixelSize());

    QTextCharFormat quoteFormat;
    quoteFormat.setForeground(colors.mutedText);

    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        // Импорт Markdown отодвигает цитату на 40px без какой-либо рамки: делаем отступ
        // поменьше, а полосу слева рисует paintEvent.
        if (const int level = quoteLevel(block); level > 0) {
            QTextCursor quoteCursor(block);
            QTextBlockFormat quoteBlockFormat = block.blockFormat();
            quoteBlockFormat.setLeftMargin(kQuoteIndent * level);
            quoteBlockFormat.setRightMargin(0);
            // Соседние строки цитаты идут без абзацных промежутков, как обычный текст.
            if (quoteLevel(block.previous()) > 0)
                quoteBlockFormat.setTopMargin(0);
            if (quoteLevel(block.next()) > 0)
                quoteBlockFormat.setBottomMargin(0);
            quoteCursor.setBlockFormat(quoteBlockFormat);
            quoteCursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            quoteCursor.mergeCharFormat(quoteFormat);
        }

        if (isCodeBlock(block)) {
            QTextCursor blockCursor(block);
            QTextBlockFormat blockFormat = block.blockFormat();
            blockFormat.setBackground(colors.codeBackground);
            const QTextBlock previous = block.previous();
            const QTextBlock next = block.next();
            blockFormat.setTopMargin(!previous.isValid() || !isCodeBlock(previous) ? kCodeBlockMargin : 0.0);
            blockFormat.setBottomMargin(!next.isValid() || !isCodeBlock(next) ? kCodeBlockMargin : 0.0);
            blockCursor.setBlockFormat(blockFormat);
            blockCursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            blockCursor.mergeCharFormat(codeFormat);
            continue;
        }

        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || !fragment.charFormat().fontFixedPitch())
                continue;
            QTextCursor cursor(doc);
            cursor.setPosition(fragment.position());
            cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
            cursor.mergeCharFormat(codeFormat);
        }
    }
}

void MarkdownView::changeEvent(QEvent *event) {
    QTextBrowser::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && highlighter) {
        applyThemeColors();
        applyBlockStyles();
        viewport()->update();
    }
}

void MarkdownView::resizeEvent(QResizeEvent *event) {
    QTextBrowser::resizeEvent(event);
    const qreal leftMargin = userMessageLeftMargin();
    for (QTextFrame *frame : document()->rootFrame()->childFrames()) {
        QTextFrameFormat format = frame->frameFormat();
        if (format.boolProperty(kUserMessageFrame) && format.leftMargin() != leftMargin) {
            format.setLeftMargin(leftMargin);
            frame->setFrameFormat(format);
        }
    }
}

void MarkdownView::paintEvent(QPaintEvent *event) {
    {
        QPainter painter(viewport());
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(AppTheme::colors(palette()).userMessageBackground);
        const QScrollBar *horizontalBar = horizontalScrollBar();
        const int scrollX = isRightToLeft() ? horizontalBar->maximum() - horizontalBar->value()
                                            : horizontalBar->value();
        for (QTextFrame *frame : document()->rootFrame()->childFrames()) {
            const QTextFrameFormat format = frame->frameFormat();
            if (!format.boolProperty(kUserMessageFrame))
                continue;
            QRectF rect = document()->documentLayout()->frameBoundingRect(frame);
            rect.adjust(format.leftMargin(), kUserMessageSpacing, 0, -kUserMessageSpacing);
            rect.translate(-scrollX, -verticalScrollBar()->value());
            if (rect.intersects(event->rect()))
                painter.drawRoundedRect(rect, 12, 12);
        }
        paintQuoteBars(painter, event->rect());
    }
    QTextBrowser::paintEvent(event);
}

void MarkdownView::paintQuoteBars(QPainter &painter, const QRect &area) {
    const QColor color = AppTheme::colors(palette()).strongBorder;
    for (QTextBlock block = document()->begin(); block.isValid(); block = block.next()) {
        const int level = quoteLevel(block);
        if (level <= 0)
            continue;
        // Координаты текста берутся у курсора: они уже учитывают отступы, рамки и прокрутку.
        const QRect first = cursorRect(QTextCursor(block));
        QTextCursor endCursor(block);
        endCursor.movePosition(QTextCursor::EndOfBlock);
        int bottom = cursorRect(endCursor).bottom() + 1;
        // Строки одной цитаты соединяются сплошной полосой: целые координаты без сглаживания
        // стыкуются без просветов.
        const QTextBlock next = block.next();
        if (next.isValid() && quoteLevel(next) >= level)
            bottom = cursorRect(QTextCursor(next)).top();
        for (int i = 0; i < level; ++i) {
            const int x = first.left() - kQuoteBarGap - kQuoteIndent * (level - 1 - i);
            const QRect bar(x, first.top(), kQuoteBarWidth, bottom - first.top());
            if (bar.intersects(area))
                painter.fillRect(bar, color);
        }
    }
}

void MarkdownView::wheelEvent(QWheelEvent *event) {
    if (!event->modifiers().testFlag(Qt::ControlModifier)) {
        QTextBrowser::wheelEvent(event);
        return;
    }
    event->accept();
    int delta = event->angleDelta().y();
    if (delta == 0)
        delta = event->pixelDelta().y();
    // Тачпады присылают много мелких событий: копим их до шага колеса.
    wheelAccumulator += delta;
    const int steps = wheelAccumulator / kWheelStep;
    if (steps == 0)
        return;
    wheelAccumulator -= steps * kWheelStep;

    const int previous = zoom;
    setZoomSteps(zoom + steps);
    if (zoom != previous)
        emit zoomStepsChanged(zoom);
}

qreal MarkdownView::userMessageLeftMargin() const {
    return (viewport()->width() - 2 * document()->documentMargin()) * 0.25;
}
