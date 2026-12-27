
#pragma once

#include <QStringList>
#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QFontComboBox;
class QLabel;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QTableWidget;

// 设置页。
//
// 三块内容：
//   1. 外观与增强默认值：主题、默认模型、视频输出高度、画面增强帧率；
//   2. 播放：断点续播开关 + 清空续播记录；
//   3. 快捷键：浏览器/播放器所有动作都能改键，可恢复默认。
//
// 所有选项都是"改完立即生效并落盘"，没有"应用"按钮——
// 少一步操作，也不会出现"忘了点应用"的情况。
class SettingsPage : public QWidget
{
public:
    explicit SettingsPage(QWidget* parent = nullptr);
    ~SettingsPage() override;

    SettingsPage(const SettingsPage&) = delete;
    SettingsPage& operator=(const SettingsPage&) = delete;

    // 从磁盘重新读一遍（别的页面改了设置时用）。
    void refresh();

    // 滚到快捷键表格（排查快捷键问题时用；也给启动参数 MEDIAHUB_SETTINGS_SCROLL）。
    void scrollToShortcuts();

    // 直接打开某个动作的改键对话框（调试 / 截图用，参数是动作 id）。
    void openShortcutEditor(const QString& id);

    // 右键「✦ 画面增强」改了显示方式时，把下拉框同步过来（不触发回调）。
    void syncLiveDisplayMode();

    void setDarkTheme(bool dark);
    bool isDarkTheme() const;

    // 主题变化：主窗口负责真正应用样式。
    std::function<void(bool dark)> onThemeChanged;

    // 快捷键改过了：主窗口不需要重新注册（事件处理按 id 实时查表），
    // 这里留着是为了以后加"菜单里显示快捷键"之类的功能。
    std::function<void()> onShortcutsChanged;

    // 画面增强的显示方式改了：主窗口记住并立刻应用到正在跑的覆盖层。
    std::function<void(int mode)> onLiveDisplayModeChanged;

    // 实时字幕样式改了：样式是启动识别助手时作为命令行参数传进去的，
    // 所以正在跑的字幕要重启一次助手才会用上新样式（主窗口负责）。
    std::function<void()> onLiveSubtitleStyleChanged;

private:
    void buildUi();
    void applyStyle();
    void refreshShortcuts();
    void editShortcut(int row);
    void resetShortcut(int row);
    void resetAllShortcuts();

    int selectedShortcutRow() const;

    // 勾选框 + 右侧"已开启/已关闭"状态文字：QSS 接管 indicator 后系统不再画对勾，
    // 光看方块分不清是"半选"还是"已选"，所以额外给一句明的状态。
    QWidget* toggleRow(QCheckBox* box);

    QLabel* m_title = nullptr;
    QLabel* m_subtitle = nullptr;

    QCheckBox* m_darkCheck = nullptr;
    QComboBox* m_imageModel = nullptr;
    QComboBox* m_videoModel = nullptr;
    QComboBox* m_videoOutput = nullptr;
    QComboBox* m_liveFps = nullptr;
    QComboBox* m_liveDisplay = nullptr;
    // 实时字幕样式
    QFontComboBox* m_subFont = nullptr;
    QSpinBox* m_subSize = nullptr;
    QSpinBox* m_subMargin = nullptr;

    QCheckBox* m_resumeCheck = nullptr;
    QPushButton* m_clearResume = nullptr;
    QLabel* m_resumeCount = nullptr;

    QTableWidget* m_shortcutTable = nullptr;
    QPushButton* m_editShortcut = nullptr;
    QPushButton* m_resetShortcut = nullptr;
    QPushButton* m_resetAll = nullptr;
    QLabel* m_shortcutHint = nullptr;

    QLabel* m_paths = nullptr;

    QScrollArea* m_scroll = nullptr;

    QStringList m_shortcutIds;

    bool m_dark = true;
    bool m_loading = false;
};
