
#pragma once

#include <QStringList>
#include <QWidget>

#include <functional>

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QStackedWidget;

// 历史记录页。
//
// 显示浏览历史，支持：
//   * 按标题/网址搜索；
//   * 点击某条记录在浏览器中打开；
//   * 删除单条记录；
//   * 一键清空全部记录（带确认对话框）。
class HistoryPage : public QWidget
{
public:
    explicit HistoryPage(QWidget* parent = nullptr);
    ~HistoryPage() override;

    HistoryPage(const HistoryPage&) = delete;
    HistoryPage& operator=(const HistoryPage&) = delete;

    // 重新从 HistoryStore 拉取数据并刷新列表。
    // 切到这一页时调用，这样刚访问过的页面能立刻出现。
    void refresh();

    void setDarkTheme(bool dark);
    bool isDarkTheme() const;

    // 由页面发起的导航请求（主窗口接上后负责实际打开网址）。
    std::function<void(const QString& url)> onOpenUrl;

protected:
    bool event(QEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void buildUi();
    void applyStyle();

    void rebuildTable();

    void deleteSelected();
    void clearAll();
    void openSelected();

    void updateActionButtons();
    int selectedRow() const;

    QString rowUrl(int row) const;

    // ---- 控件 ----
    QLabel* m_title = nullptr;
    QLabel* m_subtitle = nullptr;

    QLineEdit* m_searchEdit = nullptr;
    QPushButton* m_openButton = nullptr;
    QPushButton* m_deleteButton = nullptr;
    QPushButton* m_clearButton = nullptr;

    QTableWidget* m_table = nullptr;
    QLabel* m_emptyLabel = nullptr;
    QStackedWidget* m_stack = nullptr;
    QLabel* m_countLabel = nullptr;

    // 当前展示的记录（经过搜索过滤后的）。
    // 直接记录 URL，因为表格里的行索引会随过滤变化。
    QStringList m_shownUrls;

    bool m_dark = true;
};
