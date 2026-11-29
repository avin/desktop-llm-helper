#include "taskwindow.h"

#include "apptheme.h"
#include "chatwindow.h"
#include "screenutils.h"

#include <QApplication>
#include <QColor>
#include <QCursor>
#include <QEvent>
#include <QGraphicsDropShadowEffect>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace {
// Сколько ждать, пока приложение заберет ответ из буфера, прежде чем вернуть старое содержимое.
constexpr int kClipboardRestoreDelayMs = 500;
// Пока другая задача захватывает выделение, вставка ответа откладывается на этот интервал.
constexpr int kPasteRetryDelayMs = 50;
constexpr int kLoadingFollowIntervalMs = 16;
constexpr int kLoadingAnimationIntervalMs = 500;

QString menuButtonStyle(const ThemeColors &colors) {
    return QStringLiteral("QPushButton {"
                          "   text-align: left;"
                          "   padding: 2px 8px;"
                          "   border: 1px solid %1;"
                          "   background-color: %2;"
                          "}"
                          "QPushButton:hover, QPushButton[menuActive=\"true\"] {"
                          "   outline: 0;"
                          "   border: 1px solid %3;"
                          "   background-color: %4;"
                          "}")
        .arg(colors.menuItemBorder.name(), colors.menuItemBackground.name(), colors.accent.name(),
             colors.menuItemHover.name());
}

bool isKeyDownMessage(WPARAM wParam) {
    return wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
}
} // namespace

bool TaskWindow::s_capturingSelection = false;
TaskWindow *TaskWindow::s_activeMenu = nullptr;
HHOOK TaskWindow::s_menuKeyboardHook = nullptr;
HHOOK TaskWindow::s_menuMouseHook = nullptr;
QList<TaskWindow *> TaskWindow::s_insertOperations;
QList<TaskWindow *> TaskWindow::s_pendingClipboardRestores;
HHOOK TaskWindow::s_insertKeyboardHook = nullptr;

TaskWindow::TaskWindow(const QList<TaskDefinition> &taskList, const AppSettings &appSettings,
                       QWidget *parent)
    : QWidget(parent, Qt::Tool | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint)
    , tasks(taskList)
    , settings(appSettings) {
    setAttribute(Qt::WA_DeleteOnClose, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setFocusPolicy(Qt::NoFocus);
}

TaskWindow::~TaskWindow() {
    removeMenuHooks();
    unregisterInsertOperation(this);
    s_pendingClipboardRestores.removeAll(this);
    if (insertRequest)
        insertRequest->disconnect(this);
    // Валиден только между вставкой ответа и плановым восстановлением буфера.
    if (clipboardSnapshot.isValid())
        clipboardSnapshot.restore();
    hideLoadingIndicator();
}

void TaskWindow::showMenu() {
    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(10, 10, 10, 10);
    mainLayout->setSpacing(0);

    auto *container = new QWidget(this);
    container->setObjectName(QStringLiteral("container"));
    container->setStyleSheet(QStringLiteral("QWidget#container { background-color: %1; }")
                                 .arg(palette().color(QPalette::Base).name()));
    auto *shadow = new QGraphicsDropShadowEffect(container);
    shadow->setBlurRadius(10);
    shadow->setColor(QColor(0, 0, 0, 160));
    shadow->setOffset(0, 0);
    container->setGraphicsEffect(shadow);

    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(2, 2, 2, 2);
    layout->setSpacing(2);

    const QString buttonStyle = menuButtonStyle(AppTheme::colors(palette()));
    for (int i = 0; i < tasks.size(); ++i) {
        const TaskDefinition &task = tasks.at(i);
        if (!task.showInMenu)
            continue;
        auto *button = new QPushButton(task.name.isEmpty() ? tr("<Unnamed>") : task.name, container);
        button->setStyleSheet(buttonStyle);
        button->setFocusPolicy(Qt::NoFocus);
        button->setProperty("menuIndex", menuButtons.size());
        button->installEventFilter(this);
        connect(button, &QPushButton::clicked, this, [this, i]() { runTask(i); });
        menuButtons.append(button);
        layout->addWidget(button);
    }
    if (menuButtons.isEmpty()) {
        auto *label = new QLabel(tr("No tasks configured"), container);
        label->setContentsMargins(8, 4, 8, 4);
        layout->addWidget(label);
    }

    mainLayout->addWidget(container);
    adjustSize();
    moveNearCursor(this);
    applyNoActivateStyle();
    show();
    raise();
}

bool TaskWindow::isMenuOpen() const {
    return isVisible() && !taskStarted;
}

void TaskWindow::runTask(int taskIndex) {
    if (taskStarted || taskIndex < 0 || taskIndex >= tasks.size())
        return;
    taskStarted = true;
    hide();

    const TaskDefinition task = tasks.at(taskIndex);
    if (task.insertMode)
        showLoadingIndicator();

    // Буфер, занятый ответом предыдущей задачи, сначала возвращается в исходное состояние,
    // иначе его плановое восстановление случилось бы посреди захвата.
    for (TaskWindow *pending : QList<TaskWindow *>(s_pendingClipboardRestores))
        pending->finishPaste();

    QPointer<TaskWindow> self(this);
    s_capturingSelection = true;
    clipboardSnapshot.save();
    const QString selectedText = ClipboardUtils::captureSelectedText();
    clipboardSnapshot.restore();
    clipboardSnapshot.clear();
    s_capturingSelection = false;
    // Во время захвата обрабатываются события; окно не должно исчезнуть, но проверяем.
    if (!self)
        return;

    // Задача с вопросом пользователя открывает окно и без выделения: получается обычный чат.
    const bool waitsForQuestion = !task.insertMode && task.waitForQuestion;
    if (selectedText.isEmpty() && !waitsForQuestion) {
        close();
        return;
    }

    if (!task.insertMode) {
        auto *chat = new ChatWindow(task, settings);
        emit chatWindowCreated(chat, taskIndex);
        chat->start(selectedText);
        close();
        return;
    }
    startInsertRequest(task, selectedText);
}

void TaskWindow::startInsertRequest(const TaskDefinition &task, const QString &selectedText) {
    const QList<LlmApi::ChatMessage> messages =
        LlmApi::buildInitialMessages(task.prompt, selectedText, settings.maxChars);

    insertRequest = new LlmRequest(this);
    connect(insertRequest, &LlmRequest::finished, this, &TaskWindow::handleInsertFinished);
    registerInsertOperation(this);
    // Потоковый режим: таймаут неактивности не обрывает долгие ответы, пока данные идут.
    insertRequest->start(LlmRequest::chatCompletionOptions(messages, task, settings, true));
}

void TaskWindow::handleInsertFinished(const LlmRequest::Result &result) {
    unregisterInsertOperation(this);
    hideLoadingIndicator();

    if (result.status == LlmRequest::Status::Success) {
        pasteAnswer(result.text);
        return;
    }

    if (result.status == LlmRequest::Status::Failed) {
        auto *box = new QMessageBox(QMessageBox::Critical, tr("Error"),
                                    tr("LLM request failed: %1").arg(result.errorMessage));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setWindowFlag(Qt::WindowStaysOnTopHint);
        box->show();
        box->raise();
        box->activateWindow();
    }
    close();
}

void TaskWindow::pasteAnswer(const QString &text) {
    // Вставка во время чужого захвата выделения подменила бы захватываемый текст.
    if (s_capturingSelection) {
        QTimer::singleShot(kPasteRetryDelayMs, this, [this, text]() { pasteAnswer(text); });
        return;
    }
    // Снимок берется сейчас: за время запроса пользователь мог скопировать что-то новое.
    clipboardSnapshot.save();
    ClipboardUtils::setText(text, true);
    ClipboardUtils::sendPasteShortcut();
    s_pendingClipboardRestores.append(this);
    QTimer::singleShot(kClipboardRestoreDelayMs, this, &TaskWindow::finishPaste);
}

void TaskWindow::finishPaste() {
    if (!s_pendingClipboardRestores.removeAll(this))
        return;
    clipboardSnapshot.restore();
    clipboardSnapshot.clear();
    close();
}

void TaskWindow::closeMenu() {
    // Отложенное закрытие от хуков не должно удалить окно, которое уже выполняет задачу.
    if (!taskStarted)
        close();
}

void TaskWindow::cancelInsertRequest() {
    if (insertRequest)
        insertRequest->cancel();
}

void TaskWindow::showLoadingIndicator() {
    if (loadingWindow)
        return;
    loadingWindow = new QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    loadingWindow->setAttribute(Qt::WA_ShowWithoutActivating);
    loadingWindow->setAttribute(Qt::WA_TransparentForMouseEvents);
    loadingWindow->setFocusPolicy(Qt::NoFocus);

    loadingLabel = new QLabel(tr("Loading"), loadingWindow);
    loadingDots = 0;
    auto *layout = new QVBoxLayout(loadingWindow);
    layout->setContentsMargins(5, 5, 5, 5);
    layout->addWidget(loadingLabel);

    const auto followCursor = [this]() {
        if (loadingWindow)
            loadingWindow->move(QCursor::pos() + QPoint(10, 10));
    };
    loadingWindow->adjustSize();
    followCursor();
    loadingWindow->show();

    loadingFollowTimer = new QTimer(this);
    connect(loadingFollowTimer, &QTimer::timeout, this, followCursor);
    loadingFollowTimer->start(kLoadingFollowIntervalMs);

    loadingAnimationTimer = new QTimer(this);
    connect(loadingAnimationTimer, &QTimer::timeout, this, [this, followCursor]() {
        loadingDots = (loadingDots + 1) % 4;
        loadingLabel->setText(tr("Loading") + QString(loadingDots, QLatin1Char('.')));
        loadingWindow->adjustSize();
        followCursor();
    });
    loadingAnimationTimer->start(kLoadingAnimationIntervalMs);
}

void TaskWindow::hideLoadingIndicator() {
    delete loadingFollowTimer;
    loadingFollowTimer = nullptr;
    delete loadingAnimationTimer;
    loadingAnimationTimer = nullptr;
    if (loadingWindow) {
        loadingWindow->close();
        loadingWindow->deleteLater();
        loadingWindow = nullptr;
        loadingLabel = nullptr;
    }
}

bool TaskWindow::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::Enter) {
        if (auto *button = qobject_cast<QPushButton *>(watched)) {
            bool ok = false;
            const int index = button->property("menuIndex").toInt(&ok);
            if (ok)
                setMenuActiveIndex(index);
        }
    }
    return QWidget::eventFilter(watched, event);
}

void TaskWindow::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    applyNoActivateStyle();
    if (const HWND hwnd = reinterpret_cast<HWND>(winId()))
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    setMenuActiveIndex(-1);
    installMenuHooks();
}

void TaskWindow::hideEvent(QHideEvent *event) {
    removeMenuHooks();
    QWidget::hideEvent(event);
}

bool TaskWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result) {
    if (eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG") {
        const auto *msg = static_cast<MSG *>(message);
        // Клик по меню не должен забирать фокус у приложения с выделенным текстом.
        if (msg && msg->message == WM_MOUSEACTIVATE) {
            if (result)
                *result = MA_NOACTIVATE;
            return true;
        }
    }
    return QWidget::nativeEvent(eventType, message, result);
}

void TaskWindow::installMenuHooks() {
    s_activeMenu = this;
    if (!s_menuKeyboardHook)
        s_menuKeyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, menuKeyboardProc, GetModuleHandleW(nullptr), 0);
    if (!s_menuMouseHook)
        s_menuMouseHook = SetWindowsHookExW(WH_MOUSE_LL, menuMouseProc, GetModuleHandleW(nullptr), 0);
}

void TaskWindow::removeMenuHooks() {
    if (s_activeMenu != this)
        return;
    s_activeMenu = nullptr;
    if (s_menuKeyboardHook) {
        UnhookWindowsHookEx(s_menuKeyboardHook);
        s_menuKeyboardHook = nullptr;
    }
    if (s_menuMouseHook) {
        UnhookWindowsHookEx(s_menuMouseHook);
        s_menuMouseHook = nullptr;
    }
}

bool TaskWindow::handleMenuKey(UINT vk) {
    if (!isVisible())
        return false;
    // Сочетания с Ctrl/Alt/Win пропускаются: иначе меню перехватило бы Space из хоткея
    // Ctrl+Shift+Space, и повторное нажатие хоткея не переоткрывало бы меню.
    const auto isDown = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
    if (isDown(VK_CONTROL) || isDown(VK_MENU) || isDown(VK_LWIN) || isDown(VK_RWIN))
        return false;
    // Тяжелые действия откладываются: процедура low-level хука должна возвращаться быстро,
    // иначе Windows молча снимает хук.
    switch (vk) {
    case VK_ESCAPE:
        QMetaObject::invokeMethod(this, &TaskWindow::closeMenu, Qt::QueuedConnection);
        return true;
    case VK_TAB:
        moveMenuSelection((GetAsyncKeyState(VK_SHIFT) & 0x8000) ? -1 : 1);
        return true;
    case VK_LEFT:
    case VK_UP:
        moveMenuSelection(-1);
        return true;
    case VK_RIGHT:
    case VK_DOWN:
        moveMenuSelection(1);
        return true;
    case VK_RETURN:
    case VK_SPACE:
        QMetaObject::invokeMethod(this, &TaskWindow::activateMenuItem, Qt::QueuedConnection);
        return true;
    default:
        return false;
    }
}

void TaskWindow::handleMenuMouseClick(const POINT &pt) {
    if (!isVisible())
        return;
    RECT rect{};
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    if (hwnd && GetWindowRect(hwnd, &rect) && PtInRect(&rect, pt))
        return;
    QMetaObject::invokeMethod(this, &TaskWindow::closeMenu, Qt::QueuedConnection);
}

void TaskWindow::setMenuActiveIndex(int index) {
    if (index < -1 || index >= menuButtons.size() || menuActiveIndex == index)
        return;
    menuActiveIndex = index;
    for (int i = 0; i < menuButtons.size(); ++i) {
        QPushButton *button = menuButtons.at(i);
        const bool active = i == menuActiveIndex;
        if (button->property("menuActive").toBool() == active)
            continue;
        button->setProperty("menuActive", active);
        button->style()->unpolish(button);
        button->style()->polish(button);
        button->update();
    }
}

void TaskWindow::moveMenuSelection(int delta) {
    const int count = menuButtons.size();
    if (count == 0)
        return;
    if (menuActiveIndex < 0)
        setMenuActiveIndex(delta > 0 ? 0 : count - 1);
    else
        setMenuActiveIndex((menuActiveIndex + delta + count) % count);
}

void TaskWindow::activateMenuItem() {
    if (menuActiveIndex >= 0 && menuActiveIndex < menuButtons.size())
        menuButtons.at(menuActiveIndex)->click();
}

void TaskWindow::applyNoActivateStyle() {
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    if (!hwnd)
        return;
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const LONG_PTR desired = exStyle | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;
    if (desired != exStyle)
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, desired);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void TaskWindow::registerInsertOperation(TaskWindow *window) {
    if (!s_insertOperations.contains(window))
        s_insertOperations.append(window);
    if (!s_insertKeyboardHook) {
        s_insertKeyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, insertKeyboardProc,
                                                 GetModuleHandleW(nullptr), 0);
    }
}

void TaskWindow::unregisterInsertOperation(TaskWindow *window) {
    s_insertOperations.removeAll(window);
    if (s_insertOperations.isEmpty() && s_insertKeyboardHook) {
        UnhookWindowsHookEx(s_insertKeyboardHook);
        s_insertKeyboardHook = nullptr;
    }
}

LRESULT CALLBACK TaskWindow::menuKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && s_activeMenu && isKeyDownMessage(wParam)) {
        const auto *data = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
        if (s_activeMenu->handleMenuKey(static_cast<UINT>(data->vkCode)))
            return 1;
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK TaskWindow::menuMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && s_activeMenu) {
        switch (wParam) {
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_XBUTTONDOWN:
            s_activeMenu->handleMenuMouseClick(reinterpret_cast<const MSLLHOOKSTRUCT *>(lParam)->pt);
            break;
        default:
            break;
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

// Esc отменяет запросы в режиме вставки: у них нет своего окна, которое могло бы принять клавишу.
LRESULT CALLBACK TaskWindow::insertKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && !s_activeMenu && !s_insertOperations.isEmpty() && isKeyDownMessage(wParam)) {
        const auto *data = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
        // Активное окно ответа само обрабатывает Esc (останавливает свой запрос).
        if (data->vkCode == VK_ESCAPE && !qobject_cast<ChatWindow *>(QApplication::activeWindow())) {
            for (TaskWindow *operation : std::as_const(s_insertOperations))
                QMetaObject::invokeMethod(operation, &TaskWindow::cancelInsertRequest, Qt::QueuedConnection);
            return 1;
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}
