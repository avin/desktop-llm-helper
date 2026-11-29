#include "apptheme.h"

#include <QApplication>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>

#include <memory>

namespace {
ThemeColors lightColors() {
    ThemeColors c;
    c.mutedText = QColor("#57606a");
    c.errorText = QColor("#cf222e");
    c.link = QColor("#0969da");
    c.border = QColor("#d0d7de");
    c.strongBorder = QColor("#8a8a8a");
    c.codeBackground = QColor("#f6f8fa");
    c.subtleBackground = QColor("#f3f4f6");
    c.userMessageBackground = QColor("#e9eef5");
    c.blockquoteBorder = QColor("#9ec5fe");
    c.blockquoteBackground = QColor("#f2f7ff");
    c.syntaxKeyword = QColor("#d73a49");
    c.syntaxString = QColor("#032f62");
    c.syntaxNumber = QColor("#005cc5");
    c.syntaxComment = QColor("#6a737d");
    c.danger = QColor(200, 60, 60);
    c.inactiveText = QColor(170, 170, 170);
    c.tooltipBorder = QColor("#b5b5b5");
    c.buttonText = QColor("#202020");
    c.buttonBackground = QColor("#f5f5f5");
    c.buttonHover = QColor("#ececec");
    c.buttonPressed = QColor("#dfdfdf");
    c.disabledBorder = QColor("#d8d8d8");
    c.menuItemBorder = QColor("#adadad");
    c.menuItemBackground = QColor("#e1e1e1");
    c.menuItemHover = QColor("#e5f1fb");
    c.accent = QColor("#0078d7");
    return c;
}

ThemeColors darkColors() {
    ThemeColors c;
    c.mutedText = QColor("#9da5ae");
    c.errorText = QColor("#ff7b72");
    c.link = QColor("#4cc2ff");
    c.border = QColor("#3d444d");
    c.strongBorder = QColor("#6e7681");
    c.codeBackground = QColor("#2b2d31");
    c.subtleBackground = QColor("#2b2b2b");
    c.userMessageBackground = QColor("#2b3542");
    c.blockquoteBorder = QColor("#2f6fb8");
    c.blockquoteBackground = QColor("#1c2633");
    c.syntaxKeyword = QColor("#ff7b72");
    c.syntaxString = QColor("#a5d6ff");
    c.syntaxNumber = QColor("#79c0ff");
    c.syntaxComment = QColor("#8b949e");
    c.danger = QColor(240, 100, 100);
    c.inactiveText = QColor(110, 110, 110);
    c.tooltipBorder = QColor("#5a5a5a");
    c.buttonText = QColor("#f0f0f0");
    c.buttonBackground = QColor("#2d2d2d");
    c.buttonHover = QColor("#383838");
    c.buttonPressed = QColor("#434343");
    c.disabledBorder = QColor("#3a3a3a");
    c.menuItemBorder = QColor("#555555");
    c.menuItemBackground = QColor("#2d2d2d");
    c.menuItemHover = QColor("#1f3b57");
    c.accent = QColor("#0078d7");
    return c;
}

QPalette lightPalette() {
    std::unique_ptr<QStyle> fusion(QStyleFactory::create(QStringLiteral("Fusion")));
    QPalette p = fusion ? fusion->standardPalette() : QPalette();
    p.setColor(QPalette::Window, QColor(240, 240, 240));
    p.setColor(QPalette::WindowText, QColor(0, 0, 0));
    p.setColor(QPalette::Base, QColor(255, 255, 255));
    p.setColor(QPalette::AlternateBase, QColor(245, 245, 245));
    p.setColor(QPalette::ToolTipBase, QColor(255, 255, 225));
    p.setColor(QPalette::ToolTipText, QColor(0, 0, 0));
    p.setColor(QPalette::Text, QColor(0, 0, 0));
    p.setColor(QPalette::Button, QColor(240, 240, 240));
    p.setColor(QPalette::ButtonText, QColor(0, 0, 0));
    p.setColor(QPalette::BrightText, QColor(255, 0, 0));
    p.setColor(QPalette::Highlight, QColor(0, 120, 215));
    p.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
    return p;
}

QPalette darkPalette() {
    const QColor text(240, 240, 240);
    const QColor disabledText(122, 122, 122);
    QPalette p(QColor(45, 45, 45), QColor(32, 32, 32));
    p.setColor(QPalette::Window, QColor(32, 32, 32));
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, QColor(28, 28, 28));
    p.setColor(QPalette::AlternateBase, QColor(42, 42, 42));
    p.setColor(QPalette::ToolTipBase, QColor(43, 43, 43));
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, QColor(138, 138, 138));
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, QColor(45, 45, 45));
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, QColor(255, 107, 107));
    p.setColor(QPalette::Light, QColor(70, 70, 70));
    p.setColor(QPalette::Midlight, QColor(58, 58, 58));
    p.setColor(QPalette::Mid, QColor(90, 90, 90));
    p.setColor(QPalette::Dark, QColor(20, 20, 20));
    p.setColor(QPalette::Shadow, QColor(0, 0, 0));
    p.setColor(QPalette::Highlight, QColor(0, 120, 215));
    p.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
    p.setColor(QPalette::Link, QColor(76, 194, 255));
    p.setColor(QPalette::LinkVisited, QColor(195, 166, 255));
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Base, QColor(32, 32, 32));
    p.setColor(QPalette::Disabled, QPalette::Button, QColor(38, 38, 38));
    p.setColor(QPalette::Disabled, QPalette::PlaceholderText, QColor(90, 90, 90));
    p.setColor(QPalette::Disabled, QPalette::Highlight, QColor(70, 70, 70));
    return p;
}

void applyScheme(QApplication &app) {
    const bool dark = app.styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    const QPalette palette = AppTheme::palette(dark);
    app.setPalette(palette);
    app.setStyleSheet(AppTheme::applicationStyleSheet(palette));
}
} // namespace

namespace AppTheme {
bool isDark(const QPalette &palette) {
    return palette.color(QPalette::Window).lightness() < 128;
}

const ThemeColors &colors(const QPalette &palette) {
    static const ThemeColors light = lightColors();
    static const ThemeColors dark = darkColors();
    return isDark(palette) ? dark : light;
}

QPalette palette(bool dark) {
    return dark ? darkPalette() : lightPalette();
}

QString applicationStyleSheet(const QPalette &palette) {
    const ThemeColors &c = colors(palette);
    return QStringLiteral(
               "QToolTip { color: %1; background-color: %2; border: 1px solid %3; }"
               "QMenu::item:selected { background-color: %4; color: #ffffff; }")
        .arg(palette.color(QPalette::ToolTipText).name(), palette.color(QPalette::ToolTipBase).name(),
             c.tooltipBorder.name(), c.accent.name());
}

void apply(QApplication &app) {
    if (QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion")))
        app.setStyle(fusion);
    applyScheme(app);
    QObject::connect(app.styleHints(), &QStyleHints::colorSchemeChanged, &app,
                     [&app]() { applyScheme(app); });
}
} // namespace AppTheme
