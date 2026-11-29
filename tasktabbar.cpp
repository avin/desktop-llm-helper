#include "tasktabbar.h"

#include "apptheme.h"

#include <QColor>
#include <QFontMetrics>
#include <QIcon>
#include <QMenu>
#include <QMouseEvent>
#include <QPen>
#include <QStyle>
#include <QStyleOptionTab>
#include <QStylePainter>
#include <QVariant>

namespace {
constexpr const char kAddTabMarker[] = "add_tab";
constexpr int kCloseButtonPadding = 6;
constexpr int kCloseHitPadding = 4;
constexpr int kMenuArrowExtraWidth = 8;
// Отступ стрелки от правого края: у вертикальных вкладок Fusion он накрыт рамкой страницы.
constexpr int kMenuArrowRightMargin = 3;
} // namespace

TaskTabBar::TaskTabBar(QWidget *parent)
    : QTabBar(parent) {
    setMouseTracking(true);
}

void TaskTabBar::setCloseRequestHandler(CloseHandler handler) {
    closeRequestHandler = std::move(handler);
}

void TaskTabBar::setAddMenu(QMenu *menu) {
    addMenu = menu;
    updateGeometry();
    update();
}

void TaskTabBar::markAddTab(int index) {
    setTabData(index, QLatin1String(kAddTabMarker));
    updateGeometry();
}

bool TaskTabBar::isAddTab(int index) const {
    if (index < 0 || index >= count())
        return false;
    return tabData(index).toString() == QLatin1String(kAddTabMarker);
}

int TaskTabBar::addTabIndex() const {
    for (int i = 0; i < count(); ++i) {
        if (isAddTab(i))
            return i;
    }
    return -1;
}

QRect TaskTabBar::addMenuArrowRect() const {
    return menuArrowRectForTab(addTabIndex());
}

QSize TaskTabBar::tabSizeHint(int index) const {
    QStyleOptionTab opt;
    initStyleOption(&opt, index);
    QFontMetrics fm = opt.fontMetrics;
    QSize textSize = fm.size(Qt::TextShowMnemonic, opt.text);
    QSize iconSize = opt.icon.isNull() ? QSize(0, 0) : opt.iconSize;

    const int hspace = style()->pixelMetric(QStyle::PM_TabBarTabHSpace, &opt, this);
    const int vspace = style()->pixelMetric(QStyle::PM_TabBarTabVSpace, &opt, this);
    int width = textSize.width() + iconSize.width();
    if (!opt.icon.isNull() && !opt.text.isEmpty())
        width += fm.horizontalAdvance(QLatin1Char(' '));
    if (hasCloseButton(index))
        width += closeButtonSide(opt, tabRect(index)) + kCloseButtonPadding;
    if (isAddTab(index) && addMenu)
        width += menuArrowWidth() + kMenuArrowRightMargin;
    width += hspace;
    int height = qMax(textSize.height(), iconSize.height()) + vspace;
    return QSize(width, height);
}

void TaskTabBar::paintEvent(QPaintEvent *event) {
    Q_UNUSED(event);
    QStylePainter painter(this);
    QStyleOptionTab opt;
    for (int i = 0; i < count(); ++i) {
        initStyleOption(&opt, i);
        painter.drawControl(QStyle::CE_TabBarTabShape, opt);

        QRect textRect = opt.rect;
        int hspace = style()->pixelMetric(QStyle::PM_TabBarTabHSpace, &opt, this) / 2;
        int vspace = style()->pixelMetric(QStyle::PM_TabBarTabVSpace, &opt, this) / 2;
        textRect.adjust(hspace, vspace, -hspace, -vspace);

        QRect closeRect;
        if (hasCloseButton(i)) {
            closeRect = closeRectForTab(i, opt);
            int rightLimit = closeRect.left() - 4;
            if (rightLimit > textRect.left())
                textRect.setRight(rightLimit);
        }

        const QRect arrowRect = menuArrowRectForTab(i);
        if (!arrowRect.isNull()) {
            // "+" центрируется по основной части, без стрелки.
            textRect = opt.rect.adjusted(0, vspace, 0, -vspace);
            textRect.setRight(arrowRect.left() - 1);
            drawMenuArrow(painter, arrowRect);
        }

        if (!opt.icon.isNull()) {
            QSize iconSize = opt.iconSize.isValid() ? opt.iconSize : QSize(16, 16);
            QRect iconRect = textRect;
            iconRect.setWidth(iconSize.width());
            iconRect.setHeight(iconSize.height());
            iconRect.moveTop(textRect.top() + (textRect.height() - iconSize.height()) / 2);
            QIcon::Mode iconMode = (opt.state & QStyle::State_Enabled) ? QIcon::Normal : QIcon::Disabled;
            QIcon::State iconState = (opt.state & QStyle::State_Selected) ? QIcon::On : QIcon::Off;
            painter.drawItemPixmap(iconRect, Qt::AlignLeft | Qt::AlignVCenter,
                                   opt.icon.pixmap(iconSize, iconMode, iconState));
            textRect.setLeft(iconRect.right() + 4);
        }

        Qt::Alignment textAlign = Qt::AlignVCenter | Qt::AlignLeft;
        if (isAddTab(i))
            textAlign = Qt::AlignCenter;
        style()->drawItemText(&painter, textRect, textAlign, opt.palette,
                              opt.state & QStyle::State_Enabled, opt.text, QPalette::WindowText);

        if (shouldShowClose(i))
            drawCloseButton(painter, opt, closeRect, isCloseHot(i));
    }
}

void TaskTabBar::mouseMoveEvent(QMouseEvent *event) {
    updateHoverState(event->pos());
    QTabBar::mouseMoveEvent(event);
}

void TaskTabBar::leaveEvent(QEvent *event) {
    hoverIndex = -1;
    hoverCloseIndex = -1;
    hoverArrow = false;
    pressIndex = -1;
    update();
    QTabBar::leaveEvent(event);
}

void TaskTabBar::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        int index = tabAt(event->pos());
        const QRect arrowRect = menuArrowRectForTab(index);
        if (!arrowRect.isNull() && arrowRect.contains(event->pos())) {
            // Стрелка не выбирает вкладку и не добавляет задачу: только открывает меню.
            event->accept();
            addMenu->popup(mapToGlobal(tabRect(index).bottomLeft()));
            return;
        }
        if (shouldShowClose(index)) {
            QStyleOptionTab opt;
            initStyleOption(&opt, index);
            QRect closeRect = closeHitRectForTab(index, opt);
            if (closeRect.contains(event->pos())) {
                pressIndex = index;
                update();
                event->accept();
                return;
            }
        }
    }
    QTabBar::mousePressEvent(event);
}

void TaskTabBar::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && pressIndex != -1) {
        int index = pressIndex;
        pressIndex = -1;
        QStyleOptionTab opt;
        initStyleOption(&opt, index);
        QRect closeRect = closeHitRectForTab(index, opt);
        bool shouldClose = (tabAt(event->pos()) == index) && closeRect.contains(event->pos());
        updateHoverState(event->pos());
        if (shouldClose && closeRequestHandler) {
            closeRequestHandler(index);
            event->accept();
            return;
        }
    }
    QTabBar::mouseReleaseEvent(event);
}

bool TaskTabBar::hasCloseButton(int index) const {
    return index >= 0 && index < count() && !isAddTab(index);
}

bool TaskTabBar::shouldShowClose(int index) const {
    return hasCloseButton(index) && (index == hoverIndex || index == pressIndex);
}

bool TaskTabBar::isCloseHot(int index) const {
    return hasCloseButton(index) && (index == hoverCloseIndex || index == pressIndex);
}

int TaskTabBar::menuArrowWidth() const {
    return style()->pixelMetric(QStyle::PM_MenuButtonIndicator, nullptr, this) + kMenuArrowExtraWidth;
}

QRect TaskTabBar::menuArrowRectForTab(int index) const {
    if (!addMenu || !isAddTab(index))
        return QRect();
    const QRect rect = tabRect(index);
    const int width = menuArrowWidth();
    return QRect(rect.right() - kMenuArrowRightMargin - width + 1, rect.top(), width, rect.height());
}

int TaskTabBar::closeButtonSide(const QStyleOptionTab &opt, const QRect &tabRect) const {
    int base = qMax(12, opt.fontMetrics.height() - 2);
    int maxSide = qMax(10, tabRect.height() - 6);
    return qMin(base, maxSide);
}

QRect TaskTabBar::closeRectForTab(int index, const QStyleOptionTab &opt) const {
    QRect rect = tabRect(index);
    int side = closeButtonSide(opt, rect);
    int x = rect.right() - kCloseButtonPadding - side;
    int y = rect.center().y() - (side / 2);
    return QRect(x, y, side, side);
}

QRect TaskTabBar::closeHitRectForTab(int index, const QStyleOptionTab &opt) const {
    QRect rect = closeRectForTab(index, opt);
    rect.adjust(-kCloseHitPadding, -kCloseHitPadding, kCloseHitPadding, kCloseHitPadding);
    return rect;
}

void TaskTabBar::drawCloseButton(QStylePainter &painter, const QStyleOptionTab &opt,
                                 const QRect &rect, bool hot) const {
    if (!rect.isValid())
        return;
    qreal inset = qMax(2.0, rect.width() / 4.0);
    QRectF drawRect = QRectF(rect).adjusted(inset, inset, -inset, -inset);
    if (drawRect.width() < 2.0 || drawRect.height() < 2.0)
        return;
    QColor color = hot ? AppTheme::colors(opt.palette).danger : opt.palette.color(QPalette::WindowText);
    if (!hot)
        color.setAlphaF(0.7);
    qreal penWidth = qMax(1.4, drawRect.width() / 6.0);
    QPen pen(color, penWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(pen);
    painter.drawLine(drawRect.topLeft(), drawRect.bottomRight());
    painter.drawLine(drawRect.topRight(), drawRect.bottomLeft());
    painter.restore();
}

void TaskTabBar::drawMenuArrow(QStylePainter &painter, const QRect &rect) const {
    // Как у кнопки Add на вкладке провайдеров: разделитель в 1 пиксель и стрелка вниз,
    // при наведении подсвечивается только часть со стрелкой.
    if (hoverArrow) {
        QColor highlight = palette().color(QPalette::Highlight);
        highlight.setAlpha(40);
        painter.fillRect(rect.adjusted(1, 2, -2, -2), highlight);
    }
    painter.setPen(palette().color(QPalette::Window).darker(140));
    painter.drawLine(rect.left(), rect.top() + 4, rect.left(), rect.bottom() - 4);

    QStyleOption arrow;
    arrow.initFrom(this);
    arrow.rect = rect.adjusted(1, 0, 0, 0);
    painter.drawPrimitive(QStyle::PE_IndicatorArrowDown, arrow);
}

void TaskTabBar::updateHoverState(const QPoint &pos) {
    int newHoverIndex = tabAt(pos);
    int newHoverCloseIndex = -1;
    if (hasCloseButton(newHoverIndex)) {
        QStyleOptionTab opt;
        initStyleOption(&opt, newHoverIndex);
        QRect closeRect = closeHitRectForTab(newHoverIndex, opt);
        if (closeRect.contains(pos))
            newHoverCloseIndex = newHoverIndex;
    }
    const QRect arrowRect = menuArrowRectForTab(newHoverIndex);
    const bool newHoverArrow = !arrowRect.isNull() && arrowRect.contains(pos);
    if (newHoverIndex != hoverIndex || newHoverCloseIndex != hoverCloseIndex || newHoverArrow != hoverArrow) {
        hoverIndex = newHoverIndex;
        hoverCloseIndex = newHoverCloseIndex;
        hoverArrow = newHoverArrow;
        update();
    }
}

TaskTabWidget::TaskTabWidget(QWidget *parent)
    : QTabWidget(parent) {
    setTabBar(new TaskTabBar(this));
}

TaskTabBar *TaskTabWidget::taskTabBar() const {
    return static_cast<TaskTabBar *>(tabBar());
}
