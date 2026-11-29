#include <QMenu>
#include <QSet>
#include <QSignalSpy>
#include <QTest>

#include "tasktabbar.h"
#include "tasktemplates.h"

class TaskTemplatesTest : public QObject {
    Q_OBJECT

private slots:
    void templatesAreComplete();
    void categoriesAreContiguous();
    void templateFillsTaskDefinition();
    void addTabClickAddsTask();
    void addTabArrowOpensMenu();
    void addTabWithoutMenuHasNoArrow();

private:
    struct Tabs {
        TaskTabWidget widget;
        QMenu *menu = nullptr;
    };
    static void fillTabs(Tabs &tabs, bool withMenu);
};

void TaskTemplatesTest::templatesAreComplete() {
    QSet<QString> names;
    QSet<QString> emojis;
    for (const TaskTemplate &preset : taskTemplates()) {
        QVERIFY2(!preset.category.isEmpty(), qPrintable(preset.name));
        QVERIFY(!preset.name.isEmpty());
        QVERIFY2(!preset.emoji.isEmpty(), qPrintable(preset.name));
        QVERIFY2(!emojis.contains(preset.emoji), qPrintable(preset.name));
        emojis.insert(preset.emoji);
        QVERIFY2(!preset.prompt.trimmed().isEmpty(), qPrintable(preset.name));
        QVERIFY2(!names.contains(preset.name), qPrintable(preset.name));
        names.insert(preset.name);
        // Вопрос перед отправкой бывает только в окне ответа.
        QVERIFY2(!(preset.insertMode && preset.waitForQuestion), qPrintable(preset.name));
    }
    QVERIFY(names.size() >= 20);
}

void TaskTemplatesTest::categoriesAreContiguous() {
    QSet<QString> finished;
    QString current;
    for (const TaskTemplate &preset : taskTemplates()) {
        if (preset.category == current)
            continue;
        QVERIFY2(!finished.contains(preset.category), qPrintable(preset.category));
        finished.insert(current);
        current = preset.category;
    }
}

void TaskTemplatesTest::templateFillsTaskDefinition() {
    TaskTemplate preset{QStringLiteral("Cat"), QStringLiteral("\u2705"), QStringLiteral("Name"),
                        QStringLiteral("Prompt"), false, true};
    const TaskDefinition definition = preset.toDefinition();
    // Эмодзи идет перед названием через пробел, как в задачах пользователя.
    QCOMPARE(definition.name, QStringLiteral("\u2705 Name"));
    QCOMPARE(definition.prompt, QStringLiteral("Prompt"));
    QVERIFY(!definition.insertMode);
    QVERIFY(definition.waitForQuestion);
    QVERIFY(!definition.useCustomModel);
    QVERIFY(definition.showInMenu);

    preset.insertMode = true;
    QVERIFY(!preset.toDefinition().waitForQuestion);

    preset.emoji.clear();
    QCOMPARE(preset.toDefinition().name, QStringLiteral("Name"));
}

void TaskTemplatesTest::fillTabs(Tabs &tabs, bool withMenu) {
    tabs.widget.setTabPosition(QTabWidget::West);
    tabs.widget.addTab(new QWidget, QStringLiteral("Some task"));
    const int addIndex = tabs.widget.addTab(new QWidget, QStringLiteral("+"));
    tabs.widget.taskTabBar()->markAddTab(addIndex);
    if (withMenu) {
        tabs.menu = new QMenu(&tabs.widget);
        tabs.menu->addAction(QStringLiteral("Template"));
        tabs.widget.taskTabBar()->setAddMenu(tabs.menu);
    }
    tabs.widget.resize(400, 300);
    tabs.widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tabs.widget));
}

void TaskTemplatesTest::addTabClickAddsTask() {
    Tabs tabs;
    fillTabs(tabs, true);
    TaskTabBar *bar = tabs.widget.taskTabBar();
    QCOMPARE(bar->addTabIndex(), 1);
    QVERIFY(bar->isAddTab(1));
    QVERIFY(!bar->isAddTab(0));

    QSignalSpy clicked(bar, &QTabBar::tabBarClicked);
    const QRect arrow = bar->addMenuArrowRect();
    const QRect tab = bar->tabRect(1);
    QVERIFY(!arrow.isNull());
    QVERIFY(tab.contains(arrow));
    QTest::mouseClick(bar, Qt::LeftButton, Qt::NoModifier, QPoint(tab.left() + 4, tab.center().y()));
    QCOMPARE(clicked.size(), 1);
    QCOMPARE(clicked.at(0).at(0).toInt(), 1);
    QVERIFY(!tabs.menu->isVisible());
}

void TaskTemplatesTest::addTabArrowOpensMenu() {
    Tabs tabs;
    fillTabs(tabs, true);
    TaskTabBar *bar = tabs.widget.taskTabBar();
    QSignalSpy clicked(bar, &QTabBar::tabBarClicked);
    const int currentBefore = bar->currentIndex();

    QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, bar->addMenuArrowRect().center());
    QTRY_VERIFY(tabs.menu->isVisible());
    QCOMPARE(clicked.size(), 0);
    QCOMPARE(bar->currentIndex(), currentBefore);
    tabs.menu->hide();
}

void TaskTemplatesTest::addTabWithoutMenuHasNoArrow() {
    Tabs tabs;
    fillTabs(tabs, false);
    TaskTabBar *bar = tabs.widget.taskTabBar();
    QVERIFY(bar->addMenuArrowRect().isNull());

    QSignalSpy clicked(bar, &QTabBar::tabBarClicked);
    const QRect tab = bar->tabRect(1);
    QTest::mouseClick(bar, Qt::LeftButton, Qt::NoModifier, QPoint(tab.right() - 3, tab.center().y()));
    QCOMPARE(clicked.size(), 1);
}

QTEST_MAIN(TaskTemplatesTest)
#include "tst_tasktemplates.moc"
