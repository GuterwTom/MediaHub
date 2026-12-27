
#pragma once

#include <QStringList>
#include <QWidget>

#include <functional>

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QStackedWidget;

// 视频中心：列出在 MediaHub 里播放过的视频及播放进度。
//
// 数据来自 PlaylistStore（本地 JSON），每条记录带续播位置：
// 双击可以重新打开该视频，再点「继续播放」。
class VideoCenterPage : public QWidget
{
public:
    explicit VideoCenterPage(QWidget* parent = nullptr);
    ~VideoCenterPage() override;

    VideoCenterPage(const VideoCenterPage&) = delete;
    VideoCenterPage& operator=(const VideoCenterPage&) = delete;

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
    void openSelected();
    void deleteSelected();
    void clearAll();
    void updateActionButtons();

    int selectedRow() const;
    QString rowUrl(int row) const;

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

    QStringList m_shownUrls;

    bool m_dark = true;
};
