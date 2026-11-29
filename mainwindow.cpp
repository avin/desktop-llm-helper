#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "taskwidget.h"
#include "taskwindow.h"
#include "chatwindow.h"
#include "hotkeymanager.h"
#include "fontselectbox.h"
#include "modelselectbox.h"
#include "modellistloader.h"
#include "modelsetupwidget.h"
#include "providerswidget.h"
#include "llmapi.h"
#include "llmrequest.h"
#include "tasktabbar.h"
#include "tasktemplates.h"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QCoreApplication>
#include <QLineEdit>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QVBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QValidator>
#include <QMetaObject>
#include <QTabWidget>
#include <QMenu>
#include <QAction>
#include <QSystemTrayIcon>
#include <QIcon>
#include <QCloseEvent>
#include <QApplication>
#include <QVariant>
#include <QMessageBox>
#include <QDateTime>
#include <QIntValidator>
#include <QStandardPaths>
#include <QToolTip>

#include <algorithm>
#include <functional>
#include <limits>

namespace {
// Список моделей кэшируется, но не навсегда: провайдеры добавляют новые модели.
constexpr qint64 kModelListCacheTtlMs = 10 * 60 * 1000;

}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
      , ui(new Ui::MainWindow)
      , hotkeyManager(new HotkeyManager(this))
      , loadingConfig(false)
      , trayIcon(nullptr)
      , modelListLoader(new ModelListLoader(this))
      , nextModelRequestId(0)
      , providersWidget(nullptr)
      , defaultModelWidget(nullptr) {
    qRegisterMetaType<ModelInfoList>("ModelInfoList");
    ui->setupUi(this);
    // Include application name in the window title
    setWindowTitle(QCoreApplication::applicationName() + " - " + tr("Settings"));
    ui->lineEditMaxChars->setValidator(new QIntValidator(0, 100000000, ui->lineEditMaxChars));

    providersWidget = new ProvidersWidget(ui->tabProviders);
    ui->verticalLayoutProviders->addWidget(providersWidget);
    defaultModelWidget = new ModelSetupWidget(ui->groupBoxDefaultModel);
    ui->verticalLayoutDefaultModel->addWidget(defaultModelWidget);

    auto *oldTabs = ui->tasksTabWidget;
    auto *newTabs = new TaskTabWidget(ui->tab_2);
    newTabs->setObjectName(oldTabs->objectName());
    int tabsIndex = ui->verticalLayoutTab2->indexOf(oldTabs);
    ui->verticalLayoutTab2->removeWidget(oldTabs);
    if (tabsIndex < 0)
        ui->verticalLayoutTab2->addWidget(newTabs);
    else
        ui->verticalLayoutTab2->insertWidget(tabsIndex, newTabs);
    oldTabs->deleteLater();
    ui->tasksTabWidget = newTabs;

    ui->tasksTabWidget->setTabPosition(QTabWidget::West);
    ui->tasksTabWidget->tabBar()->setExpanding(false);
    ui->tasksTabWidget->setMovable(true);
    taskTabBar()->setCloseRequestHandler([this](int index) {
        requestCloseTask(index);
    });
    taskTabBar()->setAddMenu(createTaskTemplatesMenu(taskTabBar()));
    connect(ui->tasksTabWidget->tabBar(), &QTabBar::tabMoved,
            this, &MainWindow::handleTaskTabMoved);
    connect(ui->tasksTabWidget->tabBar(), &QTabBar::tabBarClicked,
            this, &MainWindow::handleTaskTabClicked);
    ensureAddTab();

    connect(providersWidget, &ProvidersWidget::providersChanged, this, [this]() {
        refreshProviderChoices();
        saveConfig();
    });
    connect(providersWidget, &ProvidersWidget::endpointChanged,
            this, &MainWindow::clearModelParametersForProvider);
    connect(providersWidget, &ProvidersWidget::testRequested, this, &MainWindow::testProvider);
    connect(providersWidget, &ProvidersWidget::removeRequested, this, &MainWindow::requestRemoveProvider);
    connectModelSetup(defaultModelWidget);
    connect(defaultModelWidget, &ModelSetupWidget::changed, this, [this]() {
        refreshTaskDefaults();
        saveConfig();
    });
    connect(ui->lineEditHotkey, &QLineEdit::textChanged, this, &MainWindow::saveConfig);
    connect(ui->lineEditMaxChars, &QLineEdit::textChanged, this, &MainWindow::saveConfig);
    connect(ui->pushButtonChatFonts, &QPushButton::clicked, this, &MainWindow::editChatFonts);
    connect(ui->pushButtonExportSettings, &QPushButton::clicked,
            this, &MainWindow::exportSettings);
    connect(ui->pushButtonImportSettings, &QPushButton::clicked,
            this, &MainWindow::importSettings);

    ui->lineEditHotkey->installEventFilter(this);

    createTrayIcon();

    connect(hotkeyManager, &HotkeyManager::hotkeyPressed,
            this, &MainWindow::handleGlobalHotkey);
    connect(hotkeyManager, &HotkeyManager::hotkeyCaptured,
            this, &MainWindow::setHotkeyText);

    connect(modelListLoader, &ModelListLoader::modelsLoaded,
            this, &MainWindow::handleModelListLoaded);
    connect(modelListLoader, &ModelListLoader::loadFailed,
            this, &MainWindow::handleModelListFailed);

    loadConfig();
}

MainWindow::~MainWindow() {
    delete ui;
}

bool MainWindow::eventFilter(QObject *obj, QEvent *ev) {
    if (ev->type() == QEvent::FocusIn) {
        hotkeyField = qobject_cast<QLineEdit *>(obj);
        hotkeyManager->setCapturing(!hotkeyField.isNull());
    } else if (ev->type() == QEvent::FocusOut && obj == hotkeyField) {
        hotkeyField.clear();
        hotkeyManager->setCapturing(false);
    }
    return QMainWindow::eventFilter(obj, ev);
}

void MainWindow::closeEvent(QCloseEvent *event) {
    // При завершении сеанса Windows отказ закрыть окно отменил бы выход из системы.
    if (qApp->isSavingSession()) {
        event->accept();
        return;
    }
    event->ignore();
    hide();
}

void MainWindow::setHotkeyText(const QString &text) {
    if (!hotkeyField)
        return;
    if (HotkeyManager::hotkeyCode(text) == HotkeyManager::hotkeyCode(hotkeyField->text()))
        return;
    if (hotkeyManager->isHotkeyAssigned(text)) {
        QToolTip::showText(hotkeyField->mapToGlobal(hotkeyField->rect().bottomLeft()),
                           tr("This hotkey is already assigned."), hotkeyField);
        return;
    }
    QToolTip::hideText();
    hotkeyField->setText(text);
}

void MainWindow::applyDefaultSettings() {
    applyConfig(ConfigStore::defaultConfig());
}

void MainWindow::loadConfig() {
    const QString path = ConfigStore::configFilePath();
    if (!QFile::exists(path)) {
        loadingConfig = true;
        applyDefaultSettings();
        loadingConfig = false;
        saveConfig();
        return;
    }

    AppConfig config;
    bool converted = false;
    if (!ConfigStore::loadFromFile(path, &config, &converted)) {
        // Поврежденный файл сохраняется рядом, чтобы пользователь мог восстановить данные вручную.
        const QString backupPath = path + QStringLiteral(".broken-")
            + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        const bool backedUp = QFile::copy(path, backupPath);
        loadingConfig = true;
        applyDefaultSettings();
        loadingConfig = false;
        if (backedUp) {
            saveConfig();
            QMessageBox::warning(this, tr("Settings"),
                                 tr("The settings file is damaged and was replaced with defaults.\n"
                                    "A copy of the damaged file was saved to:\n%1")
                                     .arg(QDir::toNativeSeparators(backupPath)));
        } else {
            // Файл не удалось даже скопировать (заблокирован, нет прав): не перезаписываем его сразу.
            updateHotkeys(buildConfigFromUi());
            QMessageBox::warning(this, tr("Settings"),
                                 tr("The settings file could not be read:\n%1\n"
                                    "Default settings are used. Changing any setting will overwrite the file.")
                                     .arg(QDir::toNativeSeparators(path)));
        }
        return;
    }

    if (converted) {
        // Конвертация в новый формат необратима: исходный файл сохраняется рядом.
        const QString backupPath = path + QStringLiteral(".v1-backup");
        if (!QFile::exists(backupPath))
            QFile::copy(path, backupPath);
    }

    loadingConfig = true;
    applyConfig(config);
    loadingConfig = false;
    if (converted)
        saveConfig();
    else
        updateHotkeys(config);
}

void MainWindow::saveConfig() {
    if (loadingConfig)
        return;

    const AppConfig config = buildConfigFromUi();
    ConfigStore::saveToFile(ConfigStore::configFilePath(), config);

    updateHotkeys(config);
}

void MainWindow::updateHotkeys(const AppConfig &config) {
    QStringList taskHotkeys;
    for (const TaskDefinition &task : config.tasks)
        taskHotkeys.append(task.hotkey);
    hotkeyManager->setHotkeys(config.settings.hotkey, taskHotkeys);
}

QString MainWindow::suggestedSettingsPath() const {
    QString baseDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (baseDir.isEmpty())
        baseDir = QDir::homePath();
    return QDir(baseDir).filePath("DesktopLLMHelper_settings.json");
}

void MainWindow::exportSettings() {
    const QString filter = tr("JSON Files (*.json)");
    const QString path = QFileDialog::getSaveFileName(
        this,
        tr("Export Settings"),
        suggestedSettingsPath(),
        filter
    );
    if (path.isEmpty())
        return;

    const AppConfig config = buildConfigFromUi();
    // Экспорт переносим между компьютерами, поэтому ключ в нем хранится открытым текстом.
    if (!ConfigStore::saveToFile(path, config, ConfigStore::SecretStorage::Portable)) {
        QMessageBox::warning(this, tr("Export Settings"),
                             tr("Failed to export settings."));
    }
}

void MainWindow::importSettings() {
    const QString filter = tr("JSON Files (*.json);;All Files (*)");
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Import Settings"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        filter
    );
    if (path.isEmpty())
        return;

    AppConfig config;
    if (!ConfigStore::loadFromFile(path, &config)) {
        QMessageBox::warning(this, tr("Import Settings"),
                             tr("Failed to import settings."));
        return;
    }

    loadingConfig = true;
    applyConfig(config);
    loadingConfig = false;
    saveConfig();
}

void MainWindow::handleTaskTabClicked(int index) {
    if (!isAddTabIndex(index))
        return;

    addTaskTab(TaskDefinition(), true);
    saveConfig();
}

TaskTabBar *MainWindow::taskTabBar() const {
    return static_cast<TaskTabBar *>(ui->tasksTabWidget->tabBar());
}

QMenu *MainWindow::createTaskTemplatesMenu(QWidget *parent) {
    // Подменю по категориям: шаблоны одной категории идут в списке подряд.
    auto *menu = new QMenu(parent);
    QMenu *categoryMenu = nullptr;
    for (const TaskTemplate &preset : taskTemplates()) {
        if (!categoryMenu || categoryMenu->title() != preset.category)
            categoryMenu = menu->addMenu(preset.category);
        categoryMenu->addAction(preset.name, this, [this, preset]() {
            addTaskTab(preset.toDefinition(), true);
            saveConfig();
        });
    }
    return menu;
}

void MainWindow::handleTaskTabMoved(int, int) {
    ensureAddTabLast();
    saveConfig();
}

void MainWindow::requestCloseTask(int index) {
    if (isAddTabIndex(index))
        return;

    auto *task = qobject_cast<TaskWidget *>(ui->tasksTabWidget->widget(index));
    if (!task)
        return;

    QString name = task->name().trimmed();
    QString title = tr("Remove Task");
    QString message = name.isEmpty()
        ? tr("Do you want to remove this task?")
        : tr("Do you want to remove \"%1\"?").arg(name);

    if (QMessageBox::question(this, title, message,
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    removeTaskWidget(task);
}

void MainWindow::removeTaskWidget(TaskWidget *task) {
    int index = ui->tasksTabWidget->indexOf(task);
    if (index != -1) {
        QWidget *page = ui->tasksTabWidget->widget(index);
        ui->tasksTabWidget->removeTab(index);
        page->deleteLater();
        saveConfig();
    }
}

void MainWindow::applyConfig(const AppConfig &config) {
    providersWidget->setProviders(config.settings.providers);
    defaultModelWidget->setProviders(config.settings.providers);
    defaultModelWidget->setSetup(config.settings.defaultModel);
    ui->lineEditHotkey->setText(config.settings.hotkey);
    ui->lineEditMaxChars->setText(QString::number(config.settings.maxChars));
    chatFonts = config.settings.chatFonts;
    emit chatFontsChanged(chatFonts);

    clearTasks();
    for (const TaskDefinition &task : config.tasks)
        addTaskTab(task, false);

    ensureAddTabLast();
    int addIndex = addTabIndex();
    if (addIndex > 0 || (addIndex == -1 && ui->tasksTabWidget->count() > 0))
        ui->tasksTabWidget->setCurrentIndex(0);
}

AppConfig MainWindow::buildConfigFromUi() const {
    AppConfig config;
    config.settings.providers = providersWidget->providers();
    config.settings.defaultModel = defaultModelWidget->setup();
    config.settings.hotkey = ui->lineEditHotkey->text();
    config.settings.maxChars = ui->lineEditMaxChars->text().toInt();
    config.settings.chatFonts = chatFonts;
    config.tasks = currentTaskDefinitions();
    return config;
}

QList<TaskDefinition> MainWindow::currentTaskDefinitions() const {
    QList<TaskDefinition> list;
    for (const QPointer<TaskWidget> &task : currentTaskWidgets())
        list.append(task->toDefinition());
    return list;
}

QList<QPointer<TaskWidget>> MainWindow::currentTaskWidgets() const {
    QList<QPointer<TaskWidget>> list;
    for (int i = 0; i < ui->tasksTabWidget->count(); ++i) {
        if (isAddTabIndex(i))
            continue;
        if (auto *task = qobject_cast<TaskWidget *>(ui->tasksTabWidget->widget(i)))
            list.append(task);
    }
    return list;
}

void MainWindow::addTaskTab(const TaskDefinition &definition, bool makeCurrent) {
    auto *task = new TaskWidget;
    task->setProviders(providersWidget->providers());
    const ModelSetup defaultSetup = defaultModelWidget->setup();
    task->setDefaultModel(defaultSetup, modelSummary(defaultSetup));
    task->applyDefinition(definition);
    connectTaskSignals(task);

    QString tabLabel = task->name().isEmpty() ? tr("<Unnamed>") : task->name();
    int insertIndex = addTabIndex();
    if (insertIndex < 0)
        insertIndex = ui->tasksTabWidget->count();
    int index = ui->tasksTabWidget->insertTab(insertIndex, task, tabLabel);
    if (makeCurrent)
        ui->tasksTabWidget->setCurrentIndex(index);
}

void MainWindow::connectTaskSignals(TaskWidget *task) {
    task->hotkeyEdit()->installEventFilter(this);
    connect(task, &TaskWidget::configChanged, this, &MainWindow::saveConfig);
    connect(task, &TaskWidget::configChanged, this, [this, task]() {
        updateTaskTabTitle(task);
    });
    connectModelSetup(task->customModelWidget());
}

void MainWindow::updateTaskTabTitle(TaskWidget *task) {
    int idx = ui->tasksTabWidget->indexOf(task);
    if (idx != -1) {
        QString label = task->name().isEmpty() ? tr("<Unnamed>") : task->name();
        ui->tasksTabWidget->setTabText(idx, label);
    }
}

void MainWindow::clearTasks() {
    for (int i = ui->tasksTabWidget->count() - 1; i >= 0; --i) {
        if (isAddTabIndex(i))
            continue;
        QWidget *page = ui->tasksTabWidget->widget(i);
        ui->tasksTabWidget->removeTab(i);
        page->deleteLater();
    }
}

int MainWindow::addTabIndex() const {
    return taskTabBar()->addTabIndex();
}

bool MainWindow::isAddTabIndex(int index) const {
    return taskTabBar()->isAddTab(index);
}

void MainWindow::ensureAddTab() {
    if (addTabIndex() != -1)
        return;

    auto *placeholder = new QWidget;
    int index = ui->tasksTabWidget->addTab(placeholder, "+");
    taskTabBar()->markAddTab(index);
    taskTabBar()->setTabToolTip(index, tr("Add a task. Use the arrow to start from a template."));
    ensureAddTabLast();
}

void MainWindow::ensureAddTabLast() {
    int addIndex = addTabIndex();
    if (addIndex < 0)
        return;
    int lastIndex = ui->tasksTabWidget->count() - 1;
    if (addIndex != lastIndex)
        ui->tasksTabWidget->tabBar()->moveTab(addIndex, lastIndex);
}

ProviderDefinition MainWindow::providerById(const QString &id) const {
    const QList<ProviderDefinition> providers = providersWidget->providers();
    for (const ProviderDefinition &provider : providers) {
        if (provider.id == id)
            return provider;
    }
    return ProviderDefinition();
}

QString MainWindow::modelSummary(const ModelSetup &setup) const {
    const QString provider = providerById(setup.providerId).name;
    const QString model = setup.modelName.isEmpty() ? tr("model not selected") : setup.modelName;
    const QString separator = QStringLiteral(" %1 ").arg(QChar(0x00B7));
    return QStringList{provider, model, tr("%1 tokens").arg(setup.maxTokens),
                       tr("t=%1").arg(setup.temperature)}.join(separator);
}

void MainWindow::refreshProviderChoices() {
    const QList<ProviderDefinition> providers = providersWidget->providers();
    defaultModelWidget->setProviders(providers);
    for (const QPointer<TaskWidget> &task : currentTaskWidgets())
        task->setProviders(providers);
    refreshTaskDefaults();
}

void MainWindow::refreshTaskDefaults() {
    const ModelSetup setup = defaultModelWidget->setup();
    const QString summary = modelSummary(setup);
    for (const QPointer<TaskWidget> &task : currentTaskWidgets())
        task->setDefaultModel(setup, summary);
}

void MainWindow::connectModelSetup(ModelSetupWidget *widget) {
    connect(widget, &ModelSetupWidget::modelsReloadRequested, this,
            [this, widget](ModelSelectBox *target, int generation) {
                requestModelList(widget->setup().providerId, target, generation);
            });
    connect(widget, &ModelSetupWidget::modelParametersRequested, this, [this, widget]() {
        editModelParameters(widget);
    });
    connect(widget, &ModelSetupWidget::testRequested, this, [this, widget]() {
        testModelSetup(widget);
    });
}

void MainWindow::clearModelParametersForProvider(const QString &providerId) {
    QList<ModelSetupWidget *> widgets{defaultModelWidget};
    for (const QPointer<TaskWidget> &task : currentTaskWidgets())
        widgets.append(task->customModelWidget());
    for (ModelSetupWidget *widget : widgets) {
        if (widget->setup().providerId == providerId)
            widget->setModelParameters(QJsonObject());
    }
    refreshTaskDefaults();
}

void MainWindow::requestRemoveProvider(const QString &providerId) {
    const ProviderDefinition provider = providerById(providerId);
    QStringList users;
    if (defaultModelWidget->setup().providerId == providerId)
        users.append(tr("Default model"));
    for (const QPointer<TaskWidget> &task : currentTaskWidgets()) {
        if (task->usesCustomModel() && task->customModelWidget()->setup().providerId == providerId)
            users.append(task->name().isEmpty() ? tr("<Unnamed>") : task->name());
    }

    if (!users.isEmpty()) {
        QMessageBox::information(this, tr("Remove Provider"),
                                 tr("Provider \"%1\" is used by: %2.\n"
                                    "Switch them to another provider first.")
                                     .arg(provider.name, users.join(QStringLiteral(", "))));
        return;
    }
    if (QMessageBox::question(this, tr("Remove Provider"),
                              tr("Do you want to remove provider \"%1\"?").arg(provider.name),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    providersWidget->removeProvider(providerId);
}

void MainWindow::requestModelList(const QString &providerId, ModelSelectBox *target, int generation) {
    QPointer<ModelSelectBox> targetSelector(target);
    loadModelList(providerById(providerId),
                  [targetSelector, generation](const ModelInfoList &models, const QString &error) {
        if (!targetSelector || targetSelector->currentReloadGeneration() != generation)
            return;
        if (error.isEmpty())
            targetSelector->setModels(models);
        else
            targetSelector->setLoadError(error);
    });
}

void MainWindow::loadModelList(const ProviderDefinition &provider, ModelListCallback callback) {
    const QString baseUrl = provider.apiEndpoint.trimmed();
    const QString apiKey = provider.apiKey.trimmed();
    const QString proxy = provider.proxy.trimmed();
    const QString cacheKey = baseUrl + QLatin1Char('\n') + apiKey + QLatin1Char('\n') + proxy;

    const auto cached = cachedModelLists.constFind(cacheKey);
    if (cached != cachedModelLists.cend() && cached->age.isValid()
        && cached->age.elapsed() < kModelListCacheTtlMs) {
        callback(cached->models, QString());
        return;
    }

    const int requestId = ++nextModelRequestId;
    pendingModelRequests.insert(requestId, PendingModelRequest{cacheKey, std::move(callback)});
    modelListLoader->loadModels(requestId, baseUrl, apiKey, proxy);
}

void MainWindow::handleModelListLoaded(int requestId, const ModelInfoList &models) {
    if (!pendingModelRequests.contains(requestId))
        return;

    const PendingModelRequest request = pendingModelRequests.take(requestId);
    CachedModelList &cached = cachedModelLists[request.cacheKey];
    cached.models = models;
    cached.age.start();

    request.callback(models, QString());
}

void MainWindow::handleModelListFailed(int requestId, const QString &message) {
    if (!pendingModelRequests.contains(requestId))
        return;

    const PendingModelRequest request = pendingModelRequests.take(requestId);
    request.callback(ModelInfoList(), message);
}

void MainWindow::testProvider(const ProviderDefinition &provider) {
    providersWidget->setTesting(true);
    loadModelList(provider, [this](const ModelInfoList &models, const QString &error) {
        providersWidget->setTesting(false);
        if (!error.isEmpty())
            showConnectionTestResult(false, error);
        else
            showConnectionTestResult(true, tr("Connected. Models available: %1.").arg(models.size()));
    });
}

void MainWindow::testModelSetup(ModelSetupWidget *target) {
    const ModelSetup setup = target->setup();
    const ProviderDefinition provider = providerById(setup.providerId);
    QPointer<ModelSetupWidget> widget(target);
    target->setTesting(true);

    if (setup.modelName.isEmpty()) {
        // Без модели запрос к чату не отправить: проверяем адрес, ключ и прокси списком моделей.
        loadModelList(provider, [this, widget](const ModelInfoList &models, const QString &error) {
            if (widget)
                widget->setTesting(false);
            if (!error.isEmpty()) {
                showConnectionTestResult(false, error);
                return;
            }
            showConnectionTestResult(true, tr("Connected. Models available: %1.\n"
                                              "Select a model to also check a chat request.")
                                               .arg(models.size()));
        });
        return;
    }

    auto *request = new LlmRequest(this);
    connect(request, &LlmRequest::finished, this,
            [this, request, widget, model = setup.modelName](const LlmRequest::Result &result) {
        request->deleteLater();
        if (widget)
            widget->setTesting(false);
        if (result.status == LlmRequest::Status::Success)
            showConnectionTestResult(true, tr("Connected. Model \"%1\" replied.").arg(model));
        else
            showConnectionTestResult(false, result.errorMessage);
    });
    request->start(LlmRequest::connectionTestOptions(provider, setup));
}

void MainWindow::showConnectionTestResult(bool ok, const QString &message) {
    // Немодальное окно: результат приходит из обработчика сетевого ответа.
    auto *box = new QMessageBox(ok ? QMessageBox::Information : QMessageBox::Warning,
                                tr("Test Connection"),
                                ok ? message : tr("Connection test failed.\n\n%1").arg(message),
                                QMessageBox::Ok, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

void MainWindow::editChatFonts() {
    auto *dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Chat Fonts"));
    dialog->setMinimumWidth(360);
    auto *layout = new QFormLayout(dialog);

    auto *messageFont = new FontSelectBox(FontSelectBox::Filter::All, chatFonts.messageFamily, dialog);
    auto *codeFont = new FontSelectBox(FontSelectBox::Filter::Monospaced, chatFonts.codeFamily, dialog);
    layout->addRow(tr("Message font"), messageFont);
    layout->addRow(tr("Code font"), codeFont);

    auto *preview = new QGroupBox(tr("Preview"), dialog);
    auto *previewLayout = new QVBoxLayout(preview);
    auto *messageSample = new QLabel(tr("Here is a short example."), preview);
    auto *codeSample = new QLabel(QStringLiteral("const auto answer = 42;"), preview);
    previewLayout->addWidget(messageSample);
    previewLayout->addWidget(codeSample);
    layout->addRow(preview);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    const auto updatePreview = [=]() {
        messageSample->setFont(QFont(messageFont->currentValue(), ChatFonts::pointSize));
        codeSample->setFont(QFont(codeFont->currentValue(), ChatFonts::pointSize));
        buttons->button(QDialogButtonBox::Ok)->setEnabled(
            !messageFont->currentValue().isEmpty() && !codeFont->currentValue().isEmpty());
    };
    connect(messageFont, &FontSelectBox::currentValueChanged, dialog, updatePreview);
    connect(codeFont, &FontSelectBox::currentValueChanged, dialog, updatePreview);
    updatePreview();
    layout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(dialog, &QDialog::accepted, this, [this, messageFont, codeFont]() {
        chatFonts.messageFamily = messageFont->currentValue();
        chatFonts.codeFamily = codeFont->currentValue();
        emit chatFontsChanged(chatFonts);
        saveConfig();
    });
    dialog->open();
}

void MainWindow::editModelParameters(ModelSetupWidget *target) {
    const ModelSetup setup = target->setup();
    const QString modelId = setup.modelName;
    if (modelId.isEmpty())
        return;

    const QJsonObject saved = setup.modelParameters;
    auto *dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Model Parameters"));
    auto *layout = new QFormLayout(dialog);
    auto *status = new QLabel(tr("Loading model parameters..."), dialog);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addRow(status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    auto *ok = buttons->button(QDialogButtonBox::Ok);
    ok->setEnabled(false);
    layout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    dialog->open();

    loadModelList(providerById(setup.providerId),
                  [this, dialog = QPointer<QDialog>(dialog), layout, status, buttons, ok,
                   modelId, saved, target = QPointer<ModelSetupWidget>(target)]
                  (const ModelInfoList &models, const QString &error) {
        if (!dialog)
            return;
        if (!error.isEmpty()) {
            status->setText(error);
            return;
        }

        ModelInfo model;
        for (const ModelInfo &entry : models) {
            if (entry.id == modelId) {
                model = entry;
                break;
            }
        }

        int row = 1;
        auto addChoice = [&](const QString &label, const QStringList &values, const QString &value) {
            auto *choice = new QComboBox(dialog);
            choice->addItem(tr("Provider default"));
            choice->addItems(values);
            choice->setCurrentIndex(qMax(0, choice->findText(value)));
            layout->insertRow(row++, label, choice);
            return choice;
        };

        QComboBox *effort = nullptr;
        const bool useReasoningObject = model.supportedParameters.contains("reasoning");
        if (!model.reasoningEfforts.isEmpty()
            && (useReasoningObject || model.supportedParameters.contains("reasoning_effort"))) {
            auto reasoningEffort = [](const QJsonObject &parameters) {
                return parameters.contains("reasoning")
                    ? parameters.value("reasoning").toObject().value("effort").toString()
                    : parameters.value("reasoning_effort").toString();
            };
            effort = addChoice(tr("Reasoning effort"), model.reasoningEfforts, reasoningEffort(saved));
        }

        QComboBox *verbosity = nullptr;
        if (model.supportedParameters.contains("verbosity")) {
            verbosity = addChoice(tr("Verbosity"), {"low", "medium", "high"}, saved.value("verbosity").toString());
        }

        QHash<QString, QLineEdit *> numbers;
        for (const QString &key : {QStringLiteral("top_p"), QStringLiteral("top_k")}) {
            if (!model.supportedParameters.contains(key))
                continue;
            auto *edit = new QLineEdit(dialog);
            const bool isTopP = key == QLatin1String("top_p");
            QValidator *validator;
            if (isTopP) {
                auto *decimal = new QDoubleValidator(0.0, 1.0, 6, edit);
                decimal->setNotation(QDoubleValidator::StandardNotation);
                validator = decimal;
            } else {
                validator = new QIntValidator(0, std::numeric_limits<int>::max(), edit);
            }
            QLocale locale = QLocale::c();
            locale.setNumberOptions(QLocale::RejectGroupSeparator);
            validator->setLocale(locale);
            edit->setValidator(validator);
            edit->setPlaceholderText(tr("Provider default"));
            const QJsonValue value = saved.value(key);
            if (value.isDouble())
                edit->setText(isTopP ? QString::number(value.toDouble(), 'f', 6)
                                    : QString::number(value.toInt()));
            layout->insertRow(row++, isTopP ? tr("Top P") : tr("Top K"), edit);
            numbers.insert(key, edit);
        }

        if (row == 1) {
            status->setText(saved.isEmpty()
                ? tr("The provider catalog lists no configurable parameters for this model.")
                : tr("The provider catalog lists no configurable parameters for this model. "
                     "Click OK to clear the saved parameters."));
            ok->setEnabled(!saved.isEmpty());
        } else {
            status->hide();
            layout->removeWidget(status);
            auto updateOk = [ok, numbers]() {
                for (const auto *edit : numbers) {
                    if (!edit->text().isEmpty() && !edit->hasAcceptableInput()) {
                        ok->setEnabled(false);
                        return;
                    }
                }
                ok->setEnabled(true);
            };
            for (auto *edit : numbers)
                connect(edit, &QLineEdit::textChanged, dialog, updateOk);
            updateOk();
        }
        connect(buttons, &QDialogButtonBox::accepted, dialog,
                [this, dialog, effort, verbosity, useReasoningObject, numbers, target]() {
            if (!target) {
                dialog->reject();
                return;
            }
            QJsonObject parameters;
            if (effort && effort->currentIndex() > 0) {
                const QString value = effort->currentText();
                if (useReasoningObject)
                    parameters.insert("reasoning", QJsonObject{{"effort", value}});
                else
                    parameters.insert("reasoning_effort", value);
            }
            if (verbosity && verbosity->currentIndex() > 0)
                parameters.insert("verbosity", verbosity->currentText());
            for (auto it = numbers.cbegin(); it != numbers.cend(); ++it) {
                if (!it.value()->text().isEmpty())
                    parameters.insert(it.key(), it.value()->text().toDouble());
            }
            target->setModelParameters(parameters);
            refreshTaskDefaults();
            saveConfig();
            dialog->accept();
        });
    });
}

void MainWindow::handleGlobalHotkey(int taskIndex) {
    if (TaskWindow::isAnyCapturingSelection())
        return;

    const AppConfig config = buildConfigFromUi();
    const bool openMenu = taskIndex == HotkeyManager::MenuHotkey;
    if (!openMenu && (taskIndex < 0 || taskIndex >= config.tasks.size()))
        return;

    // Любой хоткей закрывает открытое меню; хоткей меню затем открывает новое.
    if (menuWindow && menuWindow->isMenuOpen())
        menuWindow->close();

    auto *taskWindow = new TaskWindow(config.tasks, config.settings);
    connect(qApp, &QApplication::aboutToQuit, taskWindow, &QWidget::close);
    // Снимок виджетов задач: индексы задач в окне соответствуют порядку на момент запуска,
    // даже если пользователь потом переставит или удалит вкладки.
    const QList<QPointer<TaskWidget>> taskWidgets = currentTaskWidgets();
    connect(taskWindow, &TaskWindow::chatWindowCreated, this,
            [this, taskWidgets](ChatWindow *chat, int index) {
                attachChatWindow(chat, taskWidgets.value(index));
            });
    if (openMenu) {
        menuWindow = taskWindow;
        taskWindow->showMenu();
    } else {
        taskWindow->runTask(taskIndex);
    }
}

void MainWindow::attachChatWindow(ChatWindow *chat, const QPointer<TaskWidget> &taskWidget) {
    connect(qApp, &QApplication::aboutToQuit, chat, &QWidget::close);
    connect(this, &MainWindow::chatFontsChanged, chat, &ChatWindow::setChatFonts);
    connect(chat, &ChatWindow::responsePrefsChanged, this,
            [taskWidget](const QSize &size, int zoom) {
                if (!taskWidget)
                    return;
                taskWidget->setResponseWindowSize(size);
                taskWidget->setResponseZoom(zoom);
            });
    connect(chat, &ChatWindow::closed, this, &MainWindow::saveConfig);
}

void MainWindow::createTrayIcon() {
    QMenu *trayMenu = new QMenu(this);
    QAction *restoreAction = trayMenu->addAction(tr("Settings"));
    QAction *quitAction = trayMenu->addAction(tr("Exit"));

    connect(restoreAction, &QAction::triggered, this, [this]() {
        showNormal();
        raise();
        activateWindow();
    });
    connect(quitAction, &QAction::triggered, qApp, &QApplication::quit);

    trayIcon = new QSystemTrayIcon(this);
    trayIcon->setIcon(QIcon(":/icons/app.png"));
    trayIcon->setToolTip(QCoreApplication::applicationName());
    trayIcon->setContextMenu(trayMenu);
    connect(trayIcon, &QSystemTrayIcon::activated,
            this, &MainWindow::onTrayIconActivated);
    trayIcon->show();
}

void MainWindow::onTrayIconActivated(QSystemTrayIcon::ActivationReason reason) {
    if (reason == QSystemTrayIcon::Trigger ||
        reason == QSystemTrayIcon::DoubleClick) {
        showNormal();
        raise();
        activateWindow();
    }
}
