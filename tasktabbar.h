#ifndef TASKTABBAR_H
#define TASKTABBAR_H

#include <QPointer>
#include <QTabBar>
#include <QTabWidget>

#include <functional>

class QMenu;
class QStyleOptionTab;
class QStylePainter;

// Вертикальный список задач: крестик закрытия при наведении и последняя вкладка "+".
// Вкладка "+" устроена как кнопка с меню: клик по ней добавляет задачу (tabBarClicked),
// стрелка справа открывает меню, заданное setAddMenu.
class TaskTabBar : public QTabBar {
public:
    using CloseHandler = std::function<void(int)>;

    explicit TaskTabBar(QWidget *parent = nullptr);

    void setCloseRequestHandler(CloseHandler handler);
    void setAddMenu(QMenu *menu);

    void markAddTab(int index);
    bool isAddTab(int index) const;
    // -1, если вкладки "+" нет.
    int addTabIndex() const;
    // Стрелка меню во вкладке "+"; пустой прямоугольник, если вкладки нет.
    QRect addMenuArrowRect() const;

    QSize tabSizeHint(int index) const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    CloseHandler closeRequestHandler;
    QPointer<QMenu> addMenu;
    int hoverIndex = -1;
    int hoverCloseIndex = -1;
    int pressIndex = -1;
    bool hoverArrow = false;

    bool hasCloseButton(int index) const;
    bool shouldShowClose(int index) const;
    bool isCloseHot(int index) const;
    int menuArrowWidth() const;
    QRect menuArrowRectForTab(int index) const;
    int closeButtonSide(const QStyleOptionTab &opt, const QRect &tabRect) const;
    QRect closeRectForTab(int index, const QStyleOptionTab &opt) const;
    QRect closeHitRectForTab(int index, const QStyleOptionTab &opt) const;
    void drawCloseButton(QStylePainter &painter, const QStyleOptionTab &opt, const QRect &rect, bool hot) const;
    void drawMenuArrow(QStylePainter &painter, const QRect &rect) const;
    void updateHoverState(const QPoint &pos);
};

class TaskTabWidget : public QTabWidget {
public:
    explicit TaskTabWidget(QWidget *parent = nullptr);

    TaskTabBar *taskTabBar() const;
};

#endif // TASKTABBAR_H
