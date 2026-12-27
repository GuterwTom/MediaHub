#pragma once

// 把「python trt_helper.py --stdout」的输出当成一路视频流交给 mpv。
//
// 为什么绕这一圈：
//   mpv 自带的 vapoursynth 滤镜需要 vs-mlrt 的 vstrt 插件，而 vs-mlrt v15.16
//   的 vstrt.dll 只导出 VapourSynthPluginInit（API 3），当前 VapourSynth R82
//   已经拒绝 API 3 插件，这条路走不通。
//   改成「外部进程放大 + mpv 自定义流」：
//     ffmpeg 解码 → TensorRT FP16 x4 → rgb24 写 stdout
//     → 这里把 stdout 的字节喂给 mpv_stream_cb（ro 流）
//     → mpv 用 rawvideo demuxer 接成 2560x1440@fps 的视频。
//   好处是 mpv 不用带 VapourSynth 也能真放大，坏处是 seek 要重开进程。

#include <QString>
#include <functional>

#include <windows.h>

class TrtStream
{
public:
    using LogFn = std::function<void(const QString&)>;

    explicit TrtStream(LogFn log = {});
    ~TrtStream();

    TrtStream(const TrtStream&) = delete;
    TrtStream& operator=(const TrtStream&) = delete;

    // 启动子进程。modelPath 是 x4 的 ONNX（RealESR-AnimeVideo-v3 之类）。
    // input 可以是本地路径，也可以是 http(s) 直链：在线源要带上 referer / cookie，
    // 这两个会原样传给助手的 ffmpeg（B 站 CDN 只认 Referer，缺了直接 403）。
    // outHeight > 0 时助手在输出前把画面缩到这个高度（宽度按比例、8 的倍数），
    // 这样「输出」下拉对 TRT 档也生效，而不是永远固定 ×4。
    bool start(const QString& inputFile, const QString& modelPath, double startSeconds,
               const QString& referer = QString(), const QString& cookie = QString(),
               int outHeight = 0);
    void stop();
    bool isRunning() const { return m_running; }

    // mpv 的 read 回调：阻塞读子进程 stdout，读到 EOF 返回 0。
    long long read(char* buf, unsigned long long nbytes);

    // 约定的协议名，mpv 侧用 "mediahub-trt://x" 打开。
    static const char* protocol() { return "mediahub-trt"; }

    // 解释器 / 助手脚本位置（可用环境变量覆盖，便于换机器）。
    static QString pythonPath();
    static QString helperPath();

private:
    void log(const QString& text);

    LogFn m_log;
    HANDLE m_readPipe = nullptr;
    HANDLE m_writePipe = nullptr;
    HANDLE m_process = nullptr;
    bool m_running = false;
};
