
#include "HistoryPage.h"

#include "../Storage/HistoryStore.h"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QShowEvent>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace
{
    QString formatVisitTime(const QDateTime& time)
    {
        if (!time.isValid())
        {
            return QStringLiteral("—");
        }

        const QDate today = QDate::currentDate();
        const QDate date = time.date();

        if (date == today)
        {
            return QStringLiteral("今天 %1").arg(time.toString(QStringLiteral("HH:mm")));
        }

        if (date == today.addDays(-1))
        {
            return QStringLiteral("昨天 %1").arg(time.toString(QStringLiteral("HH:mm")));
        }

        if (date.year() == today.year())
        {
            return time.toString(QStringLiteral("MM-dd HH:mm"));
        }

        return time.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    }
}

HistoryPage::HistoryPage(QWidget* parent)
    : QWidget(parent)
{
    buildUi();
    applyStyle();
    refresh();
}

HistoryPage::~HistoryPage() = default;

void HistoryPage::buildUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    // ---- 顶部说明 ----
    m_title = new QLabel(QStringLiteral("历史记录"));
    m_title->setObjectName(QStringLiteral("PageTitle"));

    m_subtitle = new QLabel(
        QStringLiteral("这里记录你用 MediaHub 访问过的网站和视频。点「打开」可以重新访问。"));
    m_subtitle->setObjectName(QStringLiteral("Muted"));
    m_subtitle->setWordWrap(true);

    root->addWidget(m_title);
    root->addWidget(m_subtitle);

    // ---- 工具条 ----
    auto* toolbar = new QHBoxLayout;
    toolbar->setSpacing(8);

    m_searchEdit = new QLineEdit;
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索标题或网址..."));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumHeight(34);

    m_openButton = new QPushButton(QStringLiteral("打开"));
    m_deleteButton = new QPushButton(QStringLiteral("删除所选"));
    m_clearButton = new QPushButton(QStringLiteral("清空全部"));

    m_openButton->setMinimumHeight(34);
    m_deleteButton->setMinimumHeight(34);
    m_clearButton->setMinimumHeight(34);

    toolbar->addWidget(m_searchEdit, 1);
    toolbar->addWidget(m_openButton);
    toolbar->addWidget(m_deleteButton);
    toolbar->addWidget(m_clearButton);

    root->addLayout(toolbar);

    // ---- 表格 / 空状态 ----
    m_stack = new QStackedWidget;

    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels(
        QStringList{QStringLiteral("标题"),
                    QStringLiteral("网址"),
                    QStringLiteral("访问次数"),
                    QStringLiteral("最近访问")});
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setShowGrid(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->setWordWrap(false);

    m_emptyLabel = new QLabel(
        QStringLiteral("还没有浏览记录。\n\n"
                       "在首页打开任意网站后，这里会自动记录。\n"
                       "记录保存在本地，不会上传到任何服务器。"));
    m_emptyLabel->setObjectName(QStringLiteral("Muted"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);

    m_stack->addWidget(m_table);
    m_stack->addWidget(m_emptyLabel);

    root->addWidget(m_stack, 1);

    // ---- 底部统计 ----
    m_countLabel = new QLabel;
    m_countLabel->setObjectName(QStringLiteral("Muted"));

    root->addWidget(m_countLabel);

    // ---- 交互 ----
    QObject::connect(m_searchEdit, &QLineEdit::textChanged,
        this, [this](const QString&)
        {
            rebuildTable();
        });

    QObject::connect(m_table, &QTableWidget::itemSelectionChanged,
        this, [this]()
        {
            updateActionButtons();
        });

    QObject::connect(m_table, &QTableWidget::cellDoubleClicked,
        this, [this](int row, int)
        {
            m_table->selectRow(row);
            openSelected();
        });

    QObject::connect(m_openButton, &QPushButton::clicked,
        this, [this]()
        {
            openSelected();
        });

    QObject::connect(m_deleteButton, &QPushButton::clicked,
        this, [this]()
        {
            deleteSelected();
        });

    QObject::connect(m_clearButton, &QPushButton::clicked,
        this, [this]()
        {
            clearAll();
        });
}

void HistoryPage::refresh()
{
    rebuildTable();
}

void HistoryPage::rebuildTable()
{
    const QString keyword = m_searchEdit ? m_searchEdit->text() : QString();
    const QList<HistoryStore::Entry> entries =
        HistoryStore::instance().search(keyword);

    m_shownUrls.clear();

    m_table->setRowCount(0);
    m_table->setRowCount(entries.size());

    for (int row = 0; row < entries.size(); ++row)
    {
        const HistoryStore::Entry& entry = entries[row];

        m_shownUrls.append(entry.url);

        auto* titleItem = new QTableWidgetItem(
            entry.title.trimmed().isEmpty() ? entry.url : entry.title);
        titleItem->setToolTip(entry.title);

        auto* urlItem = new QTableWidgetItem(entry.url);
        urlItem->setToolTip(entry.url);

        auto* countItem = new QTableWidgetItem(QString::number(entry.visitCount));
        countItem->setTextAlignment(Qt::AlignCenter);

        auto* timeItem = new QTableWidgetItem(formatVisitTime(entry.lastVisit));
        timeItem->setTextAlignment(Qt::AlignCenter);

        m_table->setItem(row, 0, titleItem);
        m_table->setItem(row, 1, urlItem);
        m_table->setItem(row, 2, countItem);
        m_table->setItem(row, 3, timeItem);
    }

    m_table->setColumnWidth(0, 260);
    m_table->setColumnWidth(1, 320);

    const bool hasAny = !entries.isEmpty();

    m_stack->setCurrentWidget(hasAny
        ? static_cast<QWidget*>(m_table)
        : static_cast<QWidget*>(m_emptyLabel));

    const int total = HistoryStore::instance().count();

    if (m_countLabel)
    {
        if (keyword.trimmed().isEmpty())
        {
            m_countLabel->setText(QStringLiteral("共 %1 条记录 · 保存在本地").arg(total));
        }
        else
        {
            m_countLabel->setText(
                QStringLiteral("匹配 %1 条 / 共 %2 条记录").arg(entries.size()).arg(total));
        }
    }

    m_clearButton->setEnabled(total > 0);

    updateActionButtons();
}

int HistoryPage::selectedRow() const
{
    if (!m_table)
    {
        return -1;
    }

    const QList<QTableWidgetSelectionRange> ranges = m_table->selectedRanges();

    if (ranges.isEmpty())
    {
        return -1;
    }

    return ranges.first().topRow();
}

QString HistoryPage::rowUrl(int row) const
{
    if (row < 0 || row >= m_shownUrls.size())
    {
        return QString();
    }

    return m_shownUrls.at(row);
}

void HistoryPage::updateActionButtons()
{
    const int row = selectedRow();
    const bool hasSelection = (row >= 0 && row < m_shownUrls.size());

    if (m_openButton)
    {
        m_openButton->setEnabled(hasSelection);
    }

    if (m_deleteButton)
    {
        m_deleteButton->setEnabled(hasSelection);
    }
}

void HistoryPage::openSelected()
{
    const int row = selectedRow();

    if (row < 0)
    {
        return;
    }

    const QString url = rowUrl(row);

    if (!url.isEmpty() && onOpenUrl)
    {
        onOpenUrl(url);
    }
}

void HistoryPage::deleteSelected()
{
    const int row = selectedRow();

    if (row < 0)
    {
        return;
    }

    const QString url = rowUrl(row);

    if (url.isEmpty())
    {
        return;
    }

    HistoryStore::instance().removeEntry(url);
    rebuildTable();
}

void HistoryPage::clearAll()
{
    const int total = HistoryStore::instance().count();

    if (total <= 0)
    {
        return;
    }

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this,
        QStringLiteral("清空全部历史记录"),
        QStringLiteral("确定要删除全部 %1 条浏览记录吗？\n\n"
                       "这个操作不能撤销，但不会删除你的收藏。")
            .arg(total),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);

    if (answer != QMessageBox::Yes)
    {
        return;
    }

    HistoryStore::instance().clearAll();
    rebuildTable();
}

void HistoryPage::setDarkTheme(bool dark)
{
    m_dark = dark;
    applyStyle();
}

bool HistoryPage::isDarkTheme() const
{
    return m_dark;
}

void HistoryPage::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);

    refresh();
}

bool HistoryPage::event(QEvent* event)
{
    return QWidget::event(event);
}

void HistoryPage::applyStyle()
{
    const QString panel = m_dark ? QStringLiteral("#2a2f3a") : QStringLiteral("#f4f6fa");
    const QString text = m_dark ? QStringLiteral("#e6e9f0") : QStringLiteral("#1c2230");
    const QString border = m_dark ? QStringLiteral("#3a4150") : QStringLiteral("#d0d6e0");
    const QString accent = QStringLiteral("#5b6ee1");

    setStyleSheet(QStringLiteral(R"(
        QLabel#PageTitle {
            color: %1;
            font-size: 22px;
            font-weight: 600;
        }
        QLabel#Muted {
            color: %2;
        }
        QLineEdit {
            background: %3;
            color: %4;
            border: 1px solid %5;
            border-radius: 6px;
            padding: 6px 10px;
        }
        QPushButton {
            background: %3;
            color: %4;
            border: 1px solid %5;
            border-radius: 6px;
            padding: 6px 14px;
        }
        QPushButton:hover {
            border-color: %6;
        }
        QPushButton:disabled {
            color: %7;
            border-color: %5;
        }
        QTableWidget {
            background: %3;
            color: %4;
            border: 1px solid %5;
            border-radius: 8px;
            gridline-color: %5;
            selection-background-color: %6;
            selection-color: #ffffff;
        }
        QHeaderView::section {
            background: %8;
            color: %9;
            border: none;
            border-bottom: 1px solid %5;
            padding: 8px 10px;
        }
    )")
        .arg(text, m_dark ? QStringLiteral("#8b9cff") : QStringLiteral("#5a6478"),
             panel, text, border, accent,
             m_dark ? QStringLiteral("#5a6378") : QStringLiteral("#9aa3b5"),
             border, text));
}
