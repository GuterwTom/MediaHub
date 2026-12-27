
#pragma once

#include <QWidget>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

class QHBoxLayout;
class QPushButton;
class QLabel;

// --------------------------------------------------------------
// TabBarStrip
//
// 顶部标签栏。刻意不使用 Q_OBJECT / 自定义信号：
//   - 项目里其他控件（MainWindow、ImageEnhancePage、WebViewWidget）
//     也都没有 Q_OBJECT，统一用 std::function 回调回传事件，
//     避免 moc 依赖，保持构建方式一致。
//
// 交互：
//   - 点击标签切换
//   - 点击标签上的 × 关闭
//   - 点击最右侧 + 新建
//   - 鼠标中键点击标签也能关闭
// --------------------------------------------------------------

class TabBarStrip : public QWidget
{
public:
    explicit TabBarStrip(QWidget* parent = nullptr);

    using IndexCallback = std::function<void(int)>;

    void setCurrentIndexChangedCallback(IndexCallback callback);
    void setCloseRequestedCallback(IndexCallback callback);
    void setNewTabRequestedCallback(std::function<void()> callback);

    // 全量重建标签（数量变化时调用，简单可靠）。
    void rebuild(const QStringList& titles, int currentIndex);

    // 只更新标题（数量不变时调用，避免闪烁）。
    void updateTitles(const QStringList& titles);

    void setCurrentIndex(int index);
    int currentIndex() const { return currentIndex_; }

    void setDarkTheme(bool dark);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void applyStyle();
    void clearItems();

    QHBoxLayout* itemLayout_ = nullptr;
    QPushButton* newTabButton_ = nullptr;

    QVector<QWidget*> itemWidgets_;
    QVector<QPushButton*> titleButtons_;
    QVector<QPushButton*> closeButtons_;

    int currentIndex_ = 0;
    bool darkTheme_ = true;

    IndexCallback currentIndexChangedCallback_;
    IndexCallback closeRequestedCallback_;
    std::function<void()> newTabRequestedCallback_;
};
