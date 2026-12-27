
#include "TabBarStrip.h"

#include <QHBoxLayout>
#include <QPushButton>
#include <QLabel>
#include <QMouseEvent>
#include <QEvent>
#include <QStyle>

TabBarStrip::TabBarStrip(QWidget* parent)
    : QWidget(parent)
{
    setObjectName("TabBarStrip");

    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(6);

    itemLayout_ = new QHBoxLayout;
    itemLayout_->setContentsMargins(0, 0, 0, 0);
    itemLayout_->setSpacing(4);

    outer->addLayout(itemLayout_, 1);

    newTabButton_ = new QPushButton(QStringLiteral("+"));
    newTabButton_->setObjectName("NewTabButton");
    newTabButton_->setFixedSize(30, 28);
    newTabButton_->setToolTip(QStringLiteral("新建标签页（Ctrl+T）"));
    newTabButton_->setCursor(Qt::PointingHandCursor);

    outer->addWidget(newTabButton_, 0, Qt::AlignVCenter);

    // 不用 connect + 信号：QPushButton 的 clicked 是 Qt 自带信号，
    // 这里可以直接用，不需要 Q_OBJECT。
    QObject::connect(
        newTabButton_, &QPushButton::clicked,
        this, [this]()
        {
            if (newTabRequestedCallback_)
            {
                newTabRequestedCallback_();
            }
        });

    applyStyle();
}

void TabBarStrip::setCurrentIndexChangedCallback(IndexCallback callback)
{
    currentIndexChangedCallback_ = std::move(callback);
}

void TabBarStrip::setCloseRequestedCallback(IndexCallback callback)
{
    closeRequestedCallback_ = std::move(callback);
}

void TabBarStrip::setNewTabRequestedCallback(std::function<void()> callback)
{
    newTabRequestedCallback_ = std::move(callback);
}

void TabBarStrip::clearItems()
{
    for (QWidget* widget : itemWidgets_)
    {
        if (widget)
        {
            widget->setParent(nullptr);
            widget->deleteLater();
        }
    }

    itemWidgets_.clear();
    titleButtons_.clear();
    closeButtons_.clear();
}

void TabBarStrip::rebuild(const QStringList& titles, int currentIndex)
{
    clearItems();

    currentIndex_ = currentIndex;

    for (int i = 0; i < titles.size(); ++i)
    {
        const QString title = titles[i].isEmpty()
            ? QStringLiteral("新标签页")
            : titles[i];

        QWidget* item = new QWidget;
        item->setObjectName("TabItem");
        item->setFixedHeight(28);

        auto* layout = new QHBoxLayout(item);
        layout->setContentsMargins(2, 0, 4, 0);
        layout->setSpacing(2);

        // 标题按钮：撑满剩余空间，点击切换标签。
        auto* titleButton = new QPushButton(title);
        titleButton->setObjectName("TabTitleButton");
        titleButton->setFlat(true);
        titleButton->setCursor(Qt::PointingHandCursor);
        titleButton->setToolTip(title);
        titleButton->setProperty("tabIndex", i);
        titleButton->setMaximumWidth(200);

        // 限制标题显示长度，避免标签栏被一个长标题撑爆。
        QString display = title;
        if (display.length() > 22)
        {
            display = display.left(21) + QStringLiteral("…");
        }
        titleButton->setText(display);

        auto* closeButton = new QPushButton(QStringLiteral("×"));
        closeButton->setObjectName("TabCloseButton");
        closeButton->setFlat(true);
        closeButton->setFixedSize(18, 18);
        closeButton->setCursor(Qt::PointingHandCursor);
        closeButton->setToolTip(QStringLiteral("关闭标签页（Ctrl+W）"));
        closeButton->setProperty("tabIndex", i);

        layout->addWidget(titleButton, 1);
        layout->addWidget(closeButton, 0);

        itemLayout_->addWidget(item);

        // 标题点击 -> 切换
        QObject::connect(
            titleButton, &QPushButton::clicked,
            this, [this, i]()
            {
                setCurrentIndex(i);
                if (currentIndexChangedCallback_)
                {
                    currentIndexChangedCallback_(i);
                }
            });

        // 关闭点击 -> 请求关闭
        QObject::connect(
            closeButton, &QPushButton::clicked,
            this, [this, i]()
            {
                if (closeRequestedCallback_)
                {
                    closeRequestedCallback_(i);
                }
            });

        // 中键点击标签也能关闭
        closeButton->installEventFilter(this);
        item->installEventFilter(this);
        titleButton->installEventFilter(this);

        itemWidgets_.append(item);
        titleButtons_.append(titleButton);
        closeButtons_.append(closeButton);
    }

    // 标签数量变化后重新套用选中样式
    applyStyle();
    setCurrentIndex(currentIndex_);
}

void TabBarStrip::updateTitles(const QStringList& titles)
{
    if (titles.size() != titleButtons_.size())
    {
        // 数量对不上就走全量重建，保证一致性。
        rebuild(titles, currentIndex_);
        return;
    }

    for (int i = 0; i < titles.size(); ++i)
    {
        const QString title = titles[i].isEmpty()
            ? QStringLiteral("新标签页")
            : titles[i];

        QString display = title;
        if (display.length() > 22)
        {
            display = display.left(21) + QStringLiteral("…");
        }

        if (titleButtons_[i])
        {
            titleButtons_[i]->setText(display);
            titleButtons_[i]->setToolTip(title);
        }

        // 顺手刷新选中态（当前页可能在导航过程中变了）
        if (itemWidgets_[i])
        {
            itemWidgets_[i]->setProperty("selected", i == currentIndex_);
            itemWidgets_[i]->style()->unpolish(itemWidgets_[i]);
            itemWidgets_[i]->style()->polish(itemWidgets_[i]);
        }
    }
}

void TabBarStrip::setCurrentIndex(int index)
{
    if (index < 0 || index >= itemWidgets_.size())
    {
        return;
    }

    currentIndex_ = index;

    for (int i = 0; i < itemWidgets_.size(); ++i)
    {
        if (!itemWidgets_[i])
        {
            continue;
        }

        itemWidgets_[i]->setProperty("selected", i == index);
        itemWidgets_[i]->style()->unpolish(itemWidgets_[i]);
        itemWidgets_[i]->style()->polish(itemWidgets_[i]);
    }
}

bool TabBarStrip::eventFilter(QObject* watched, QEvent* event)
{
    // 中键关闭标签
    if (event->type() == QEvent::MouseButtonRelease)
    {
        auto* mouseEvent = static_cast<QMouseEvent*>(event);

        if (mouseEvent->button() == Qt::MiddleButton)
        {
            const QVariant indexProperty = watched->property("tabIndex");

            if (indexProperty.isValid())
            {
                const int index = indexProperty.toInt();

                if (closeRequestedCallback_)
                {
                    closeRequestedCallback_(index);
                }

                return true;
            }
        }
    }

    return QWidget::eventFilter(watched, event);
}

void TabBarStrip::setDarkTheme(bool dark)
{
    if (darkTheme_ == dark)
    {
        return;
    }

    darkTheme_ = dark;
    applyStyle();
}

void TabBarStrip::applyStyle()
{
    // 标签的选中态由 dynamic property "selected" 驱动，
    // 因为这里没有 Q_OBJECT，无法用纯 QSS 表达 "is current"。
    const QString dark = QStringLiteral(
        "QWidget#TabBarStrip { background: transparent; }"

        "QWidget[selected=\"true\"] {"
        "  background: #2a2f3a;"
        "  border-radius: 6px;"
        "}"

        "QWidget[selected=\"false\"] {"
        "  background: #20232b;"
        "  border-radius: 6px;"
        "}"

        "QPushButton#TabTitleButton {"
        "  background: transparent;"
        "  border: none;"
        "  color: #c9cdd6;"
        "  text-align: left;"
        "  padding: 0 6px;"
        "  font-size: 12px;"
        "}"

        "QPushButton#TabTitleButton:hover { color: #ffffff; }"

        "QPushButton#TabCloseButton {"
        "  background: transparent;"
        "  border: none;"
        "  color: #7d838f;"
        "  font-size: 14px;"
        "  padding: 0;"
        "}"

        "QPushButton#TabCloseButton:hover {"
        "  color: #ffffff;"
        "  background: #3a4150;"
        "  border-radius: 9px;"
        "}"

        "QPushButton#NewTabButton {"
        "  background: #20232b;"
        "  border: none;"
        "  border-radius: 6px;"
        "  color: #9aa0ac;"
        "  font-size: 16px;"
        "}"

        "QPushButton#NewTabButton:hover {"
        "  background: #2a2f3a;"
        "  color: #ffffff;"
        "}");

    const QString light = QStringLiteral(
        "QWidget#TabBarStrip { background: transparent; }"

        "QWidget[selected=\"true\"] {"
        "  background: #dfe3ea;"
        "  border-radius: 6px;"
        "}"

        "QWidget[selected=\"false\"] {"
        "  background: #eceef2;"
        "  border-radius: 6px;"
        "}"

        "QPushButton#TabTitleButton {"
        "  background: transparent;"
        "  border: none;"
        "  color: #3a3f4a;"
        "  text-align: left;"
        "  padding: 0 6px;"
        "  font-size: 12px;"
        "}"

        "QPushButton#TabTitleButton:hover { color: #10131a; }"

        "QPushButton#TabCloseButton {"
        "  background: transparent;"
        "  border: none;"
        "  color: #8b919c;"
        "  font-size: 14px;"
        "  padding: 0;"
        "}"

        "QPushButton#TabCloseButton:hover {"
        "  color: #10131a;"
        "  background: #c8ccd4;"
        "  border-radius: 9px;"
        "}"

        "QPushButton#NewTabButton {"
        "  background: #eceef2;"
        "  border: none;"
        "  border-radius: 6px;"
        "  color: #6b7280;"
        "  font-size: 16px;"
        "}"

        "QPushButton#NewTabButton:hover {"
        "  background: #dfe3ea;"
        "  color: #10131a;"
        "}");

    setStyleSheet(darkTheme_ ? dark : light);

    // 逐个刷新选中态（setStyleSheet 会重置 dynamic property 的效果）
    for (int i = 0; i < itemWidgets_.size(); ++i)
    {
        if (!itemWidgets_[i])
        {
            continue;
        }

        itemWidgets_[i]->setProperty("selected", i == currentIndex_);
        itemWidgets_[i]->style()->unpolish(itemWidgets_[i]);
        itemWidgets_[i]->style()->polish(itemWidgets_[i]);
    }
}
