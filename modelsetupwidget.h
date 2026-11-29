#ifndef MODELSETUPWIDGET_H
#define MODELSETUPWIDGET_H

#include <QJsonObject>
#include <QList>
#include <QWidget>

#include "configstore.h"

class ModelSelectBox;
class QComboBox;
class QDoubleSpinBox;
class QPushButton;
class QSpinBox;

// Редактор связки "провайдер + модель + параметры". Используется для модели по умолчанию
// в общих настройках и для своей модели задачи.
class ModelSetupWidget : public QWidget {
    Q_OBJECT

public:
    explicit ModelSetupWidget(QWidget *parent = nullptr);

    // Обновляет список провайдеров, сохраняя выбранного.
    void setProviders(const QList<ProviderDefinition> &providers);
    void setSetup(const ModelSetup &setup);
    ModelSetup setup() const;
    void setModelParameters(const QJsonObject &parameters);
    void setTesting(bool testing);

signals:
    void changed();
    void modelsReloadRequested(ModelSelectBox *target, int generation);
    void modelParametersRequested();
    void testRequested();

private:
    QComboBox *providerBox;
    ModelSelectBox *modelBox;
    QPushButton *parametersButton;
    QSpinBox *maxTokensBox;
    QDoubleSpinBox *temperatureBox;
    QPushButton *testButton;
    QString providerId;
    QJsonObject parameters;

    void selectProviderInBox();
    void handleProviderChanged(int index);
};

#endif // MODELSETUPWIDGET_H
