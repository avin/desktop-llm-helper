#ifndef PROVIDERTEMPLATES_H
#define PROVIDERTEMPLATES_H

#include <QList>
#include <QString>

#include "configstore.h"

// Преднастроенные провайдеры для меню кнопки Add: имя, тип и адрес сервиса.
// Ключ пользователь вводит сам.
struct ProviderTemplate {
    QString name;
    ProviderType type = ProviderType::OpenAiCompatible;
    QString apiEndpoint;
    // Локальный сервер: ключ не нужен, в меню идет после облачных.
    bool local = false;
};

const QList<ProviderTemplate> &providerTemplates();

#endif // PROVIDERTEMPLATES_H
