
#pragma once

// 网页视频「就地画质增强」覆盖层。
//
// 用途：YouTube / 抖音 / 爱奇艺这类用 MSE + DRM 的站点，抓不到能交给 mpv 的直链。
// 它们唯一能被增强的前提是「不解码、直接拿画面」：
//   1. WindowCapture 用 WGC 抓窗口内容（不受遮挡影响）；
//   2. 裁出网页视频所在的那块矩形，按帧塞进一条 rawvideo 管道；
//   3. 内嵌一个独立的 mpv 实例，走 libplacebo + Anime4K 把帧画出来；
//   4. 这层窗口盖在网页视频原位，鼠标事件穿透，声音仍由网页播。
//
// 与「⛶ 高画质」的区别：那条路要直链、无重编码、画质最好；
// 这条路只适合拿不到直链的站点，画质提升来自 shader，代价是一层抓帧延迟。

#include <QWidget>
#include <QString>
#include <QRect>
#include <QByteArray>
#include <QImage>
#include <QMutex>
#include <QWaitCondition>

#include <deque>

#include "WindowCapture.h"
#include "../Player/MpvPlayer.h"

class LiveEnhanceOverlay : public QWidget
{
public:
    explicit LiveEnhanceOverlay(QWidget* parent = nullptr);
    ~LiveEnhanceOverlay() override;

    // window：要抓的顶层窗口；cropDevice：相对窗口左上角的物理像素裁剪区。
    bool startEnhance(HWND window, QRect cropDevice, double fps, QString* error = nullptr);
    void stopEnhance();
    bool isEnhancing() const;

    // 画面尺寸没变、只是抓取位置要挪（网页滚动、页面里换了布局）：
    // 直接改裁剪区，不重启 mpv，也不会黑一下。
    // 返回 false 表示尺寸和当前帧不一致，调用方得用 startEnhance() 重启。
    bool setCaptureCrop(QRect cropDevice);

    int capturedFrames() const;
    qint64 pushedFrames() const;
    qint64 droppedFrames() const;
    // 现在显示出去会不会是一块黑：要管道里有帧，并且 mpv 的 vo 已经把输出配置好。
    // 只判帧数不够——帧塞进管道了、交换链还没建好，露出来照样是黑的。
    bool readyToShow() const;
    QString statusText() const;

    // 取 mpv 当前正在显示的那一帧（增强后的画面，RGB）。
    // 重启会话前调一次，把这一帧贴到屏幕上顶住那 200~300ms，
    // 用户就不会看到"闪回网页原画"。拿不到时返回空图。
    QImage freezeFrame();

    // 调试用：把覆盖层自己这一块的画面抓成 PNG。
    // （覆盖层是顶层窗口，可以单独用 WGC 抓，用来确认"屏幕上到底有没有画出来"）
    bool dumpSelfToPng(const QString& path);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    static long long readThunk(void* cookie, char* buf, unsigned long long nbytes);
    long long readBytes(char* buf, unsigned long long nbytes);
    void pushFrame(const uint8_t* rgb, int width, int height);
    QString shaderRoot() const;
    bool startMpv();

    // mpv 不能直接嵌在"鼠标穿透 + 置顶 Tool"这个顶层窗上：那种窗带 WS_EX_TRANSPARENT /
    // LAYERED，D3D 交换链建不起来，整块就是黑的（日志里 Failed to query swap chain's
    // output information）。所以中间垫一个干净的普通子窗口当渲染宿主。
    QWidget* mpvHost_ = nullptr;

    MpvPlayer player_;
    WindowCapture capture_;

    int frameW_ = 0;
    int frameH_ = 0;
    double fps_ = 30.0;

    mutable QMutex mutex_;
    QWaitCondition frameReady_;
    std::deque<QByteArray> queue_;
    QByteArray pending_;          // 当前正在被 mpv 读走的那一帧的剩余部分
    bool running_ = false;

    qint64 pushed_ = 0;
    qint64 dropped_ = 0;
    QString lastError_;
};
