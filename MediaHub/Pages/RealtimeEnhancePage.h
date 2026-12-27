
#pragma once

#include <QImage>
#include <QString>
#include <QWidget>

#include <functional>
#include <memory>

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTimer;

class WebViewWidget;

class FrameGrabber;

namespace MediaHub::Realtime { class RealtimeEnhancer; }

// 实时视频增强页。
//
// 与离线视频增强（VideoEnhancePage）区分：
//   * 本页对「当前浏览器标签页里正在播放的网页视频」做实时增强，
//     不产生输出文件，只是把增强后的画面显示在预览区；
//   * 取帧用 FrameGrabber（canvas drawImage + WebMessage JPEG）；
//   * 增强在 RealtimeEnhancer 的工作线程里跑，界面线程只负责显示。
class RealtimeEnhancePage : public QWidget
{
public:
    explicit RealtimeEnhancePage(QWidget* parent = nullptr);
    ~RealtimeEnhancePage() override;

    RealtimeEnhancePage(const RealtimeEnhancePage&) = delete;
    RealtimeEnhancePage& operator=(const RealtimeEnhancePage&) = delete;

    // 由主窗口注入：返回当前要取帧的浏览器页面（可为空）。
    void setViewProvider(std::function<WebViewWidget*()> provider);

    // 跟随主窗口的明暗主题。
    void setDarkTheme(bool dark);
    bool isDarkTheme() const { return m_dark; }

    // 正在运行时切换页面或关闭前调用。
    void stopEnhancement();

    bool isRunning() const { return m_running; }

protected:
    bool event(QEvent* event) override;

private:
    void buildUi();
    void applyStyle();

    void startEnhancement();
    void stopEnhancementInternal();

    void updateStatistics();
    void appendLog(const QString& message);

    // 目标分辨率方案：算倍率、估耗时、把不合理的组合说清楚
    void updatePlanNote();
    void logPlanBeforeStart();
    void checkBudget(double enhanceMs);

    QString selectedModelPath() const;

    // ---- 控件 ----
    QLabel* m_title = nullptr;
    QLabel* m_subtitle = nullptr;

    QLabel* m_previewLabel = nullptr;
    QLabel* m_previewInfo = nullptr;

    QComboBox* m_modelCombo = nullptr;
    QComboBox* m_deviceCombo = nullptr;
    QSpinBox* m_inputHeightSpin = nullptr;
    QSpinBox* m_outputHeightSpin = nullptr;
    QSpinBox* m_fpsSpin = nullptr;
    QComboBox* m_targetCombo = nullptr;
    QLabel* m_planLabel = nullptr;

    // 预算检查（运行时用真实耗时反推能不能跟上取帧 fps）
    double m_avgEnhanceMs = 0.0;
    int m_avgFrames = 0;
    bool m_budgetWarned = false;

    QPushButton* m_startButton = nullptr;
    QPushButton* m_stopButton = nullptr;

    QLabel* m_statLabel = nullptr;
    QPlainTextEdit* m_logView = nullptr;

    QTimer* m_statTimer = nullptr;

    // ---- 状态 ----
    bool m_dark = true;
    bool m_running = false;

    std::function<WebViewWidget*()> m_viewProvider;

    std::unique_ptr<FrameGrabber> m_grabber;
    std::unique_ptr<MediaHub::Realtime::RealtimeEnhancer> m_enhancer;
};
