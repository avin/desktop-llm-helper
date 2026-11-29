#include "modelsetupwidget.h"

#include "modelselectbox.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>

ModelSetupWidget::ModelSetupWidget(QWidget *parent)
    : QWidget(parent)
    , providerBox(new QComboBox(this))
    , modelBox(new ModelSelectBox(this))
    , parametersButton(new QPushButton(tr("Model Parameters..."), this))
    , maxTokensBox(new QSpinBox(this))
    , temperatureBox(new QDoubleSpinBox(this))
    , testButton(new QPushButton(tr("Test"), this)) {
    modelBox->setEmptyLabel(tr("Not selected"));
    modelBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    parametersButton->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Ignored);
    parametersButton->setEnabled(false);
    maxTokensBox->setRange(1, 1000000);
    temperatureBox->setRange(0.0, 2.0);
    temperatureBox->setSingleStep(0.1);
    temperatureBox->setDecimals(2);
    testButton->setToolTip(tr("Send a short request with this provider, model and parameters"));
    // Ширина не меняется при смене текста на "Testing...": кнопка не прыгает.
    testButton->setMinimumWidth(qMax(testButton->sizeHint().width(),
                                     testButton->fontMetrics().horizontalAdvance(tr("Testing...")) + 24));

    auto *layout = new QGridLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setHorizontalSpacing(6);
    layout->setVerticalSpacing(6);
    layout->setColumnStretch(1, 1);

    layout->addWidget(new QLabel(tr("Provider"), this), 0, 0);
    layout->addWidget(providerBox, 0, 1, 1, 2);

    layout->addWidget(new QLabel(tr("Model"), this), 1, 0);
    layout->addWidget(modelBox, 1, 1);
    layout->addWidget(parametersButton, 1, 2);

    layout->addWidget(new QLabel(tr("Max Tokens"), this), 2, 0);
    auto *numbers = new QHBoxLayout;
    numbers->setSpacing(6);
    numbers->addWidget(maxTokensBox);
    numbers->addSpacing(12);
    numbers->addWidget(new QLabel(tr("Temperature"), this));
    numbers->addWidget(temperatureBox);
    numbers->addStretch(1);
    layout->addLayout(numbers, 2, 1, 1, 2);

    auto *testRow = new QHBoxLayout;
    testRow->addWidget(testButton);
    testRow->addStretch(1);
    layout->addLayout(testRow, 3, 1, 1, 2);

    setSetup(ModelSetup());

    connect(providerBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ModelSetupWidget::handleProviderChanged);
    connect(modelBox, &ModelSelectBox::currentModelChanged, this, [this](const QString &modelId) {
        // Параметры относятся к конкретной модели из каталога провайдера.
        parameters = QJsonObject();
        parametersButton->setEnabled(!modelId.isEmpty());
        emit changed();
    });
    connect(modelBox, &ModelSelectBox::modelsReloadRequested, this, &ModelSetupWidget::modelsReloadRequested);
    connect(parametersButton, &QPushButton::clicked, this, &ModelSetupWidget::modelParametersRequested);
    connect(maxTokensBox, QOverload<int>::of(&QSpinBox::valueChanged), this, &ModelSetupWidget::changed);
    connect(temperatureBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &ModelSetupWidget::changed);
    connect(testButton, &QPushButton::clicked, this, &ModelSetupWidget::testRequested);
}

void ModelSetupWidget::setProviders(const QList<ProviderDefinition> &providers) {
    const QSignalBlocker blocker(providerBox);
    providerBox->clear();
    for (const ProviderDefinition &provider : providers)
        providerBox->addItem(provider.name, provider.id);
    selectProviderInBox();
}

void ModelSetupWidget::setSetup(const ModelSetup &setup) {
    const QSignalBlocker providerBlocker(providerBox);
    const QSignalBlocker tokensBlocker(maxTokensBox);
    const QSignalBlocker temperatureBlocker(temperatureBox);
    providerId = setup.providerId;
    selectProviderInBox();
    modelBox->setCurrentModel(setup.modelName);
    parameters = setup.modelParameters;
    parametersButton->setEnabled(!setup.modelName.isEmpty());
    maxTokensBox->setValue(setup.maxTokens);
    temperatureBox->setValue(setup.temperature);
}

ModelSetup ModelSetupWidget::setup() const {
    ModelSetup result;
    result.providerId = providerId;
    result.modelName = modelBox->currentModel();
    result.maxTokens = maxTokensBox->value();
    result.temperature = temperatureBox->value();
    result.modelParameters = parameters;
    return result;
}

void ModelSetupWidget::setModelParameters(const QJsonObject &modelParameters) {
    parameters = modelParameters;
}

void ModelSetupWidget::setTesting(bool testing) {
    testButton->setEnabled(!testing);
    testButton->setText(testing ? tr("Testing...") : tr("Test"));
}

void ModelSetupWidget::selectProviderInBox() {
    providerBox->setCurrentIndex(providerBox->findData(providerId));
}

void ModelSetupWidget::handleProviderChanged(int index) {
    providerId = providerBox->itemData(index).toString();
    // Модель другого провайдера почти никогда не подходит: выбор начинается заново.
    modelBox->setCurrentModel(QString());
    parameters = QJsonObject();
    parametersButton->setEnabled(false);
    emit changed();
}
