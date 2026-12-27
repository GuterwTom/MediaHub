
#pragma once

// 窗口画面捕获（Windows.Graphics.Capture）。
//
// 为什么不用 BitBlt 截屏：
//   实时增强要在网页视频上面盖一层"增强后的画面"，而截屏会把这一层也抓进去，
//   于是每帧都被重复锐化，画面迅速烂掉。WGC 抓的是「窗口自己合成出来的内容」，
//   被别的窗口（包括我们自己盖上去的那层）挡住也照样有画面，正好绕开这个坑。
//
// 输出：BGRA 转好的 RGB24 紧凑行（width*height*3，无 padding），单帧回调。

#include <QString>
#include <QRect>
#include <QSize>
#include <functional>
#include <cstdint>

#include <windows.h>

class WindowCapture
{
public:
    using FrameFn = std::function<void(const uint8_t* rgb, int width, int height)>;

    WindowCapture();
    ~WindowCapture();

    WindowCapture(const WindowCapture&) = delete;
    WindowCapture& operator=(const WindowCapture&) = delete;

    // window：被捕获的顶层窗口（这里传主窗口）。
    // cropDevice：要裁出来的区域，**相对窗口左上角**的物理像素。
    // 裁剪尺寸会被裁到偶数（rawvideo 需要）。
    bool start(HWND window, QRect cropDevice, FrameFn onFrame, QString* error = nullptr);
    void stop();
    bool isRunning() const;

    // 只挪裁剪位置、尺寸不变时用它：网页滚动、视频在页面里换位置都属于这种，
    // 不用重建 WGC 会话（重建会让 mpv 那边断流黑一下）。
    // 尺寸变了必须重新 start()：捕获项的尺寸在会话创建时就冻住了。
    // 返回 false 表示会话没在跑或新尺寸和当前帧尺寸不一致。
    bool setCrop(QRect cropDevice);

    int frameCount() const;
    // 上次收到的一帧的「整窗」尺寸（用来核对裁剪坐标系对不对）。
    QSize sourceSize() const;
    QString lastError() const;

    // 抓一帧存成 PNG（调试用：确认裁剪区到底对不对、增强结果长什么样）。
    // 会阻塞最多约 3 秒等第一帧。
    static bool grabToPng(HWND window, QRect cropDevice, const QString& path,
                          QString* error = nullptr);

    // 采样 durationMs 内的实际出帧率（帧/秒），用于决定增强层跑 30 还是 60。
    // 返回 0 表示采样失败（调用方按 30 处理）。
    static double probeArrivalFps(HWND window, QRect cropDevice, int durationMs = 600);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};
