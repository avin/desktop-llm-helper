#ifndef SCREENUTILS_H
#define SCREENUTILS_H

#include <QCursor>
#include <QGuiApplication>
#include <QRect>
#include <QScreen>
#include <QWidget>

// Сдвигает окно к курсору так, чтобы оно целиком оставалось в доступной области экрана.
inline QPoint clampToScreen(const QPoint &pos, const QSize &size, const QRect &available) {
    const int maxX = available.x() + available.width() - size.width();
    const int maxY = available.y() + available.height() - size.height();
    return QPoint(qMax(available.x(), qMin(pos.x(), maxX)),
                  qMax(available.y(), qMin(pos.y(), maxY)));
}

inline void moveNearCursor(QWidget *widget) {
    const QPoint cursorPos = QCursor::pos();
    QScreen *screen = QGuiApplication::screenAt(cursorPos);
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    // frameGeometry учитывает заголовок окна, иначе он может уйти за край экрана.
    const QSize frameSize = widget->frameGeometry().size().expandedTo(widget->size());
    widget->move(clampToScreen(cursorPos, frameSize, screen->availableGeometry()));
}

// Возвращает уже показанное окно (с учетом заголовка и рамки) в доступную область экрана.
inline void keepOnScreen(QWidget *widget) {
    const QRect frame = widget->frameGeometry();
    QScreen *screen = QGuiApplication::screenAt(frame.center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    const QPoint target = clampToScreen(frame.topLeft(), frame.size(), screen->availableGeometry());
    if (target != frame.topLeft())
        widget->move(widget->pos() + (target - frame.topLeft()));
}

#endif // SCREENUTILS_H
