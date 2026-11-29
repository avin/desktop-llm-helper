#include "providerswidget.h"

#include "providertemplates.h"

#include <QCursor>
#include <QEvent>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QStyleOptionButton>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
// Кнопка с меню, нарисованная как одна обычная кнопка: общая рамка и скругления только
// по краям, между основной частью и стрелкой разделитель в 1 пиксель. Стиль Fusion
// рисует части такой кнопки отдельными кнопками, и стандартного способа объединить их нет.
class JoinedMenuButton : public QToolButton {
public:
    using QToolButton::QToolButton;

    QSize sizeHint() const override {
        // Высота как у обычной кнопки рядом.
        QStyleOptionButton button;
        button.initFrom(this);
        button.text = text();
        const QSize textSize = fontMetrics().size(Qt::TextShowMnemonic, text());
        const QSize push = style()->sizeFromContents(QStyle::CT_PushButton, &button, textSize, this);
        return QSize(QToolButton::sizeHint().width(), push.height());
    }

protected:
    bool event(QEvent *event) override {
        // Подсветка зависит от того, над какой частью мышь: перерисовка при каждом движении.
        switch (event->type()) {
        case QEvent::HoverEnter:
        case QEvent::HoverMove:
        case QEvent::HoverLeave:
            update();
            break;
        default:
            break;
        }
        return QToolButton::event(event);
    }

    void paintEvent(QPaintEvent *) override {
        QStylePainter painter(this);
        QStyleOptionToolButton tool;
        initStyleOption(&tool);
        const QRect menuRect = style()->subControlRect(QStyle::CC_ToolButton, &tool,
                                                       QStyle::SC_ToolButtonMenu, this);
        QRect mainRect = rect();
        mainRect.setRight(menuRect.left() - 1);

        QStyleOptionButton bevel;
        bevel.initFrom(this);
        bevel.rect = rect();
        bevel.state &= ~(QStyle::State_MouseOver | QStyle::State_Sunken);
        bevel.state |= QStyle::State_Raised;
        painter.drawControl(QStyle::CE_PushButtonBevel, bevel);

        // Наведение и нажатие подсвечивают только свою часть: рамка рисуется на всю кнопку,
        // а затем обрезается по части, поэтому скругления остаются только по краям.
        const bool menuDown = (tool.state & QStyle::State_Sunken) && !isDown();
        QRect active;
        if (isDown() || menuDown)
            active = isDown() ? mainRect : menuRect;
        else if (underMouse() && isEnabled())
            active = menuRect.contains(mapFromGlobal(QCursor::pos())) ? menuRect : mainRect;
        if (!active.isNull()) {
            QStyleOptionButton highlight = bevel;
            highlight.state |= QStyle::State_MouseOver;
            if (isDown() || menuDown) {
                highlight.state &= ~QStyle::State_Raised;
                highlight.state |= QStyle::State_Sunken;
            }
            painter.save();
            painter.setClipRect(active);
            painter.drawControl(QStyle::CE_PushButtonBevel, highlight);
            painter.restore();
        }

        // Цвет рамки кнопок в Fusion.
        painter.setPen(palette().color(QPalette::Window).darker(140));
        painter.drawLine(menuRect.left(), rect().top() + 1, menuRect.left(), rect().bottom() - 1);

        QStyleOption arrow;
        arrow.initFrom(this);
        arrow.rect = menuRect.adjusted(1, 0, 0, 0);
        painter.drawPrimitive(QStyle::PE_IndicatorArrowDown, arrow);

        painter.drawItemText(mainRect, Qt::AlignCenter | Qt::TextShowMnemonic, palette(), isEnabled(), text(),
                             QPalette::ButtonText);
    }
};
} // namespace

ProvidersWidget::ProvidersWidget(QWidget *parent)
    : QWidget(parent)
    , listWidget(new QListWidget(this))
    , addButton(new JoinedMenuButton(this))
    , removeButton(new QPushButton(tr("Remove"), this))
    , nameEdit(new QLineEdit(this))
    , endpointEdit(new QLineEdit(this))
    , keyEdit(new QLineEdit(this))
    , proxyEdit(new QLineEdit(this))
    , testButton(new QPushButton(tr("Test Connection"), this)) {
    listWidget->setMaximumWidth(200);
    keyEdit->setEchoMode(QLineEdit::Password);
    endpointEdit->setPlaceholderText(tr("e.g. https://api.openai.com/v1"));
    proxyEdit->setPlaceholderText(tr("e.g. host:8080 or socks5://user:pass@host:1080"));
    testButton->setToolTip(tr("Load the model list to check the API base URL, key and proxy"));
    testButton->setMinimumWidth(qMax(testButton->sizeHint().width(),
                                     testButton->fontMetrics().horizontalAdvance(tr("Testing...")) + 24));

    // Клик по Add добавляет пустого провайдера, стрелка открывает шаблоны популярных провайдеров.
    addButton->setText(tr("Add"));
    addButton->setToolTip(tr("Add a provider. Use the arrow to start from a preset."));
    addButton->setPopupMode(QToolButton::MenuButtonPopup);
    addButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    removeButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *templatesMenu = new QMenu(addButton);
    bool localSection = false;
    for (const ProviderTemplate &preset : providerTemplates()) {
        if (preset.local && !localSection) {
            templatesMenu->addSeparator();
            localSection = true;
        }
        templatesMenu->addAction(preset.name, this, [this, preset]() {
            ProviderDefinition provider;
            provider.name = preset.name;
            provider.type = preset.type;
            provider.apiEndpoint = preset.apiEndpoint;
            addProvider(provider);
            // Локальному серверу ключ не нужен: остается проверить подключение.
            QWidget *next = preset.local ? static_cast<QWidget *>(testButton) : keyEdit;
            next->setFocus();
        });
    }
    addButton->setMenu(templatesMenu);

    auto *listButtons = new QHBoxLayout;
    listButtons->addWidget(addButton);
    listButtons->addWidget(removeButton);
    auto *left = new QVBoxLayout;
    left->addWidget(listWidget);
    left->addLayout(listButtons);

    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->addRow(tr("Name"), nameEdit);
    form->addRow(tr("API Base URL"), endpointEdit);
    form->addRow(tr("API Key"), keyEdit);
    form->addRow(tr("Proxy"), proxyEdit);
    auto *testRow = new QHBoxLayout;
    testRow->addWidget(testButton);
    testRow->addStretch(1);
    form->addRow(QString(), testRow);

    auto *layout = new QHBoxLayout(this);
    layout->addLayout(left);
    layout->addLayout(form, 1);

    connect(listWidget, &QListWidget::currentRowChanged, this, &ProvidersWidget::showCurrent);
    connect(addButton, &QToolButton::clicked, this, [this]() {
        addProvider(ProviderDefinition());
        nameEdit->setFocus();
        nameEdit->selectAll();
    });
    connect(removeButton, &QPushButton::clicked, this, [this]() {
        const int row = currentRow();
        if (row >= 0)
            emit removeRequested(items.at(row).id);
    });
    connect(nameEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        editCurrent([&](ProviderDefinition &provider) { provider.name = text.trimmed(); });
        if (const int row = currentRow(); row >= 0 && !updating)
            listWidget->item(row)->setText(items.at(row).name);
    });
    connect(nameEdit, &QLineEdit::editingFinished, this, &ProvidersWidget::finishNameEdit);
    connect(endpointEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        // Сначала сбрасываются параметры моделей: следующее за правкой сохранение их учтет.
        if (const int row = currentRow(); row >= 0 && !updating)
            emit endpointChanged(items.at(row).id);
        editCurrent([&](ProviderDefinition &provider) { provider.apiEndpoint = text; });
    });
    connect(keyEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        editCurrent([&](ProviderDefinition &provider) { provider.apiKey = text; });
    });
    connect(proxyEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        editCurrent([&](ProviderDefinition &provider) { provider.proxy = text; });
    });
    connect(testButton, &QPushButton::clicked, this, [this]() {
        const int row = currentRow();
        if (row >= 0)
            emit testRequested(items.at(row));
    });

    showCurrent();
}

void ProvidersWidget::setProviders(const QList<ProviderDefinition> &providers) {
    const QString selectedId = currentRow() >= 0 ? items.at(currentRow()).id : QString();
    items = providers;
    updating = true;
    listWidget->clear();
    int selectRow = items.isEmpty() ? -1 : 0;
    for (int i = 0; i < items.size(); ++i) {
        listWidget->addItem(items.at(i).name);
        if (items.at(i).id == selectedId)
            selectRow = i;
    }
    listWidget->setCurrentRow(selectRow);
    updating = false;
    showCurrent();
}

void ProvidersWidget::removeProvider(const QString &id) {
    for (int i = 0; i < items.size(); ++i) {
        if (items.at(i).id != id)
            continue;
        items.removeAt(i);
        updating = true;
        delete listWidget->takeItem(i);
        listWidget->setCurrentRow(qMin(i, items.size() - 1));
        updating = false;
        showCurrent();
        emit providersChanged();
        return;
    }
}

void ProvidersWidget::setTesting(bool isTesting) {
    testing = isTesting;
    testButton->setEnabled(!testing && currentRow() >= 0);
    testButton->setText(testing ? tr("Testing...") : tr("Test Connection"));
}

int ProvidersWidget::currentRow() const {
    const int row = listWidget->currentRow();
    return row >= 0 && row < items.size() ? row : -1;
}

void ProvidersWidget::showCurrent() {
    if (updating)
        return;
    const int row = currentRow();
    const ProviderDefinition provider = row >= 0 ? items.at(row) : ProviderDefinition();
    updating = true;
    nameEdit->setText(provider.name);
    endpointEdit->setText(provider.apiEndpoint);
    // Длинный адрес показывается с начала, а не с хвоста.
    endpointEdit->setCursorPosition(0);
    keyEdit->setText(provider.apiKey);
    proxyEdit->setText(provider.proxy);
    updating = false;

    const bool hasCurrent = row >= 0;
    for (QWidget *widget : {static_cast<QWidget *>(nameEdit), static_cast<QWidget *>(endpointEdit),
                            static_cast<QWidget *>(keyEdit), static_cast<QWidget *>(proxyEdit),
                            static_cast<QWidget *>(removeButton)}) {
        widget->setEnabled(hasCurrent);
    }
    testButton->setEnabled(hasCurrent && !testing);
}

void ProvidersWidget::editCurrent(const std::function<void(ProviderDefinition &)> &edit) {
    const int row = currentRow();
    if (updating || row < 0)
        return;
    edit(items[row]);
    emit providersChanged();
}

void ProvidersWidget::addProvider(ProviderDefinition provider) {
    provider.id = ConfigStore::newProviderId();
    provider.name = uniqueName(provider.name.isEmpty() ? tr("New Provider") : provider.name, -1);
    items.append(provider);
    updating = true;
    listWidget->addItem(provider.name);
    listWidget->setCurrentRow(items.size() - 1);
    updating = false;
    showCurrent();
    emit providersChanged();
}

void ProvidersWidget::finishNameEdit() {
    const int row = currentRow();
    if (row < 0)
        return;
    // Пустое или повторяющееся имя нельзя различить в списках выбора провайдера.
    const QString name = uniqueName(items.at(row).name, row);
    if (name == items.at(row).name)
        return;
    nameEdit->setText(name);
}

QString ProvidersWidget::uniqueName(const QString &base, int exceptRow) const {
    const QString trimmed = base.trimmed().isEmpty() ? tr("Provider") : base.trimmed();
    auto taken = [&](const QString &candidate) {
        for (int i = 0; i < items.size(); ++i) {
            if (i != exceptRow && items.at(i).name.compare(candidate, Qt::CaseInsensitive) == 0)
                return true;
        }
        return false;
    };
    QString name = trimmed;
    for (int n = 2; taken(name); ++n)
        name = QStringLiteral("%1 %2").arg(trimmed).arg(n);
    return name;
}
