#include "chatwindow.h"
#include "fakehttpserver.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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

    ChatWindow *createWindow(const QString &prompt = QStringLiteral("You are a test.")) {
        AppSettings settings;
        settings.apiEndpoint = server->baseUrl();
        settings.apiKey = QStringLiteral("key");
        settings.modelName = QStringLiteral("test-model");
        TaskDefinition task;
        task.prompt = prompt;
        task.insertMode = false;
        window = new ChatWindow(task, settings);
        return window;
    }

    QString transcript() const { return window->findChild<QTextBrowser *>("chatView")->toPlainText(); }
    QPlainTextEdit *input() const { return window->findChild<QPlainTextEdit *>("chatInput"); }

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
};

QTEST_MAIN(TestChatWindow)
#include "tst_chatwindow.moc"
