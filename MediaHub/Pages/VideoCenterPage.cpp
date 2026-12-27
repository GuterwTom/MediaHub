
#include "VideoCenterPage.h"

#include "../Storage/PlaylistStore.h"

#include <QDateTime>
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
    QString formatDuration(double seconds)
    {
        if (seconds <= 0.0)
        {
            return QStringLiteral("—");
        }

        const int total = static_cast<int>(seconds + 0.5);
        const int hours = total / 3600;
        const int minutes = (total % 3600) / 60;
        const int secs = total % 60;

        if (hours > 0)
        {
            return QStringLiteral("%1:%2:%3")
                .arg(hours)
                .arg(minutes, 2, 10, QLatin1Char('0'))
                .arg(secs, 2, 10, QLatin1Char('0'));
        }

        return QStringLiteral("%1:%2")
            .arg(minutes)
            .arg(secs, 2, 10, QLatin1Char('0'));
    }

    QString formatPlayedTime(const QDateTime& time)
    {
        if (!time.isValid())
        {
            return QStringLiteral("—");
        }

        const QDate today = QDate::currentDate();

        if (time.date() == today)
        {
            return QStringLiteral("今天 %1").arg(time.toString(QStringLiteral("HH:mm")));
        }

        if (time.date() == today.addDays(-1))
        {
            return QStringLiteral("昨天 %1").arg(time.toString(QStringLiteral("HH:mm")));
        }

        return time.toString(QStringLiteral("yyyy-MM-dd"));
    }
}

VideoCenterPage::VideoCenterPage(QWidget* parent)
    : QWidget(parent)
{
    buildUi();
    applyStyle();
    refresh();
}

VideoCenterPage::~VideoCenterPage() = default;

void VideoCenterPage::buildUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    m_title = new QLabel(QStringLiteral("视频中心"));
    m_title->setObjectName(QStringLiteral("PageTitle"));

    m_subtitle = new QLabel(
        QStringLiteral("这里显示你在 MediaHub 里播放过的视频，可以接着上次的位置继续看。"));
    m_subtitle->setObjectName(QStringLiteral("Muted"));
    m_subtitle->setWordWrap(true);

    root->addWidget(m_title);
    root->addWidget(m_subtitle);

    auto* toolbar = new QHBoxLayout;
    toolbar->setSpacing(8);

    m_searchEdit = new QLineEdit;
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索视频标题或网址..."));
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

    m_stack = new QStackedWidget;

    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels(
        QStringList{QStringLiteral("标题"),
                    QStringLiteral("站点"),
                    QStringLiteral("观看进度"),
                    QStringLiteral("最近播放")});
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setShowGrid(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->setWordWrap(false);

    m_emptyLabel = new QLabel(
        QStringLiteral("还没有播放记录。\n\n"
                       "在首页打开视频网站并播放视频后，\n"
                       "这里会自动记录。"));
    m_emptyLabel->setObjectName(QStringLiteral("Muted"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);

    m_stack->addWidget(m_table);
    m_stack->addWidget(m_emptyLabel);

    root->addWidget(m_stack, 1);

    m_countLabel = new QLabel;
    m_countLabel->setObjectName(QStringLiteral("Muted"));
    root->addWidget(m_countLabel);

    QObject::connect(m_searchEdit, &QLineEdit::textChanged,
        this, [this](const QString&) { rebuildTable(); });

    QObject::connect(m_table, &QTableWidget::itemSelectionChanged,
        this, [this]() { updateActionButtons(); });

    QObject::connect(m_table, &QTableWidget::cellDoubleClicked,
        this, [this](int row, int)
        {
            m_table->selectRow(row);
            openSelected();
        });

    QObject::connect(m_openButton, &QPushButton::clicked,
        this, [this]() { openSelected(); });

    QObject::connect(m_deleteButton, &QPushButton::clicked,
        this, [this]() { deleteSelected(); });

    QObject::connect(m_clearButton, &QPushButton::clicked,
        this, [this]() { clearAll(); });
}

void VideoCenterPage::refresh()
{
    rebuildTable();
}

void VideoCenterPage::rebuildTable()
{
    const QString keyword = m_searchEdit ? m_searchEdit->text() : QString();

    const QList<PlaylistStore::Entry> entries =
        PlaylistStore::instance().search(keyword);

    m_shownUrls.clear();

    m_table->setRowCount(0);
    m_table->setRowCount(entries.size());

    for (int row = 0; row < entries.size(); ++row)
    {
        const PlaylistStore::Entry& entry = entries[row];

        m_shownUrls.append(entry.url);

        auto* titleItem = new QTableWidgetItem(
            entry.title.trimmed().isEmpty() ? entry.url : entry.title);
        titleItem->setToolTip(entry.url);

        auto* siteItem = new QTableWidgetItem(entry.siteName);
        siteItem->setToolTip(entry.siteName);

        const int percent = entry.progressPercent();
        const QString progress = (entry.durationSeconds > 0.0)
            ? QStringLiteral("%1 / %2 (%3%)")
                  .arg(formatDuration(entry.positionSeconds))
                  .arg(formatDuration(entry.durationSeconds))
                  .arg(percent)
            : QStringLiteral("%1").arg(formatDuration(entry.positionSeconds));
        auto* progressItem = new QTableWidgetItem(progress);
        progressItem->setTextAlignment(Qt::AlignCenter);
        progressItem->setToolTip(QStringLiteral("已看 %1%").arg(percent));

        auto* timeItem = new QTableWidgetItem(formatPlayedTime(entry.lastPlayed));
        timeItem->setTextAlignment(Qt::AlignCenter);

        m_table->setItem(row, 0, titleItem);
        m_table->setItem(row, 1, siteItem);
        m_table->setItem(row, 2, progressItem);
        m_table->setItem(row, 3, timeItem);
    }

    m_table->setColumnWidth(0, 260);

    const bool hasAny = !entries.isEmpty();
    m_stack->setCurrentWidget(hasAny
        ? static_cast<QWidget*>(m_table)
        : static_cast<QWidget*>(m_emptyLabel));

    const int total = PlaylistStore::instance().count();

    if (m_countLabel)
    {
        if (keyword.trimmed().isEmpty())
        {
            m_countLabel->setText(QStringLiteral("共 %1 条播放记录 · 保存在本地").arg(total));
        }
        else
        {
            m_countLabel->setText(
                QStringLiteral("匹配 %1 条 / 共 %2 条播放记录").arg(entries.size()).arg(total));
        }
    }

    m_clearButton->setEnabled(total > 0);

    updateActionButtons();
}

int VideoCenterPage::selectedRow() const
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

QString VideoCenterPage::rowUrl(int row) const
{
    if (row < 0 || row >= m_shownUrls.size())
    {
        return QString();
    }

    return m_shownUrls.at(row);
}

void VideoCenterPage::updateActionButtons()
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

void VideoCenterPage::openSelected()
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

void VideoCenterPage::deleteSelected()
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

    PlaylistStore::instance().remove(url);
    rebuildTable();
}

void VideoCenterPage::clearAll()
{
    const int total = PlaylistStore::instance().count();

    if (total <= 0)
    {
        return;
    }

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this,
        QStringLiteral("清空全部播放记录"),
        QStringLiteral("确定要删除全部 %1 条播放记录吗？\n\n这个操作不能撤销。").arg(total),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);

    if (answer != QMessageBox::Yes)
    {
        return;
    }

    PlaylistStore::instance().clearAll();
    rebuildTable();
}

void VideoCenterPage::setDarkTheme(bool dark)
{
    m_dark = dark;
    applyStyle();
}

bool VideoCenterPage::isDarkTheme() const
{
    return m_dark;
}

void VideoCenterPage::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);

    refresh();
}

bool VideoCenterPage::event(QEvent* event)
{
    return QWidget::event(event);
}

void VideoCenterPage::applyStyle()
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
            color: %1;
            border: none;
            border-bottom: 1px solid %5;
            padding: 8px 10px;
        }
    )")
        .arg(text, m_dark ? QStringLiteral("#8b9cff") : QStringLiteral("#5a6478"),
             panel, text, border, accent,
             m_dark ? QStringLiteral("#5a6378") : QStringLiteral("#9aa3b5"),
             border));
}
