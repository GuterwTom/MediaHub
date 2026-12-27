
#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QString>
#include <QTimer>

#include <atomic>
#include <functional>
#include <memory>

class WebViewWidget;

// ============================================================
// FrameGrabber：从 WebView2 页面里取出视频帧
// ============================================================
//
// 为什么不用 requestVideoFrameCallback？
// --------------------------------------
// 实测在本项目的 WebView2 里，video 元素明明在正常播放
// （readyState=4、currentTime 在走），但挂上去的 rVFC 回调一次都不触发。
// 所以不能依赖它作为驱动。
//
// 这里的做法：
//   - 页面侧：一段轻量脚本，用 drawImage + toBlob 把当前帧编码成 JPEG，
//     再通过 WebView2 的 WebMessage 通道把 Blob 字节推回宿主。
//   - 宿主侧：按 FPS 定时发 "grab" 指令；收到的 JPEG 用 QImage 解码。
//
// 用 JPEG 而不是原始 RGBA 的原因：
//   1280x720 的 RGBA 是每帧 3.7 MB，每秒 30 帧就是 110 MB/s 的进程间拷贝，
//   还没算 Chromium 的跨进程编组开销。720p 的 JPEG 大约 100 KB，
//   传输开销可以忽略，而 AI 超分只关心亮度细节，JPEG q85 完全够用。
//
// 注意：项目里禁止 Q_OBJECT（沙箱内 AutoMoc 无法派生进程），
// 所以这里全部用 std::function 回调，不引入 Qt 信号槽。
class FrameGrabber
{
public:
    using FrameCallback = std::function<void(const QImage& frame)>;
    using LogCallback = std::function<void(const QString& message)>;

    FrameGrabber(WebViewWidget* view, int fps, FrameCallback onFrame, LogCallback onLog);

    // 恢复页面原样并停止计时器。
    ~FrameGrabber();

    FrameGrabber(const FrameGrabber&) = delete;
    FrameGrabber& operator=(const FrameGrabber&) = delete;

    // 安装页面脚本并开始按 fps 请求帧。返回 false 表示视图不可用。
    bool start();
    // 停止请求。
    void stop();

    // ---- 增强画面回显到网页 ----
    // 在网页的 video 元素上方叠一个 canvas 显示 AI 增强后的帧。
    // 宿主每算完一帧增强结果调用 pushEnhancedFrame() 把帧推回去。
    void pushEnhancedFrame(const QImage& enhanced);
    // 开启/关闭叠加层（start 时自动开启，stop 时自动关闭）。
    void setOverlayEnabled(bool enabled);
    bool isOverlayEnabled() const { return overlayEnabled_; }

    bool isRunning() const { return running_; }

    void setFps(int fps);
    int fps() const { return fps_; }

    // 最近一帧的统计信息，给界面显示用。
    QString statisticsText() const;

    // 页面侧脚本源码。单独暴露出来方便调试时查看。
    static QString pageScript();

    // 当前视频在页面里的分辨率（由页面回报）。
    int lastWidth() const { return lastWidth_; }
    int lastHeight() const { return lastHeight_; }

private:
    void requestFrame();
    void handleMessage(const QString& message);
    void postCommand(const QString& command);

    // 记录一帧的延迟与尺寸统计。
    void noteFrame(const QImage& frame, double latencyMs);

    WebViewWidget* view_ = nullptr;

    FrameCallback onFrame_;
    LogCallback onLog_;

    QTimer ticker_;
    int fps_ = 30;

    // 页面侧安装后返回的 "generation" 令牌，卸载时用它避免误伤新脚本。
    bool running_ = false;

    // 统计
    qint64 requested_ = 0;
    qint64 received_ = 0;
    qint64 dropped_ = 0;
    // 实际帧率按真实经过时间算，不能再用"收到 / 请求 × 目标帧率"，
    // 否则一旦出现重复回包，算出来的帧率会比物理上限还高。
    QElapsedTimer runTimer_;
    // 页面回包带 seq；只接受比上一帧新的序号，重复/过期的回包直接丢掉。
    qint64 lastAcceptedSeq_ = 0;
    qint64 duplicate_ = 0;
    double lastLatencyMs_ = 0.0;
    double averageLatencyMs_ = 0.0;
    int lastWidth_ = 0;
    int lastHeight_ = 0;

    // 上一帧还没回来就不再排队，避免堆积。
    bool waitingForFrame_ = false;

    // 页面报 SecurityError（canvas 被 taint）时只提示一次，避免刷屏。
    bool reportedSecurityError_ = false;

    // 网页内叠加层（显示增强后的帧）是否开启。
    bool overlayEnabled_ = false;
};
