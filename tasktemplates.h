#ifndef TASKTEMPLATES_H
#define TASKTEMPLATES_H

#include <QList>
#include <QString>

#include "configstore.h"

// Готовые задачи для меню стрелки у вкладки "+": категория (подменю), эмодзи, название,
// промпт и режим ответа. Модель шаблон не задает: задача использует модель по умолчанию.
struct TaskTemplate {
    QString category;
    // Ставится перед названием добавленной задачи; в меню показывается только name.
    QString emoji;
    QString name;
    QString prompt;
    bool insertMode = true;
    bool waitForQuestion = false;

    TaskDefinition toDefinition() const;
};

// Шаблоны одной категории идут подряд, категории в порядке показа в меню.
const QList<TaskTemplate> &taskTemplates();

#endif // TASKTEMPLATES_H
