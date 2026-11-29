// Сквозные тесты на реальном рабочем столе Windows: SendInput, буфер обмена, low-level хуки.
// Запускаются только при DESKTOPLLMHELPER_DESKTOP_TESTS=1: тест забирает фокус и временно
// использует буфер обмена (исходное содержимое восстанавливается в конце).

#include "chatwindow.h"
#include "clipboardutils.h"
#include "fakehttpserver.h"
#include "hotkeymanager.h"
#include "taskwindow.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QSignalSpy>
#include <QTextBrowser>
#include <QtTest>

#include <utility>

#include <windows.h>

namespace {
QByteArray completionJson(const QString &text) {
    return QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{
        {"message", QJsonObject{{"role", "assistant"}, {"content", text}}}}}}})
        .toJson(QJsonDocument::Compact);
}

QByteArray sseAnswer(const QString &text) {
    const QJsonObject chunk{{"choices", QJsonArray{QJsonObject{{"delta", QJsonObject{{"content", text}}}}}}};
    return "data: " + QJsonDocument(chunk).toJson(QJsonDocument::Compact) + "\n\ndata: [DONE]\n\n";
}

QString lastUserMessage(const FakeHttpServer::Request &request) {
    const QJsonArray messages = QJsonDocument::fromJson(request.body).object().value("messages").toArray();
    return messages.last().toObject().value("content").toString();
}
} // namespace

class TestDesktop : public QObject {
    Q_OBJECT

private:
    ClipboardUtils::Snapshot userClipboard;
    FakeHttpServer *server = nullptr;
    QPlainTextEdit *editor = nullptr;

    HWND editorHandle() const { return reinterpret_cast<HWND>(editor->window()->winId()); }

    bool editorIsForeground() const { return GetForegroundWindow() == editorHandle(); }

    // Окно другого процесса нельзя просто так сделать активным: временно присоединяемся
    // к очереди ввода текущего активного окна.
    bool bringEditorToForeground() {
        editor->window()->show();
        editor->window()->raise();
        const HWND target = editorHandle();
        for (int i = 0; i < 20 && GetForegroundWindow() != target; ++i) {
            const HWND foreground = GetForegroundWindow();
            const DWORD foregroundThread = GetWindowThreadProcessId(foreground, nullptr);
            const DWORD ownThread = GetCurrentThreadId();
            if (foregroundThread && foregroundThread != ownThread)
                AttachThreadInput(ownThread, foregroundThread, TRUE);
            ShowWindow(target, SW_RESTORE);
            SetForegroundWindow(target);
            BringWindowToTop(target);
            if (foregroundThread && foregroundThread != ownThread)
                AttachThreadInput(ownThread, foregroundThread, FALSE);
            QTest::qWait(50);
        }
        editor->activateWindow();
        editor->setFocus();
        QTest::qWait(50);
        return editorIsForeground();
    }

    // Нажатия отправляются только в собственное окно теста, иначе тест прерывается.
    bool sendKeys(std::initializer_list<std::pair<WORD, bool>> keys) {
        if (!editorIsForeground())
            return false;
        QList<INPUT> inputs;
        for (const auto &[key, down] : keys) {
            INPUT input{};
            input.type = INPUT_KEYBOARD;
            input.ki.wVk = key;
            input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
            inputs.append(input);
        }
        SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
        return true;
    }

    void selectWord(const QString &text, const QString &word) {
        editor->setPlainText(text);
        QTextCursor cursor = editor->textCursor();
        const int start = static_cast<int>(text.indexOf(word));
        cursor.setPosition(start);
        cursor.setPosition(start + static_cast<int>(word.size()), QTextCursor::KeepAnchor);
        editor->setTextCursor(cursor);
    }

    QList<TaskDefinition> tasks(bool insertMode) const {
        TaskDefinition task;
        task.name = QStringLiteral("Test task");
        task.prompt = QStringLiteral("Replace the text.");
        task.insertMode = insertMode;
        return {task};
    }

    AppSettings settings() const {
        ProviderDefinition provider;
        provider.id = QStringLiteral("test");
        provider.apiEndpoint = server->baseUrl();
        provider.apiKey = QStringLiteral("key");
        AppSettings result;
        result.providers = {provider};
        result.defaultModel.providerId = provider.id;
        return result;
    }

private slots:
    void initTestCase() {
        if (qEnvironmentVariableIntValue("DESKTOPLLMHELPER_DESKTOP_TESTS") != 1)
            QSKIP("Set DESKTOPLLMHELPER_DESKTOP_TESTS=1 to run tests that use the real desktop.");
        if (QGuiApplication::platformName() != QLatin1String("windows"))
            QSKIP("Desktop tests need the real Windows platform plugin.");
        userClipboard.save();

        auto *window = new QWidget;
        window->setWindowTitle(QStringLiteral("DesktopLLMHelper desktop test"));
        window->resize(400, 200);
        editor = new QPlainTextEdit(window);
        editor->resize(400, 200);
        if (!bringEditorToForeground())
            QSKIP("The test window could not become the foreground window.");
    }

    void cleanupTestCase() {
        if (editor)
            delete editor->window();
        if (userClipboard.isValid())
            userClipboard.restore();
    }

    void init() {
        server = new FakeHttpServer;
        QVERIFY(server->listen());
        QVERIFY2(bringEditorToForeground(), "lost foreground");
    }

    void cleanup() {
        delete server;
        server = nullptr;
    }

    void capturesSelectedTextWithRealCtrlC() {
        selectWord(QStringLiteral("alpha beta gamma"), QStringLiteral("beta"));
        ClipboardUtils::setText(QStringLiteral("previous clipboard"), true);
        QVERIFY(editorIsForeground());
        QCOMPARE(ClipboardUtils::captureSelectedText(), QStringLiteral("beta"));
    }

    void captureReturnsEmptyWithoutSelection() {
        editor->setPlainText(QStringLiteral("nothing selected"));
        ClipboardUtils::setText(QStringLiteral("stale clipboard text"), true);
        QVERIFY(editorIsForeground());
        QCOMPARE(ClipboardUtils::captureSelectedText(500), QString());
    }

    void insertTaskReplacesSelectionAndRestoresClipboard() {
        server->enqueue(FakeHttpServer::sse({sseAnswer(QStringLiteral("REPLACED"))}));
        selectWord(QStringLiteral("hello world!"), QStringLiteral("world"));
        ClipboardUtils::setText(QStringLiteral("user clipboard"), false);
        QVERIFY(editorIsForeground());

        QPointer<TaskWindow> taskWindow = new TaskWindow(tasks(true), settings());
        taskWindow->runTask(0);
        QTRY_VERIFY_WITH_TIMEOUT(taskWindow.isNull(), 10000); // окно удаляет себя после вставки

        QCOMPARE(server->requests.size(), 1);
        QCOMPARE(lastUserMessage(server->requests.first()), QStringLiteral("world"));
        QCOMPARE(editor->toPlainText(), QStringLiteral("hello REPLACED!"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("user clipboard"));
    }

    void chatTaskOpensWindowWithAnswer() {
        server->enqueue(FakeHttpServer::sse({sseAnswer(QStringLiteral("Chat answer"))}));
        selectWord(QStringLiteral("explain this phrase"), QStringLiteral("this phrase"));
        ClipboardUtils::setText(QStringLiteral("kept clipboard"), false);
        QVERIFY(editorIsForeground());

        QPointer<TaskWindow> taskWindow = new TaskWindow(tasks(false), settings());
        QPointer<ChatWindow> chat;
        connect(taskWindow, &TaskWindow::chatWindowCreated, this,
                [&chat](ChatWindow *window, int index) {
                    QCOMPARE(index, 0);
                    chat = window;
                });
        taskWindow->runTask(0);
        QVERIFY(chat);
        QTRY_VERIFY_WITH_TIMEOUT(!chat->isRequestInFlight(), 10000);
        QVERIFY(chat->findChild<QTextBrowser *>("chatView")->toPlainText().contains(QStringLiteral("Chat answer")));
        QCOMPARE(lastUserMessage(server->requests.first()), QStringLiteral("this phrase"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("kept clipboard"));
        QTRY_VERIFY_WITH_TIMEOUT(taskWindow.isNull(), 5000);
        chat->close();
        QTRY_VERIFY_WITH_TIMEOUT(chat.isNull(), 5000);
    }

    void globalHotkeysFireThroughLowLevelHook() {
        HotkeyManager manager;
        manager.setHotkeys(QStringLiteral("Ctrl+Shift+F11"), {QStringLiteral("Ctrl+Alt+F10")});
        QSignalSpy pressed(&manager, &HotkeyManager::hotkeyPressed);

        QVERIFY(sendKeys({{VK_CONTROL, true}, {VK_SHIFT, true}, {VK_F11, true},
                          {VK_F11, false}, {VK_SHIFT, false}, {VK_CONTROL, false}}));
        QTRY_COMPARE_WITH_TIMEOUT(pressed.count(), 1, 3000);
        QCOMPARE(pressed.takeFirst().at(0).toInt(), int(HotkeyManager::MenuHotkey));

        // Хоткей задачи срабатывает только после отпускания всех клавиш.
        QVERIFY(sendKeys({{VK_CONTROL, true}, {VK_MENU, true}, {VK_F10, true}, {VK_F10, false}}));
        QTest::qWait(200);
        QCOMPARE(pressed.count(), 0);
        QVERIFY(sendKeys({{VK_MENU, false}, {VK_CONTROL, false}}));
        QTRY_COMPARE_WITH_TIMEOUT(pressed.count(), 1, 3000);
        QCOMPARE(pressed.takeFirst().at(0).toInt(), 0);

        // Автоповтор хоткея меню не открывает меню повторно.
        QVERIFY(sendKeys({{VK_CONTROL, true}, {VK_SHIFT, true}, {VK_F11, true}, {VK_F11, true}, {VK_F11, true},
                          {VK_F11, false}, {VK_SHIFT, false}, {VK_CONTROL, false}}));
        QTRY_COMPARE_WITH_TIMEOUT(pressed.count(), 1, 3000);
        QTest::qWait(200);
        QCOMPARE(pressed.count(), 1);
    }

    void menuKeyboardNavigationRunsTask() {
        server->enqueue(FakeHttpServer::sse({sseAnswer(QStringLiteral("SECOND"))}));
        selectWord(QStringLiteral("pick one"), QStringLiteral("one"));
        QList<TaskDefinition> menuTasks = tasks(true);
        menuTasks.append(menuTasks.first());
        menuTasks.first().name = QStringLiteral("First");
        menuTasks.last().name = QStringLiteral("Second");

        QPointer<TaskWindow> menu = new TaskWindow(menuTasks, settings());
        menu->showMenu();
        QVERIFY(menu->isMenuOpen());
        QVERIFY2(editorIsForeground(), "the menu must not take focus");
        // Стрелки выбирают пункт, Enter запускает задачу; клавиши не доходят до редактора.
        QVERIFY(sendKeys({{VK_DOWN, true}, {VK_DOWN, false}, {VK_DOWN, true}, {VK_DOWN, false},
                          {VK_RETURN, true}, {VK_RETURN, false}}));
        QTRY_VERIFY_WITH_TIMEOUT(menu.isNull(), 10000);
        QCOMPARE(editor->toPlainText(), QStringLiteral("pick SECOND"));
        QCOMPARE(server->requests.size(), 1);
    }

    void menuClosesOnEscape() {
        QPointer<TaskWindow> menu = new TaskWindow(tasks(true), settings());
        menu->showMenu();
        QVERIFY(menu->isMenuOpen());
        editor->setPlainText(QStringLiteral("unchanged"));
        QVERIFY(sendKeys({{VK_ESCAPE, true}, {VK_ESCAPE, false}}));
        QTRY_VERIFY_WITH_TIMEOUT(menu.isNull(), 5000);
        QCOMPARE(server->requests.size(), 0);
        QCOMPARE(editor->toPlainText(), QStringLiteral("unchanged"));
    }

    void escapeCancelsInsertRequest() {
        FakeHttpServer::Response slow;
        slow.hang = true;
        server->enqueue(slow);
        selectWord(QStringLiteral("keep me"), QStringLiteral("me"));
        QPointer<TaskWindow> taskWindow = new TaskWindow(tasks(true), settings());
        taskWindow->runTask(0);
        QTRY_COMPARE_WITH_TIMEOUT(server->requests.size(), 1, 5000);
        QVERIFY(sendKeys({{VK_ESCAPE, true}, {VK_ESCAPE, false}}));
        QTRY_VERIFY_WITH_TIMEOUT(taskWindow.isNull(), 5000);
        QCOMPARE(editor->toPlainText(), QStringLiteral("keep me"));
    }
};

QTEST_MAIN(TestDesktop)
#include "tst_desktop.moc"
