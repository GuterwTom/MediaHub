#pragma once

#include <QString>
#include <QStringList>
#include <QWidget>

#include <atomic>
#include <memory>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;

// 离线视频增强功能区。
//
// 布局：上方选择视频与参数，中间是进度条，下方是日志。
//
// 约定：
//   * 用户选择视频后才能点「开始增强」，选完只读取信息，不自动开始；
//   * 成品默认输出到原视频所在文件夹，文件名追加 "_<倍数>x"；
//   * 编码用 FFmpeg，找不到时明确告诉用户缺什么、放到哪里；
//   * 处理在后台线程执行，界面不卡死，随时可以取消。
class VideoEnhancePage : public QWidget
{
public:
    explicit VideoEnhancePage(QWidget* parent = nullptr);
    ~VideoEnhancePage() override;

    VideoEnhancePage(const VideoEnhancePage&) = delete;
    VideoEnhancePage& operator=(const VideoEnhancePage&) = delete;

    // 从外部（主窗口拖放）加入视频。
    void addVideo(const QString& filePath);

    bool isBusy() const;

    void setDarkTheme(bool dark);
    bool isDarkTheme() const;

    static bool isSupportedVideoFile(const QString& path);
    static QStringList supportedSuffixes();

protected:
    bool event(QEvent* event) override;

private:
    void buildUi();
    void applyStyle();

    void chooseVideo();
    void chooseVideos();
    bool advanceQueue(bool startNow);
    void updateQueueLabel();
    void startEnhancement();
    void cancelEnhancement();

    bool loadVideoInfo(const QString& path);
    void resetVideoInfo();
    void refreshButtons();
    void appendLog(const QString& message);

    void handleProgressEvent(int processed, int total,
                             double averageFrameMs, double remainingSeconds);

    QString buildOutputPath() const;
    QString selectedModelPath() const;
    int selectedModelScale() const;

    // ---- 控件 ----
    QLabel* m_title = nullptr;
    QLabel* m_subtitle = nullptr;

    QLineEdit* m_videoPathEdit = nullptr;
    QPushButton* m_browseButton = nullptr;
    QPushButton* m_batchButton = nullptr;
    QLabel* m_queueLabel = nullptr;

    QLabel* m_infoLabel = nullptr;
    QLabel* m_outputLabel = nullptr;

    QComboBox* m_modelCombo = nullptr;
    QComboBox* m_deviceCombo = nullptr;
    QSpinBox* m_maxHeightSpin = nullptr;

    QPushButton* m_startButton = nullptr;
    QPushButton* m_cancelButton = nullptr;

    QProgressBar* m_progressBar = nullptr;
    QLabel* m_progressLabel = nullptr;
    QPlainTextEdit* m_logView = nullptr;

    // ---- 状态 ----
    bool m_busy = false;
    bool m_dark = true;

    QString m_videoPath;
    // 批量队列：选择"批量加入"后按顺序一个个增强，单个失败不影响后面的。
    QStringList m_queue;
    int m_queueIndex = -1;
    int m_sourceWidth = 0;
    int m_sourceHeight = 0;
    double m_frameRate = 0.0;
    bool m_hasAudio = false;
    long long m_totalFrames = 0;

    // 取消标志：后台线程读，界面线程写。
    std::shared_ptr<std::atomic_bool> m_cancelFlag;

    // 每次任务递增，用来丢弃过期事件。
    int m_runId = 0;
};
