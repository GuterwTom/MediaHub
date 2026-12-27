
#pragma once

#include <QDialog>
#include <QString>
#include <functional>

#include "Player/MpvPlayer.h"
#include "Player/TrtStream.h"

class QLineEdit;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSlider;
class QTimer;
class QWidget;
class MpvVideoHost;

// 「高画质播放」窗口：用 libmpv 播一个直链视频。
//
// 和 WebView2 里的播放完全独立：WebView2 负责浏览和识别，
// 需要更好的画质时把片源地址交给 mpv，由 mpv 走硬件解码 +
// libplacebo 渲染 + Anime4K glsl-shaders。
class QProcess;

class MpvPlayerWindow : public QDialog
{
public:
    explicit MpvPlayerWindow(QWidget* parent = nullptr);
    ~MpvPlayerWindow() override;

    void setDarkTheme(bool dark);

    // 交给 mpv 播放；referer 用于需要防盗链的站点。
    // audioUrl / cookie：B 站这类「音视频分离 + 需要登录态」的源。
    void playSource(const QString& url,
                    const QString& referer = QString(),
                    const QString& title = QString(),
                    const QString& audioUrl = QString(),
                    const QString& cookie = QString(),
                    const QString& videoCandidates = QString());

    QString currentSource() const;

    // 统计栏当前文本（分辨率/解码/丢帧等），给自动测试落盘用。
    QString statisticsSnapshot() const;

    // 顶栏常驻信息条当前文本（源分辨率 / fps / 生效档位 / 丢帧）。
    QString infoSnapshot() const;

    // 选画质增强档位：0 关闭 / 1 轻量 S / 2 标准 M / 3 极清 VL。
    void setShaderPreset(int index);

    // 取证用：强制把底栏/标题栏亮出来（平时全屏靠鼠标驱动自动隐藏），
    // 然后把窗口按 Qt 画的样子抓成 PNG。按钮是 Qt 控件，抓得到；视频区是原生窗口，会是黑的。
    void grabChromeForTest(const QString& path);
    // 输出目标分辨率（0=自动，1080/1440/2160，-1=原尺寸）
    void setTargetHeight(int height);

    // 开关 TensorRT 超分（实验，只对本地文件有效）。给按钮和自动测试共用。
    void setTrtUpscale(bool on);

    // 开关「降噪 + CAS 锐化」：给低码率在线源用，高码率源上反而会糊。
    void setDenoise(bool on);

    // 和界面按钮同一条路径的播放控制，自动测试和外部调用都用它。
    void togglePlayPause();
    void stopPlayback();

    // 跳到指定位置（秒）。进度条和外部跳转共用。
    void seekToSeconds(double seconds);

    // 让 mpv 把当前这一帧按"屏幕上真正渲染的样子"存成 PNG。
    // 用途：对比不同画质增强档位的实际效果（离屏截图，不受 Qt 抓不到子窗口的限制）。
    bool saveFrameTo(const QString& path);

    // 切换音轨（mpv cycle aid），和「音轨」按钮同一条路径。
    void cycleAudioTrack();

    // 字幕：没挂字幕时选文件，挂了之后轮换字幕轨（含"关闭"）。
    void openSubtitleFile();
    void addSubtitle(const QString& path);
    void cycleSubtitleTrack();

    // 实时字幕：抓当前播放的声音做流式识别，写进 mpv 字幕轨。
    void toggleLiveSubtitle();
    bool liveSubtitleOn() const;

    // 设置页改了字幕字体/字号/底部距离时调用：字幕样式是启动助手时的命令行参数，
    // 所以正在跑就重启一次助手（约 1 秒），没在跑就什么也不做。
    void restartLiveSubtitleIfRunning();

    // 倍速播放（0.5–3.0）。界面下拉和快捷键都走这里。
    void setPlaybackSpeed(double speed);

    // 外部（主窗口）往里写一行日志，用于说明"为什么没播起来"。
    void addLog(const QString& text) { appendLog(text); }

    // 用户点了「关闭」只是隐藏窗口，mpv 实例保留，下次打开更快。
    void closeAndStop();

    // 窗口被关掉/藏起来时的回调：主窗口收到后把网页播放器的声音还回去
    // （开高画质时网页的 <video> 被 pause + muted 了，不还的话网页就一直是哑的）。
    // 和项目其它地方一样用 std::function 回调，不引入 Qt 信号。
    std::function<void()> onDismissed;

protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
#if defined(Q_OS_WIN)
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
#endif
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void buildUi();
    void applyStyle();
    void appendLog(const QString& text);
    void startEngineIfNeeded();
    void applyShaderPreset();
    // 统一的 shader 链出口：开降噪时自动把 Denoise 放到链首
    void setShaderChain(const QStringList& files);
    void updateStatistics();

    // ---- 增强自动决策（2026-12-19）----
    // 1) 尺寸守卫：源分辨率不小于窗口时，Anime4K 的 Upscale 环节纯属白跑
    //    （先放大到 4K 再缩回窗口），此时只保留 Restore 修线条 + correct-downscaling。
    // 2) 自动降档：持续丢帧（高于阈值）时把自己降一级，避免"看着卡却不知道原因"。
    void updateSourceGuard(double sourceWidth, double sourceHeight);
    void checkAutoDowngrade(double dropped);
    void updateInfoBar(double width, double height, double fps, double dropped);
    void pickFile();
    void switchToNextVo();
    void tryNextAudioCandidate();

    // ---- TensorRT 超分（实验）----
    // 走「外部进程放大 + mpv 自定义流」：python 助手用 TensorRT 把帧放大 4 倍
    // 写成 rgb24 从 stdout 吐出来，mpv 用 rawvideo demuxer 接成一路视频。
    // 声音仍然是原片音轨（FILE_LOADED 后用 audio-add 挂）。
    void toggleTrtUpscale();
    void startTrtUpscale(double startSeconds);
    void stopTrtUpscale();
    void toggleDenoise();
    // 输出分辨率：0=自动（跟窗口），>0=固定高度（1080/1440/2160），-1=原尺寸
    int m_targetHeight = 0;
    QComboBox* m_targetCombo = nullptr;
    bool probeLocalVideo(const QString& path, int* outW, int* outH, double* outFps,
                         const QString& referer = QString(),
                         const QString& cookie = QString()) const;
    QString trtModelPath() const;
    static long long trtReadCb(void* cookie, char* buf, unsigned long long nbytes);
    static void trtCloseCb(void* cookie);

    // ---- 网页播放器式浮层 ----
    // 视频铺满整个窗口，顶栏 / 底栏 / 详情面板都是浮在视频上的半透明层，
    // 鼠标不动 3 秒自动隐藏；点视频区暂停、双击进全屏，和 B 站网页播放器一致。
    void layoutOverlays();
    void showChrome();
    void scheduleChromeHide();
    void setFullscreenMode(bool fullscreen);
    void togglePlayPauseFromVideo();
    void toggleDetailPanel();

    // 网络源卡死检测与自动重连：
    // B 站直链是带签名的 CDN 地址，连接一旦被重置（tls IO error / 403），
    // mpv 只会拿着同一条死链反复 reconnect，画面就永远停在最后一帧。
    // 这里按"time-pos 是否还在走"判断卡死，然后重新拉一次同一个片源并回到原进度。
    void checkStreamStall(double position);
    void recoverStalledStream(double position);

    // 把当前进度写进 ResumeStore（停止 / 关窗 / 退出时调用）。
    void saveResumePosition();

    QString shaderRoot() const;

    bool m_dark = true;
    bool m_started = false;

    // 嵌入用 VO 的候选顺序：gpu-next（libplacebo，画质最好）→ gpu。
    // 这个 libmpv 构建里没有 direct3d VO，第三档写过但永远不会成功，已删。
    QStringList m_voCandidates;
    int m_voIndex = 0;
    int m_noVoTicks = 0;

    // 用户正在拖进度条时，不要让轮询把滑块拽回去。
    bool m_seeking = false;
    QString m_pendingUrl;
    QString m_pendingReferer;
    QString m_pendingTitle;
    QString m_pendingAudioUrl;
    QString m_pendingCookie;

    // 音轨候选（baseUrl + CDN 备用节点）。mpv 的 audio-file 只能带一条，
    // 加载失败后再用 audio-add 挂下一条，整个过程不需要用户重开。
    QStringList m_audioCandidates;
    int m_audioCursor = 0;
    int m_noAudioTicks = 0;

    // 视频换源：B 站同一画质档会有多条 CDN / 多种编码地址。
    // 主地址加载不上（节点拒、编码解不出）时按顺序换下一条。
    QStringList m_videoCandidates;
    int m_videoCursor = 0;
    QTimer* m_loadWatchdog = nullptr;
    void tryNextVideoCandidate();
    void armLoadWatchdog();

    // 直播流（http-flv / m3u8 直播）：时长不可信、也不能往前 seek，
    // 所以进度条换成 "LIVE" 并禁用拖动。
    bool m_isLive = false;

    MpvPlayer m_player;
    MpvVideoHost* m_videoHost = nullptr;

    // 浮层：顶栏（地址 + 标题）、底栏（进度 + 控制）、详情面板（统计 + 日志）。
    QWidget* m_topBar = nullptr;
    // 自绘标题栏：系统标题栏在深色模式下对 QDialog 不一定跟着变（实测一直是白的），
    // 干脆不要系统标题栏，自己画一条深色条，顺带保住拖动 / 双击最大化 / 边缘缩放。
    QWidget* m_captionBar = nullptr;
    QLabel* m_captionTitle = nullptr;
    // 标题栏右侧的系统按钮：最小化 / 最大化-还原 / 全屏 / 关闭。
    // 图标是 QPainter 画的（不依赖字体里的 □ ✕，125% 缩放下也清晰）。
    QPushButton* m_captionMinButton = nullptr;
    QPushButton* m_captionMaxButton = nullptr;
    QPushButton* m_captionFullButton = nullptr;
    QPushButton* m_captionCloseButton = nullptr;
    // 无边框 QDialog 上 showNormal() 不可靠（实测点了"还原"窗口纹丝不动），
    // 所以自己记住"最大化之前"的几何，还原时连几何一起恢复。
    QRect m_normalGeometry;
    bool m_wasMaximizedBeforeFullscreen = false;
    void toggleMaximizeRestore();
    void updateCaptionIcons();
    QWidget* m_bottomBar = nullptr;
    QWidget* m_detailPanel = nullptr;
    QTimer* m_chromeTimer = nullptr;
    bool m_detailVisible = false;

    // 卡顿检测 / 自动重连的状态。
    double m_lastPosition = -1.0;   // 上一次轮询看到的 time-pos
    double m_resumePosition = 0.0;  // 重连后要跳回的进度
    int m_stallTicks = 0;           // 连续多少次轮询进度没变
    int m_recoverAttempts = 0;      // 已经自动重连过几次

    // 增强自动决策的状态。
    QString m_appliedPreset;        // 实际生效的档位（可能被尺寸守卫修正）
    bool m_sourceGuard = false;     // 源不小于窗口 → 跳过放大环节

    // 「放大 + 细节」相关：源 / 画面区尺寸用来算需要放大的倍率，
    // 倍率决定叠一级还是两级 Upscale_CNN；m_scaleNote 直接进顶栏信息条，
    // 让用户一眼看到"这一档到底放大了几倍"。
    double m_srcWidth = 0.0;
    double m_srcHeight = 0.0;
    double m_viewWidth = 0.0;
    double m_viewHeight = 0.0;
    int m_cnnLayers = 0;
    QString m_scaleNote;
    bool m_autoDowngraded = false;  // 本次片源是否被自动降过档
    int m_downgradeCount = 0;       // 本次片源降档次数（上限 2，防止降到底）
    double m_dropBaseline = -1.0;   // 上一次统计窗口的丢帧计数
    int m_dropTicks = 0;            // 丢帧统计窗口内的轮询次数

    QLineEdit* m_urlEdit = nullptr;
    QComboBox* m_shaderCombo = nullptr;
    QPushButton* m_playPauseButton = nullptr;
    QPushButton* m_stopButton = nullptr;
    QPushButton* m_fullscreenButton = nullptr;
    QPushButton* m_detailButton = nullptr;
    QPushButton* m_compareButton = nullptr;
    QPushButton* m_audioButton = nullptr;
    QPushButton* m_trtButton = nullptr;
    QPushButton* m_denoiseButton = nullptr;
    // 第二行的小标题（倍速 / 音量 / 画质增强 / 输出）：窄窗口时整组收起。
    QList<QLabel*> m_qualityLabels;
    QPushButton* m_subButton = nullptr;
    QPushButton* m_liveSubButton = nullptr;
    QProcess* m_liveSubProc = nullptr;   // 独立的识别进程，避免和主进程的 onnxruntime 打架
    QTimer* m_liveSubReload = nullptr;
    QString m_liveSubAss;
    QByteArray m_liveSubStamp;
    bool m_liveSubAttached = false;
    int m_liveSubSilentChecks = 0;
    QComboBox* m_speedCombo = nullptr;

    // 字幕：用户手动挂过的文件；换片源后 mpv 会清空，重新 loadfile 时补一次。
    QStringList m_manualSubs;
    double m_speed = 1.0;

    // 断点续播：m_resumeUrl 是"用户打开的原始地址"（不是换源后的 CDN 地址），
    // 记录按它算，下次从网页重新进同一个视频才能对上。
    QString m_resumeUrl;
    bool m_resumeApplied = false;
    int m_resumeTicks = 0;

    // 降噪 + CAS 锐化开关（低码率在线源专用）
    bool m_denoiseOn = false;

    // TensorRT 超分状态
    TrtStream* m_trtStream = nullptr;
    bool m_trtActive = false;
    QString m_trtFile;
    int m_trtOutW = 0;
    int m_trtOutH = 0;
    double m_trtFps = 30.0;
    QSlider* m_seekSlider = nullptr;
    QLabel* m_timeLabel = nullptr;
    QSlider* m_volumeSlider = nullptr;
    QLabel* m_statLabel = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_infoLabel = nullptr;
    QPlainTextEdit* m_logView = nullptr;
    QTimer* m_pollTimer = nullptr;
};
