#ifndef PROVIDERSWIDGET_H
#define PROVIDERSWIDGET_H

#include <QList>
#include <QWidget>

#include <functional>

#include "configstore.h"

class QLineEdit;
class QListWidget;
class QPushButton;
class QToolButton;

// Вкладка провайдеров: список слева, параметры подключения выбранного провайдера справа.
class ProvidersWidget : public QWidget {
    Q_OBJECT

public:
    explicit ProvidersWidget(QWidget *parent = nullptr);

    void setProviders(const QList<ProviderDefinition> &providers);
    QList<ProviderDefinition> providers() const { return items; }
    // Удаление после подтверждения: проверку, что провайдер не используется, делает вызывающий.
    void removeProvider(const QString &id);
    void setTesting(bool isTesting);

signals:
    void providersChanged();
    // Адрес провайдера изменился: сохраненные параметры его моделей больше не актуальны.
    void endpointChanged(const QString &providerId);
    void testRequested(const ProviderDefinition &provider);
    void removeRequested(const QString &providerId);

private:
    QListWidget *listWidget;
    QToolButton *addButton;
    QPushButton *removeButton;
    QLineEdit *nameEdit;
    QLineEdit *endpointEdit;
    QLineEdit *keyEdit;
    QLineEdit *proxyEdit;
    QPushButton *testButton;
    QList<ProviderDefinition> items;
    bool updating = false;
    bool testing = false;

    int currentRow() const;
    void showCurrent();
    void editCurrent(const std::function<void(ProviderDefinition &)> &edit);
    // Добавляет провайдера с новым id и уникальным именем и выбирает его.
    void addProvider(ProviderDefinition provider);
    void finishNameEdit();
    QString uniqueName(const QString &base, int exceptRow) const;
};

#endif // PROVIDERSWIDGET_H
