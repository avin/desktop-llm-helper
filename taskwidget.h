#ifndef TASKWIDGET_H
#define TASKWIDGET_H

#include <QWidget>
#include <QString>
#include <QSize>

namespace Ui {
    class TaskWidget;
}

#include "configstore.h"

class ModelSetupWidget;
class QButtonGroup;
class QLabel;
class QLineEdit;
class QRadioButton;

class TaskWidget : public QWidget {
    Q_OBJECT

public:
    explicit TaskWidget(QWidget *parent = nullptr);
    ~TaskWidget();

    QString name() const;
    QString prompt() const;
    bool insertMode() const;
    void setName(const QString &name);
    void setPrompt(const QString &prompt);
    void setInsertMode(bool insert);

    // Провайдеры для выбора своей модели и сводка модели по умолчанию.
    void setProviders(const QList<ProviderDefinition> &providers);
    void setDefaultModel(const ModelSetup &setup, const QString &summary);
    bool usesCustomModel() const;
    ModelSetupWidget *customModelWidget() const { return customModel; }

    void setResponseWindowSize(const QSize &size);
    void setResponseZoom(int zoom);

    TaskDefinition toDefinition() const;
    void applyDefinition(const TaskDefinition &definition);
    QLineEdit *hotkeyEdit() const;

signals:
    void configChanged();

private:
    Ui::TaskWidget *ui;
    QRadioButton *radioDefaultModel;
    QRadioButton *radioCustomModel;
    QLabel *defaultModelSummary;
    ModelSetupWidget *customModel;
    ModelSetup defaultSetup;
    // Своя модель уже заполнена (загружена или скопирована из модели по умолчанию).
    bool customModelFilled = false;
    int responseWidth = 600;
    int responseHeight = 200;
    int responseZoomValue = 0;

    void createModelBlock();
    void handleCustomModelToggled(bool custom);
    void showPromptHelp();
};

#endif // TASKWIDGET_H
