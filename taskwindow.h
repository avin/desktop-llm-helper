#ifndef TASKWINDOW_H
#define TASKWINDOW_H

#include <QList>
#include <QPointer>
#include <QWidget>

#include <windows.h>

#include "clipboardutils.h"
#include "configstore.h"
#include "llmrequest.h"

class ChatWindow;
class QLabel;
class QPushButton;
class QTimer;

// Меню задач у курсора и запуск выбранной задачи: захват выделения, затем либо вставка
// ответа (Insert Answer), либо открытие ChatWindow. Окно удаляет себя по завершении.
class TaskWindow : public QWidget {
    Q_OBJECT

public:
    TaskWindow(const QList<TaskDefinition> &taskList, const AppSettings &settings,
               QWidget *parent = nullptr);
    ~TaskWindow() override;

    void showMenu();
    void runTask(int taskIndex);
    bool isMenuOpen() const;

    static bool isAnyCapturingSelection() { return s_capturingSelection; }

signals:
    void chatWindowCreated(ChatWindow *window, int taskIndex);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;

private:
    void startInsertRequest(const TaskDefinition &task, const QString &selectedText);
    void handleInsertFinished(const LlmRequest::Result &result);
    void pasteAnswer(const QString &text);
    void finishPaste();
    void cancelInsertRequest();
    void closeMenu();
    void showLoadingIndicator();
    void hideLoadingIndicator();

    void installMenuHooks();
    void removeMenuHooks();
    bool handleMenuKey(UINT vk);
    void handleMenuMouseClick(const POINT &pt);
    void setMenuActiveIndex(int index);
    void moveMenuSelection(int delta);
    void activateMenuItem();
    void applyNoActivateStyle();

    static void registerInsertOperation(TaskWindow *window);
    static void unregisterInsertOperation(TaskWindow *window);
    static LRESULT CALLBACK menuKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK menuMouseProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK insertKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);

    QList<TaskDefinition> tasks;
    AppSettings settings;
    QList<QPushButton *> menuButtons;
    int menuActiveIndex = -1;
    bool taskStarted = false;

    LlmRequest *insertRequest = nullptr;
    ClipboardUtils::Snapshot clipboardSnapshot;
    QWidget *loadingWindow = nullptr;
    QLabel *loadingLabel = nullptr;
    QTimer *loadingFollowTimer = nullptr;
    QTimer *loadingAnimationTimer = nullptr;
    int loadingDots = 0;

    static bool s_capturingSelection;
    static TaskWindow *s_activeMenu;
    static HHOOK s_menuKeyboardHook;
    static HHOOK s_menuMouseHook;
    static QList<TaskWindow *> s_insertOperations;
    static QList<TaskWindow *> s_pendingClipboardRestores;
    static HHOOK s_insertKeyboardHook;
};

#endif // TASKWINDOW_H
