#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QString>
#include <QEvent>
#include <QList>
#include <QSystemTrayIcon>
#include <QCloseEvent>
#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QSize>

#include <functional>

#include "hotkeymanager.h"
#include "configstore.h"
#include "modelinfo.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class TaskWidget;
class TaskWindow;
class TaskTabBar;
class ModelSelectBox;
class ModelListLoader;
class ModelSetupWidget;
class ProvidersWidget;
class ChatWindow;
class QLineEdit;
class QMenu;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onTrayIconActivated(QSystemTrayIcon::ActivationReason reason);
    void handleTaskTabClicked(int index);
    void handleTaskTabMoved(int from, int to);
    void requestCloseTask(int index);
    void removeTaskWidget(TaskWidget *task);
    void handleModelListLoaded(int requestId, const ModelInfoList &models);
    void handleModelListFailed(int requestId, const QString &message);
    void exportSettings();
    void importSettings();

signals:
    void chatFontsChanged(const ChatFonts &fonts);

private:
    using ModelListCallback = std::function<void(const ModelInfoList &, const QString &)>;

    struct PendingModelRequest {
        QString cacheKey;
        ModelListCallback callback;
    };

    struct CachedModelList {
        ModelInfoList models;
        QElapsedTimer age;
    };

    Ui::MainWindow *ui;
    QPointer<QLineEdit> hotkeyField;
    HotkeyManager *hotkeyManager;
    bool loadingConfig;
    QSystemTrayIcon *trayIcon;
    QPointer<TaskWindow> menuWindow;
    ModelListLoader *modelListLoader;
    int nextModelRequestId;
    QHash<int, PendingModelRequest> pendingModelRequests;
    // Ключ: адрес, ключ и прокси провайдера.
    QHash<QString, CachedModelList> cachedModelLists;
    ProvidersWidget *providersWidget;
    ModelSetupWidget *defaultModelWidget;
    ChatFonts chatFonts;

    void createTrayIcon();
    void setHotkeyText(const QString &text);
    void handleGlobalHotkey(int taskIndex);
    void updateHotkeys(const AppConfig &config);
    void loadConfig();
    void saveConfig();
    void applyDefaultSettings();
    void applyConfig(const AppConfig &config);
    AppConfig buildConfigFromUi() const;
    QList<TaskDefinition> currentTaskDefinitions() const;
    QList<QPointer<TaskWidget>> currentTaskWidgets() const;
    void attachChatWindow(ChatWindow *chat, const QPointer<TaskWidget> &taskWidget);
    void addTaskTab(const TaskDefinition &definition, bool makeCurrent);
    void connectTaskSignals(TaskWidget *task);
    void updateTaskTabTitle(TaskWidget *task);
    void clearTasks();
    TaskTabBar *taskTabBar() const;
    QMenu *createTaskTemplatesMenu(QWidget *parent);
    int addTabIndex() const;
    bool isAddTabIndex(int index) const;
    void ensureAddTab();
    void ensureAddTabLast();
    ProviderDefinition providerById(const QString &id) const;
    QString modelSummary(const ModelSetup &setup) const;
    void refreshProviderChoices();
    void refreshTaskDefaults();
    void connectModelSetup(ModelSetupWidget *widget);
    void clearModelParametersForProvider(const QString &providerId);
    void requestRemoveProvider(const QString &providerId);
    void requestModelList(const QString &providerId, ModelSelectBox *target, int generation);
    void loadModelList(const ProviderDefinition &provider, ModelListCallback callback);
    void editChatFonts();
    void editModelParameters(ModelSetupWidget *target);
    void testProvider(const ProviderDefinition &provider);
    void testModelSetup(ModelSetupWidget *target);
    void showConnectionTestResult(bool ok, const QString &message);
    QString suggestedSettingsPath() const;
};

#endif // MAINWINDOW_H
