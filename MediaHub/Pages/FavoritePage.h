
#pragma once

#include <QStringList>
#include <QWidget>

#include <functional>

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QStackedWidget;
class QComboBox;

// 我的收藏页。
//
// 收藏网站、视频、直播间。支持：
//   * 按类型筛选（全部 / 网站 / 视频 / 直播）；
//   * 搜索；
//   * 点击在浏览器中打开；
//   * 删除单条；
//   * 一键清空。
class FavoritePage : public QWidget
{
public:
    explicit FavoritePage(QWidget* parent = nullptr);
    ~FavoritePage() override;

    FavoritePage(const FavoritePage&) = delete;
    FavoritePage& operator=(const FavoritePage&) = delete;

    void refresh();

    void setDarkTheme(bool dark);
    bool isDarkTheme() const;

    std::function<void(const QString& url)> onOpenUrl;

protected:
    void showEvent(QShowEvent* event) override;
    bool event(QEvent* event) override;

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

    QLabel* m_title = nullptr;
    QLabel* m_subtitle = nullptr;

    QComboBox* m_kindCombo = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QPushButton* m_openButton = nullptr;
    QPushButton* m_deleteButton = nullptr;
    QPushButton* m_clearButton = nullptr;

    QTableWidget* m_table = nullptr;
    QLabel* m_emptyLabel = nullptr;
    QStackedWidget* m_stack = nullptr;
    QLabel* m_countLabel = nullptr;

    QStringList m_shownUrls;

    bool m_dark = true;
};
