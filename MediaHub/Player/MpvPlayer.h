
#pragma once

// libmpv 的最小封装：不依赖 mpv 的 SDK 头文件和导入库，
// 运行时用 LoadLibrary + GetProcAddress 绑定 libmpv-2.dll 的导出函数。
//
// 为什么不用 render API：
//   render API 需要自己开 OpenGL/D3D 上下文、每帧主动渲染，
//   代码量大且和 Qt 的合成器容易打架。这里改用 mpv 的 --wid 嵌入：
//   把 Qt 控件的 HWND 交给 mpv，mpv 自己开子窗口渲染，
//   硬件解码、libplacebo 的色彩管理、glsl-shaders 全部走 mpv 原生管线。

#include <QString>
#include <QStringList>
#include <QtGui/qwindowdefs.h>
#include <functional>

class QImage;

#include <windows.h>

class MpvPlayer
{
public:
    using LogFn = std::function<void(const QString&)>;

    explicit MpvPlayer(LogFn log = {});
    ~MpvPlayer();

    MpvPlayer(const MpvPlayer&) = delete;
    MpvPlayer& operator=(const MpvPlayer&) = delete;

    // ---- 生命周期 ----

    // 加载 libmpv-2.dll。已经加载过就返回 true。
    // 查找顺序：环境变量 MEDIAHUB_MPV_DLL → exe 同级 / mpv 子目录 →
    // 仓库 third_party/mpv（向上最多 6 级）。
    bool ensureLoaded();
    bool isLoaded() const { return module_ != nullptr; }
    QString libraryPath() const { return libraryPath_; }
    QString lastError() const { return lastError_; }

    // 创建 mpv 实例并把它嵌到 host 窗口里。重复调用无效（先 stop）。
    // vo 为空时用 mpv 默认（通常是 gpu-next）；嵌入模式在某些显卡/驱动上
    // gpu-next 建不出 VO，上层可以依次换成 gpu / direct3d。
    bool start(WId hostWindow, const QString& vo = QString());
    void stop();
    bool isRunning() const { return mpv_ != nullptr; }

    // 让 mpv 把它自己的日志（warn 及以上）交给回调，便于定位 VO/解码问题。
    void requestLogMessages(const QString& level = QStringLiteral("warn"));

    // ---- 播放控制 ----

    // 播放一个视频地址。
    //   referer / cookie：给需要防盗链或登录态的站点（例如 B 站 DASH）；
    //   audioUrl：音轨单独一条地址时（B 站 dash 音视频是分开的）用它做外挂音轨。
    void play(const QString& url,
              const QString& referer = QString(),
              const QString& audioUrl = QString(),
              const QString& cookie = QString());
    void togglePause();
    void setPaused(bool paused);
    bool isPaused() const;
    void stopPlayback();
    void setVolume(int volume);          // 0-100
    void seekAbsolute(double seconds);

    // ---- 属性 ----

    void setPropertyString(const QString& name, const QString& value);
    bool command(const QStringList& args);

    // 抓当前正在送显的那一帧（screenshot-raw，直接从 vo 取像素）。
    // 用于"重启增强会话时把上一帧冻在屏幕上"，避免退回网页原画；
    // 拿不到（老 dll / 还没出帧）时返回空图，调用方按"没有冻结帧"处理。
    QImage screenshotRaw();
    QString getString(const QString& name) const;
    double getDouble(const QString& name, double fallback = 0.0) const;
    bool getFlag(const QString& name) const;

    // glsl-shaders 是一条列表选项，用 change-list 逐条 append 最稳
    // （路径里有冒号，拼成字符串会被 mpv 当成列表分隔符）。
    void applyShaderChain(const QStringList& absolutePaths);

    // ---- 自定义只读视频流（TensorRT 超分子进程喂帧）----
    // readFn 会在 mpv 的 demuxer 线程上被同步调用，允许阻塞读。
    using StreamReadFn = long long (*)(void* cookie, char* buf, unsigned long long nbytes);
    using StreamCloseFn = void (*)(void* cookie);
    bool addReadStreamProtocol(const QString& scheme, void* cookie,
                               StreamReadFn readFn, StreamCloseFn closeFn = nullptr);

    // 用 rawvideo 方式播放一路外部流（像素格式 rgb24、无音轨）。
    // audioFile 非空时会在 FILE_LOADED 后用 audio-add 挂原片音轨。
    void playRawStream(const QString& url, int width, int height, double fps,
                       const QString& audioFile = QString());

    // ---- 事件 ----

    // 非阻塞地取空事件队列，把 mpv 的错误/警告转进日志。
    void poll();

    // FILE_LOADED 之后为 true，END_FILE 之后复位。
    bool hasLoadedFile() const { return fileLoaded_; }

private:
    void log(const QString& text);
    void setupFunctionPointers();

    LogFn log_;
    QString lastError_;
    QString libraryPath_;

    HMODULE module_ = nullptr;
    void* mpv_ = nullptr;

    bool fileLoaded_ = false;

    // 待挂载的外挂音轨（B 站 DASH 音视频分离）。
    // 不能塞进 loadfile 的选项里：loadfile 最后一个参数是「逗号分隔的选项列表」，
    // 而 B 站签名 URL 本身带 `orderid=0,3` 这种逗号，会把选项列表截断，
    // 整个 loadfile 直接报 "Expected '=' and a value" 而失败。
    // 所以在 FILE_LOADED 之后用 audio-add 单独挂（单参数，逗号安全）。
    QString pendingAudioUrl_;

    // 自定义流回调（mediahub-trt://）
    void* streamCookie_ = nullptr;
    StreamReadFn streamReadFn_ = nullptr;
    StreamCloseFn streamCloseFn_ = nullptr;
};
