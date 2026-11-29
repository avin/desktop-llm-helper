#include "taskwidget.h"
#include "ui_taskwidget.h"
#include "modelsetupwidget.h"
#include <QButtonGroup>
#include <QGridLayout>
#include <QLabel>
#include <QPalette>
#include <QFrame>
#include <QLineEdit>
#include <QTextEdit>
#include <QRadioButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QPushButton>

#include <algorithm>

namespace {
constexpr int kPromptHelpWidth = 400;
constexpr int kCustomModelIndent = 20;
}

TaskWidget::TaskWidget(QWidget *parent)
    : QWidget(parent)
      , ui(new Ui::TaskWidget) {
    ui->setupUi(this);
    ui->radioInsert->setChecked(true);
    ui->textEditPrompt->setAcceptRichText(false);

    connect(ui->lineEditName, &QLineEdit::textChanged, this, &TaskWidget::configChanged);
    connect(ui->textEditPrompt, &QTextEdit::textChanged, this, &TaskWidget::configChanged);
    connect(ui->pushButtonPromptHelp, &QPushButton::clicked, this, &TaskWidget::showPromptHelp);
    connect(ui->checkBoxShowInMenu, &QCheckBox::toggled, this, &TaskWidget::configChanged);
    connect(ui->lineEditTaskHotkey, &QLineEdit::textChanged, this, &TaskWidget::configChanged);
    connect(ui->pushButtonClearHotkey, &QToolButton::clicked, ui->lineEditTaskHotkey, &QLineEdit::clear);
    connect(ui->radioInsert, &QRadioButton::toggled, this, &TaskWidget::configChanged);
    connect(ui->radioWindow, &QRadioButton::toggled, this, &TaskWidget::configChanged);
    // Вопрос перед отправкой возможен только в окне, поэтому в режиме вставки галка не показывается.
    ui->checkBoxWaitForQuestion->setVisible(ui->radioWindow->isChecked());
    connect(ui->radioWindow, &QRadioButton::toggled, ui->checkBoxWaitForQuestion, &QCheckBox::setVisible);
    connect(ui->checkBoxWaitForQuestion, &QCheckBox::toggled, this, &TaskWidget::configChanged);

    createModelBlock();
}

void TaskWidget::createModelBlock() {
    auto *block = new QGridLayout;
    block->setHorizontalSpacing(6);
    block->setColumnStretch(2, 1);
    radioDefaultModel = new QRadioButton(tr("Default"), this);
    radioCustomModel = new QRadioButton(tr("Custom"), this);
    // Своя группа: иначе переключатели модели были бы взаимоисключающими с режимом ответа.
    auto *group = new QButtonGroup(this);
    group->addButton(radioDefaultModel);
    group->addButton(radioCustomModel);
    radioDefaultModel->setChecked(true);

    defaultModelSummary = new QLabel(this);
    defaultModelSummary->setTextFormat(Qt::PlainText);
    defaultModelSummary->setForegroundRole(QPalette::PlaceholderText);
    defaultModelSummary->setToolTip(tr("Change the default model in General Settings"));

    customModel = new ModelSetupWidget(this);
    customModel->setVisible(false);
    auto *customRow = new QHBoxLayout;
    customRow->setContentsMargins(kCustomModelIndent, 0, 0, 0);
    customRow->addWidget(customModel);

    block->addWidget(new QLabel(tr("Model:"), this), 0, 0);
    block->addWidget(radioDefaultModel, 0, 1);
    block->addWidget(defaultModelSummary, 0, 2);
    block->addWidget(radioCustomModel, 1, 1);
    block->addLayout(customRow, 2, 1, 1, 2);

    const int promptIndex = ui->verticalLayout->indexOf(ui->textEditPrompt);
    ui->verticalLayout->insertLayout(promptIndex + 1, block);

    connect(radioCustomModel, &QRadioButton::toggled, this, &TaskWidget::handleCustomModelToggled);
    connect(customModel, &ModelSetupWidget::changed, this, &TaskWidget::configChanged);
}

void TaskWidget::handleCustomModelToggled(bool custom) {
    // Первое переключение на свою модель начинается с копии модели по умолчанию.
    if (custom && !customModelFilled) {
        customModel->setSetup(defaultSetup);
        customModelFilled = true;
    }
    customModel->setVisible(custom);
    emit configChanged();
}

TaskWidget::~TaskWidget() {
    delete ui;
}

void TaskWidget::showPromptHelp() {
    // Всплывающее окно, а не tooltip: оно не исчезает при движении мыши и закрывается
    // кликом вне его. Окно - QFrame: QLabel переопределяет mousePressEvent, и popup
    // из QLabel не закрывался бы кликом снаружи.
    auto *popup = new QFrame(this, Qt::Popup);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setFrameStyle(QFrame::Box | QFrame::Plain);
    popup->setBackgroundRole(QPalette::ToolTipBase);
    popup->setAutoFillBackground(true);

    auto *text = new QLabel(tr(
        "<p><b>What is a prompt</b><br>"
        "An instruction for the model: what to do with the text you select. "
        "For example: <i>Fix grammar and spelling.</i></p>"
        "<p><b>How the selected text is sent</b><br>"
        "By default, the model gets your prompt and, separately, the selected text. "
        "This works for most tasks.</p>"
        "<p><b>Placing the text inside the prompt</b><br>"
        "Write {{text}} where the selected text should go, and it will be inserted there. "
        "Handy when the text must sit in the middle of the instruction, for example:<br>"
        "<i>Answer only yes or no: is \"{{text}}\" a valid email address?</i></p>"), popup);
    text->setTextFormat(Qt::RichText);
    text->setWordWrap(true);
    text->setForegroundRole(QPalette::ToolTipText);
    auto *layout = new QVBoxLayout(popup);
    layout->setContentsMargins(8, 4, 8, 4);
    layout->addWidget(text);
    popup->setFixedWidth(kPromptHelpWidth);
    popup->setFixedHeight(popup->heightForWidth(kPromptHelpWidth));

    // Под кнопкой, по ее правому краю: окно не выходит за пределы вкладки.
    QWidget *button = ui->pushButtonPromptHelp;
    popup->move(button->mapToGlobal(QPoint(button->width() - popup->width(), button->height() + 2)));
    popup->show();
}

QString TaskWidget::name() const {
    return ui->lineEditName->text();
}

QString TaskWidget::prompt() const {
    return ui->textEditPrompt->toPlainText();
}

bool TaskWidget::insertMode() const {
    return ui->radioInsert->isChecked();
}

void TaskWidget::setName(const QString &name) {
    ui->lineEditName->setText(name);
}

void TaskWidget::setPrompt(const QString &prompt) {
    ui->textEditPrompt->setPlainText(prompt);
}

void TaskWidget::setInsertMode(bool insert) {
    if (insert)
        ui->radioInsert->setChecked(true);
    else
        ui->radioWindow->setChecked(true);
}

void TaskWidget::setProviders(const QList<ProviderDefinition> &providers) {
    customModel->setProviders(providers);
    if (usesCustomModel())
        return;
    // Скрытая своя настройка ссылается на удаленного провайдера: при следующем выборе Custom
    // она снова заполняется копией модели по умолчанию.
    const QString providerId = customModel->setup().providerId;
    const bool found = std::any_of(providers.cbegin(), providers.cend(),
                                   [&](const ProviderDefinition &provider) { return provider.id == providerId; });
    if (!found)
        customModelFilled = false;
}

void TaskWidget::setDefaultModel(const ModelSetup &setup, const QString &summary) {
    defaultSetup = setup;
    defaultModelSummary->setText(summary);
}

bool TaskWidget::usesCustomModel() const {
    return radioCustomModel->isChecked();
}

void TaskWidget::setResponseWindowSize(const QSize &size) {
    if (!size.isValid())
        return;
    responseWidth = size.width();
    responseHeight = size.height();
}

void TaskWidget::setResponseZoom(int zoom) {
    responseZoomValue = zoom;
}

TaskDefinition TaskWidget::toDefinition() const {
    TaskDefinition def;
    def.name = name();
    def.prompt = prompt();
    def.hotkey = ui->lineEditTaskHotkey->text();
    def.showInMenu = ui->checkBoxShowInMenu->isChecked();
    def.insertMode = insertMode();
    def.waitForQuestion = ui->checkBoxWaitForQuestion->isChecked();
    def.useCustomModel = usesCustomModel();
    if (def.useCustomModel)
        def.customModel = customModel->setup();
    def.responseWidth = responseWidth;
    def.responseHeight = responseHeight;
    def.responseZoom = responseZoomValue;
    return def;
}

void TaskWidget::applyDefinition(const TaskDefinition &definition) {
    setName(definition.name);
    setPrompt(definition.prompt);
    ui->lineEditTaskHotkey->setText(definition.hotkey);
    ui->checkBoxShowInMenu->setChecked(definition.showInMenu);
    setInsertMode(definition.insertMode);
    ui->checkBoxWaitForQuestion->setChecked(definition.waitForQuestion);
    customModelFilled = definition.useCustomModel;
    if (customModelFilled)
        customModel->setSetup(definition.customModel);
    if (definition.useCustomModel)
        radioCustomModel->setChecked(true);
    else
        radioDefaultModel->setChecked(true);
    responseWidth = definition.responseWidth;
    responseHeight = definition.responseHeight;
    responseZoomValue = definition.responseZoom;
}

QLineEdit *TaskWidget::hotkeyEdit() const {
    return ui->lineEditTaskHotkey;
}
