#ifndef APPTHEME_H
#define APPTHEME_H

#include <QColor>
#include <QPalette>
#include <QString>

class QApplication;

// Цвета, которых нет в QPalette. Светлый и темный наборы выбираются по палитре виджета.
struct ThemeColors {
    QColor mutedText;
    QColor errorText;
    QColor link;
    QColor border;
    QColor strongBorder;
    QColor codeBackground;
    QColor subtleBackground;
    QColor userMessageBackground;
    QColor blockquoteBorder;
    QColor blockquoteBackground;
    QColor syntaxKeyword;
    QColor syntaxString;
    QColor syntaxNumber;
    QColor syntaxComment;
    QColor danger;
    QColor inactiveText;
    QColor tooltipBorder;
    QColor buttonText;
    QColor buttonBackground;
    QColor buttonHover;
    QColor buttonPressed;
    QColor disabledBorder;
    QColor menuItemBorder;
    QColor menuItemBackground;
    QColor menuItemHover;
    QColor accent;
};

namespace AppTheme {
// Темная ли палитра: решает по фону окна, поэтому работает и с палитрой, заданной в тестах.
bool isDark(const QPalette &palette);
const ThemeColors &colors(const QPalette &palette);
QPalette palette(bool dark);
QString applicationStyleSheet(const QPalette &palette);
// Стиль Fusion, палитра и таблица стилей по теме Windows; следит за ее переключением.
void apply(QApplication &app);
} // namespace AppTheme

#endif // APPTHEME_H
