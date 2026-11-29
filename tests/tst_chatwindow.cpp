#include "apptheme.h"
#include "chatmarkdown.h"
#include "chatwindow.h"
#include "fakehttpserver.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QStyleFactory>
#include <QSignalSpy>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTextList>
#include <QToolButton>
#include <QtTest>

namespace {
QByteArray sseDelta(const QString &text, const QString &finishReason = QString()) {
    QJsonObject choice{{"delta", QJsonObject{{"content", text}}}};
    if (!finishReason.isEmpty())
        choice.insert("finish_reason", finishReason);
    return "data: " + QJsonDocument(QJsonObject{{"choices", QJsonArray{choice}}}).toJson(QJsonDocument::Compact)
        + "\n\n";
}

QJsonArray sentMessages(const FakeHttpServer::Request &request) {
    return QJsonDocument::fromJson(request.body).object().value("messages").toArray();
}
} // namespace

class TestChatWindow : public QObject {
    Q_OBJECT

private:
    FakeHttpServer *server = nullptr;
    QPointer<ChatWindow> window;

    ChatWindow *createWindow(const QString &prompt = QStringLiteral("You are a test."),
                             bool waitForQuestion = false) {
        ProviderDefinition provider;
        provider.id = QStringLiteral("test");
        provider.apiEndpoint = server->baseUrl();
        provider.apiKey = QStringLiteral("key");
        AppSettings settings;
        settings.providers = {provider};
        settings.defaultModel.providerId = provider.id;
        settings.defaultModel.modelName = QStringLiteral("test-model");
        TaskDefinition task;
        task.prompt = prompt;
        task.insertMode = false;
        task.waitForQuestion = waitForQuestion;
        window = new ChatWindow(task, settings);
        return window;
    }

    QString transcript() const { return window->findChild<QTextBrowser *>("chatView")->toPlainText(); }
    QPlainTextEdit *input() const { return window->findChild<QPlainTextEdit *>("chatInput"); }
    QWidget *quoteChip() const { return window->findChild<QWidget *>("quoteChip"); }
    QPushButton *actionButton() const { return window->findChild<QPushButton *>("chatActionButton"); }

private slots:
    void init() {
        server = new FakeHttpServer;
        QVERIFY(server->listen());
    }

    void cleanup() {
        if (window) {
            window->close();
            delete window;
        }
        delete server;
        server = nullptr;
    }

    void streamsAnswerAndContinuesConversation() {
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("Hi ")), sseDelta(QStringLiteral("there.")),
                                             "data: [DONE]\n\n"}, 20));
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("Second answer.")), "data: [DONE]\n\n"}));

        ChatWindow *chat = createWindow();
        chat->start(QStringLiteral("selected text"));
        QVERIFY(chat->isVisible());
        QVERIFY(chat->isRequestInFlight());
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        QVERIFY2(transcript().contains(QStringLiteral("Hi there.")), qPrintable(transcript()));
        QVERIFY(!transcript().contains(QStringLiteral("Replying")));

        QJsonArray messages = sentMessages(server->requests.at(0));
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages.at(0).toObject().value("role").toString(), QStringLiteral("system"));
        QCOMPARE(messages.at(1).toObject().value("content").toString(), QStringLiteral("selected text"));
        QCOMPARE(QJsonDocument::fromJson(server->requests.at(0).body).object().value("stream").toBool(), true);

        // Shift+Enter переносит строку, Enter отправляет сообщение.
        input()->setFocus();
        QTest::keyClicks(input(), QStringLiteral("line one"));
        QTest::keyClick(input(), Qt::Key_Return, Qt::ShiftModifier);
        QTest::keyClicks(input(), QStringLiteral("line two"));
        QCOMPARE(server->requests.size(), 1);
        QTest::keyClick(input(), Qt::Key_Return);
        QVERIFY(input()->toPlainText().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(server->requests.size(), 2, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);

        messages = sentMessages(server->requests.at(1));
        QCOMPARE(messages.size(), 4);
        QCOMPARE(messages.at(2).toObject().value("role").toString(), QStringLiteral("assistant"));
        QCOMPARE(messages.at(2).toObject().value("content").toString(), QStringLiteral("Hi there."));
        QCOMPARE(messages.at(3).toObject().value("role").toString(), QStringLiteral("user"));
        QCOMPARE(messages.at(3).toObject().value("content").toString(), QStringLiteral("line one\nline two"));

        const QString text = transcript();
        QVERIFY2(text.contains(QStringLiteral("line one")), qPrintable(text));
        QVERIFY2(text.indexOf(QStringLiteral("Hi there.")) < text.indexOf(QStringLiteral("Second answer.")),
                 qPrintable(text));
    }

    void placeholderPutsSelectedTextIntoPrompt() {
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("Bonjour.")), "data: [DONE]\n\n"}));
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("Salut.")), "data: [DONE]\n\n"}));

        ChatWindow *chat = createWindow(QStringLiteral("Translate to French: {{text}}"));
        chat->start(QStringLiteral("Hello."));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);

        QJsonArray messages = sentMessages(server->requests.at(0));
        QCOMPARE(messages.size(), 1);
        QCOMPARE(messages.at(0).toObject().value("role").toString(), QStringLiteral("user"));
        QCOMPARE(messages.at(0).toObject().value("content").toString(),
                 QStringLiteral("Translate to French: Hello."));

        // Уточнение продолжает диалог поверх подставленной инструкции.
        input()->setFocus();
        QTest::keyClicks(input(), QStringLiteral("Shorter"));
        QTest::keyClick(input(), Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(server->requests.size(), 2, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        messages = sentMessages(server->requests.at(1));
        QCOMPARE(messages.size(), 3);
        QCOMPARE(messages.at(0).toObject().value("content").toString(),
                 QStringLiteral("Translate to French: Hello."));
        QCOMPARE(messages.at(2).toObject().value("content").toString(), QStringLiteral("Shorter"));
    }

    void showsErrorsInsideTheWindow() {
        server->enqueue(FakeHttpServer::json(401, R"({"error":{"message":"Invalid API key provided"}})",
                                             "Unauthorized"));
        ChatWindow *chat = createWindow();
        chat->start(QStringLiteral("text"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        QVERIFY2(transcript().contains(QStringLiteral("Error:")), qPrintable(transcript()));
        QVERIFY2(transcript().contains(QStringLiteral("Invalid API key provided")), qPrintable(transcript()));

        // Ошибка не попадает в историю, отправляемую модели.
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("Recovered")), "data: [DONE]\n\n"}));
        input()->setPlainText(QStringLiteral("retry"));
        QTest::keyClick(input(), Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(server->requests.size(), 2, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        const QJsonArray messages = sentMessages(server->requests.at(1));
        QCOMPARE(messages.size(), 3);
        for (const QJsonValue &message : messages)
            QVERIFY(message.toObject().value("role").toString() != QLatin1String("assistant"));
        QVERIFY(transcript().contains(QStringLiteral("Recovered")));
    }

    void notifiesWhenResponseIsTruncated() {
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("Cut"), QStringLiteral("length")),
                                             "data: [DONE]\n\n"}));
        ChatWindow *chat = createWindow();
        chat->start(QStringLiteral("text"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        QVERIFY2(transcript().contains(QStringLiteral("max tokens")), qPrintable(transcript()));
    }

    void escapeStopsResponseThenClosesWindow() {
        QList<QByteArray> chunks;
        for (int i = 0; i < 100; ++i)
            chunks.append(sseDelta(QStringLiteral("word ")));
        server->enqueue(FakeHttpServer::sse(chunks, 30));

        ChatWindow *chat = createWindow();
        QSignalSpy closedSpy(chat, &ChatWindow::closed);
        chat->start(QStringLiteral("text"));
        QTRY_VERIFY_WITH_TIMEOUT(transcript().contains(QStringLiteral("word")), 10000);

        QTest::keyClick(input(), Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 5000);
        QVERIFY(chat->isVisible());
        QVERIFY2(transcript().contains(QStringLiteral("Response canceled.")), qPrintable(transcript()));
        QVERIFY(transcript().contains(QStringLiteral("word")));

        QTest::keyClick(input(), Qt::Key_Escape);
        QCOMPARE(closedSpy.count(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(window.isNull(), 5000); // WA_DeleteOnClose
    }

    void sendButtonReflectsState() {
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("ok")), "data: [DONE]\n\n"}, 200));
        ChatWindow *chat = createWindow();
        auto *button = chat->findChild<QPushButton *>("chatActionButton");
        QVERIFY(button);
        chat->start(QStringLiteral("text"));
        QVERIFY(button->isEnabled()); // кнопка "Стоп" во время запроса
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        QVERIFY(!button->isEnabled()); // нечего отправлять
        input()->setPlainText(QStringLiteral("   "));
        QVERIFY(!button->isEnabled());
        input()->setPlainText(QStringLiteral("question"));
        QVERIFY(button->isEnabled());
    }

    void followUpReplyKeepsFirstBlockFormatting() {
        // Ответ после "пузыря" пользователя должен сохранять заголовок, блок кода и список.
        const QStringList markdowns{QStringLiteral("# Title\n\ntext"),
                                    QStringLiteral("```cpp\ncode1\ncode2\n```"),
                                    QStringLiteral("- item a\n- item b")};
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("First.")), "data: [DONE]\n\n"}));
        for (const QString &markdown : markdowns)
            server->enqueue(FakeHttpServer::sse({sseDelta(markdown), "data: [DONE]\n\n"}));

        ChatWindow *chat = createWindow();
        chat->start(QStringLiteral("text"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        for (int i = 0; i < markdowns.size(); ++i) {
            input()->setPlainText(QStringLiteral("next %1").arg(i));
            QTest::keyClick(input(), Qt::Key_Return);
            QTRY_COMPARE_WITH_TIMEOUT(server->requests.size(), i + 2, 5000);
            QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        }

        const QTextDocument *doc = chat->findChild<QTextBrowser *>("chatView")->document();
        bool sawHeading = false;
        bool sawCode = false;
        bool sawList = false;
        for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
            if (block.text() == QLatin1String("Title")) {
                sawHeading = true;
                QCOMPARE(block.blockFormat().headingLevel(), 1);
            } else if (block.text() == QLatin1String("code1")) {
                sawCode = true;
                QVERIFY(block.blockFormat().hasProperty(QTextFormat::BlockCodeFence));
            } else if (block.text() == QLatin1String("item a")) {
                sawList = true;
                QVERIFY(block.textList());
                QCOMPARE(block.textList()->count(), 2);
                QVERIFY(!block.previous().text().isEmpty()); // без пустого абзаца перед списком
            }
        }
        QVERIFY(sawHeading);
        QVERIFY(sawCode);
        QVERIFY(sawList);
    }

    void inputStartsAtOneLineWithoutScrollbar() {
        // Как в main.cpp: стиль Fusion и таблица стилей приложения. С ней рамка и отступы поля
        // ввода применяются только при показе окна, и раньше высота считалась по старым значениям.
        const QString previousStyleSheet = qApp->styleSheet();
        qApp->setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
        qApp->setStyleSheet(QStringLiteral("QToolTip { color: #000000; }"));
        const auto restoreStyleSheet = qScopeGuard([&]() { qApp->setStyleSheet(previousStyleSheet); });

        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("ok")), "data: [DONE]\n\n"}));
        ChatWindow *chat = createWindow();
        chat->start(QStringLiteral("text"));
        QTest::qWait(100);
        QPlainTextEdit *edit = input();
        const int oneLineHeight = edit->height();
        QVERIFY(!edit->verticalScrollBar()->isVisible());
        QVERIFY2(edit->viewport()->height() >= edit->document()->size().height() * edit->fontMetrics().lineSpacing(),
                 "one line must fit without scrolling");

        edit->setFocus();
        QTest::qWait(100);
        QCOMPARE(edit->height(), oneLineHeight);
        QVERIFY(!edit->verticalScrollBar()->isVisible());

        // Поле по-прежнему растет до 5 строк, дальше появляется прокрутка.
        edit->setPlainText(QStringLiteral("1\n2\n3"));
        QTRY_VERIFY_WITH_TIMEOUT(edit->height() > oneLineHeight, 2000);
        QVERIFY(!edit->verticalScrollBar()->isVisible());
        const int threeLineHeight = edit->height();
        edit->setPlainText(QStringLiteral("1\n2\n3\n4\n5\n6\n7"));
        QTRY_VERIFY_WITH_TIMEOUT(edit->verticalScrollBar()->isVisible(), 2000);
        QVERIFY(edit->height() > threeLineHeight);
        edit->clear();
        QTRY_COMPARE_WITH_TIMEOUT(edit->height(), oneLineHeight, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(!edit->verticalScrollBar()->isVisible(), 2000);
    }

    void waitsForQuestionAndSendsItWithQuote() {
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("It is a fox.")), "data: [DONE]\n\n"}));
        ChatWindow *chat = createWindow(QStringLiteral("You are a test."), true);
        chat->start(QStringLiteral("The quick brown fox\njumps over\nthe lazy dog\nand runs"));
        QTest::qWait(50);
        QVERIFY(!chat->isRequestInFlight());
        QVERIFY(server->requests.isEmpty());
        QVERIFY(quoteChip()->isVisible());
        const QString preview = chat->findChild<QLabel *>("quoteLabel")->text();
        QVERIFY2(preview.startsWith(QStringLiteral("The quick brown fox\njumps over")), qPrintable(preview));
        QVERIFY2(!preview.contains(QStringLiteral("lazy")), qPrintable(preview));
        QVERIFY(actionButton()->isEnabled()); // цитату можно отправить без вопроса

        input()->setFocus();
        QTest::keyClicks(input(), QStringLiteral("What animal?"));
        QTest::keyClick(input(), Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(server->requests.size(), 1, 5000);
        QVERIFY(!quoteChip()->isVisible());
        QVERIFY(input()->toPlainText().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);

        const QJsonArray messages = sentMessages(server->requests.at(0));
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages.at(0).toObject().value("role").toString(), QStringLiteral("system"));
        QCOMPARE(messages.at(1).toObject().value("content").toString(),
                 QStringLiteral("<selected_text>\nThe quick brown fox\njumps over\nthe lazy dog\nand runs\n"
                                "</selected_text>\n\nWhat animal?"));

        const QString text = transcript();
        QVERIFY2(text.contains(QStringLiteral("The quick brown fox")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("What animal?")), qPrintable(text));
        QVERIFY2(!text.contains(QStringLiteral("and runs")), qPrintable(text)); // превью из трех строк

        // Цитата оформлена как цитата: небольшой отступ под полосу слева и приглушенный текст.
        const QTextDocument *doc = chat->findChild<QTextBrowser *>("chatView")->document();
        const QTextBlock quoteBlock = doc->find(QStringLiteral("The quick brown fox")).block();
        QVERIFY(quoteBlock.isValid());
        QCOMPARE(quoteBlock.blockFormat().intProperty(QTextFormat::BlockQuoteLevel), 1);
        QVERIFY(quoteBlock.blockFormat().leftMargin() < 20);
        QCOMPARE(quoteBlock.begin().fragment().charFormat().foreground().color(), QColor("#57606a"));
        QCOMPARE(quoteBlock.next().blockFormat().topMargin(), 0.0); // строки цитаты без промежутков
        QVERIFY2(text.indexOf(QStringLiteral("What animal?")) < text.indexOf(QStringLiteral("It is a fox.")),
                 qPrintable(text));
    }

    void emptyQuestionSendsQuoteLikeRegularTask() {
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("ok")), "data: [DONE]\n\n"}));
        ChatWindow *chat = createWindow(QStringLiteral("Explain."), true);
        chat->start(QStringLiteral("selected text"));
        QTest::keyClick(input(), Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(server->requests.size(), 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        const QJsonArray messages = sentMessages(server->requests.at(0));
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages.at(1).toObject().value("content").toString(), QStringLiteral("selected text"));

        // После первого запроса пустой Enter больше ничего не отправляет.
        QVERIFY(!actionButton()->isEnabled());
        QTest::keyClick(input(), Qt::Key_Return);
        QTest::qWait(50);
        QCOMPARE(server->requests.size(), 1);
    }

    void removedQuoteIsNotSent() {
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("ok")), "data: [DONE]\n\n"}));
        ChatWindow *chat = createWindow(QStringLiteral("Explain."), true);
        chat->start(QStringLiteral("secret selection"));
        chat->findChild<QToolButton *>("quoteRemoveButton")->click();
        QVERIFY(!quoteChip()->isVisible());
        QVERIFY(!actionButton()->isEnabled());
        QTest::keyClick(input(), Qt::Key_Return);
        QTest::qWait(50);
        QVERIFY(server->requests.isEmpty());

        input()->setPlainText(QStringLiteral("Just a question"));
        QTest::keyClick(input(), Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(server->requests.size(), 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        const QJsonArray messages = sentMessages(server->requests.at(0));
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages.at(1).toObject().value("content").toString(), QStringLiteral("Just a question"));
        QVERIFY(!transcript().contains(QStringLiteral("secret")));
    }

    void withoutSelectionOpensEmptyChat() {
        ChatWindow *chat = createWindow(QStringLiteral("Explain."), true);
        chat->start(QString());
        QVERIFY(chat->isVisible());
        QVERIFY(!quoteChip()->isVisible());
        QVERIFY(!actionButton()->isEnabled());
        QVERIFY(server->requests.isEmpty());
    }

    void quoteClickExpandsFullText() {
        ChatWindow *chat = createWindow(QStringLiteral("Explain."), true);
        chat->start(QStringLiteral("one\ntwo\nthree"));
        auto *label = chat->findChild<QLabel *>("quoteLabel");
        QTRY_VERIFY_WITH_TIMEOUT(label->isVisible(), 2000);
        QVERIFY(!label->text().contains(QStringLiteral("three")));
        QTest::mouseClick(label, Qt::LeftButton);
        QCOMPARE(label->text(), QStringLiteral("one\ntwo\nthree"));
        QTest::mouseClick(label, Qt::LeftButton);
        QVERIFY(!label->text().contains(QStringLiteral("three")));
    }

    void quotePreviewEscapesMarkdown() {
        QCOMPARE(ChatMarkdown::formatQuotePreview(QStringLiteral("  *a*  \n\n# b\nc"), 2, 100),
                 QStringLiteral("> \\*a\\*  \n> \\# b..."));
        QCOMPARE(ChatMarkdown::formatQuotePreview(QStringLiteral("abcdef"), 3, 3), QStringLiteral("> abc..."));
    }

    void linksDoNotReplaceTheTranscript() {
        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("See [docs](relative/page.md).")),
                                             "data: [DONE]\n\n"}));
        ChatWindow *chat = createWindow();
        chat->start(QStringLiteral("text"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        auto *view = chat->findChild<QTextBrowser *>("chatView");
        QVERIFY(!view->openLinks());
        emit view->anchorClicked(QUrl(QStringLiteral("relative/page.md")));
        QVERIFY(transcript().contains(QStringLiteral("See docs")));
    }

    void followsDarkPalette() {
        QVERIFY(!AppTheme::isDark(AppTheme::palette(false)));
        QVERIFY(AppTheme::isDark(AppTheme::palette(true)));

        server->enqueue(FakeHttpServer::sse({sseDelta(QStringLiteral("Code:\n\n```\nint x = 1;\n```\n")),
                                             "data: [DONE]\n\n"}));
        ChatWindow *chat = createWindow(QStringLiteral("You are a test."), true);
        chat->start(QStringLiteral("quoted line"));
        QTest::keyClick(input(), Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(server->requests.size(), 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);

        auto *view = chat->findChild<QTextBrowser *>("chatView");
        const auto quoteColor = [view]() {
            return view->document()->find(QStringLiteral("quoted line")).block().begin().fragment()
                .charFormat().foreground().color();
        };
        const auto codeBackground = [view]() {
            return view->document()->find(QStringLiteral("int x")).block().blockFormat().background().color();
        };
        const ThemeColors &light = AppTheme::colors(AppTheme::palette(false));
        QCOMPARE(quoteColor(), light.mutedText);
        QCOMPARE(codeBackground(), light.codeBackground);

        const QPalette previousPalette = qApp->palette();
        const auto restorePalette = qScopeGuard([&]() { qApp->setPalette(previousPalette); });
        const QPalette darkPalette = AppTheme::palette(true);
        qApp->setPalette(darkPalette);
        const ThemeColors &dark = AppTheme::colors(darkPalette);
        QTRY_COMPARE_WITH_TIMEOUT(view->palette().color(QPalette::Base), darkPalette.color(QPalette::Base), 2000);
        QTRY_COMPARE_WITH_TIMEOUT(quoteColor(), dark.mutedText, 2000);
        QCOMPARE(codeBackground(), dark.codeBackground);
        QVERIFY2(input()->styleSheet().contains(darkPalette.color(QPalette::Base).name()),
                 qPrintable(input()->styleSheet()));
        QVERIFY(transcript().contains(QStringLiteral("int x = 1;")));
    }
};

QTEST_MAIN(TestChatWindow)
#include "tst_chatwindow.moc"
