
#include "LiveEnhanceOverlay.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QResizeEvent>
#include <QTimer>

#include <cstring>

namespace
{
// 给覆盖层自己（以及 mpv 在里面建的子窗口）打上"鼠标穿透"，
// 这样点视频画面还是点到了下面的网页（播放/暂停、全屏按钮都还能用）。
// mpv 要求 read_fn 和 close_fn 必须同时存在，否则直接报
// "required read_fn or close_fn callbacks not set" 拒绝打开流。
// 这里的流是常驻的（覆盖层关了才停），关闭时不需要额外动作。
void closeThunk(void* /*cookie*/)
{
}

void makeClickThrough(HWND hwnd)
{
    if (!hwnd)
    {
        return;
    }

    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE,
                      ex | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);

    HWND child = nullptr;
    while ((child = FindWindowExW(hwnd, child, nullptr, nullptr)) != nullptr)
    {
        LONG_PTR cex = GetWindowLongPtrW(child, GWL_EXSTYLE);
        SetWindowLongPtrW(child, GWL_EXSTYLE,
                          cex | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
    }
}

} // namespace

LiveEnhanceOverlay::LiveEnhanceOverlay(QWidget* parent)
    : QWidget(parent)
{
    // 必须是**顶层**窗口，不能是网页控件的子窗口：
    // WGC 抓的是窗口自己合成出来的内容，子窗口会长在同一个 HWND 树里，
    // 于是"增强层"又被抓回去，每帧重复锐化、最后糊掉。
    // 做成独立顶层窗口 + 置顶 + 不抢焦点 + 鼠标穿透，位置由主窗口盯着网页视频走。
    setWindowFlags(Qt::Tool
                   | Qt::FramelessWindowHint
                   | Qt::WindowStaysOnTopHint
                   | Qt::WindowDoesNotAcceptFocus
                   | Qt::WindowTransparentForInput);
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAutoFillBackground(false);
    setStyleSheet(QStringLiteral("background: black;"));

    mpvHost_ = new QWidget(this);
    mpvHost_->setObjectName(QStringLiteral("MpvHost"));
    mpvHost_->setStyleSheet(QStringLiteral("background: black;"));
    mpvHost_->setAttribute(Qt::WA_NativeWindow);
    mpvHost_->setGeometry(rect());
    mpvHost_->hide();   // 等 startMpv() 真正起播再露出来，避免露一块黑
}

LiveEnhanceOverlay::~LiveEnhanceOverlay()
{
    stopEnhance();
}

void LiveEnhanceOverlay::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (mpvHost_)
    {
        // 渲染宿主永远跟覆盖层一样大，mpv 的 swapchain 才有正确的输出尺寸。
        mpvHost_->setGeometry(rect());
    }
}

QString LiveEnhanceOverlay::shaderRoot() const
{
    QStringList candidates;
    const QString fromEnv = qEnvironmentVariable("MEDIAHUB_SHADER_DIR");
    if (!fromEnv.isEmpty())
    {
        candidates << fromEnv;
    }

    const QString appDir = QCoreApplication::applicationDirPath();
    candidates << appDir + QStringLiteral("/shaders/anime4k");
    candidates << appDir + QStringLiteral("/assets/shaders/anime4k");

    QDir dir(appDir);
    for (int i = 0; i < 6; ++i)
    {
        candidates << dir.absolutePath() + QStringLiteral("/assets/shaders/anime4k");
        if (!dir.cdUp())
        {
            break;
        }
    }

    for (const QString& path : candidates)
    {
        if (QFileInfo::exists(path + QStringLiteral("/Anime4K_Restore_CNN_M.glsl")))
        {
            return path;
        }
    }
    return QString();
}

bool LiveEnhanceOverlay::startMpv()
{
    if (!player_.ensureLoaded())
    {
        lastError_ = QStringLiteral("加载 libmpv 失败：%1").arg(player_.lastError());
        return false;
    }

    const QStringList vos = { QStringLiteral("gpu-next"), QStringLiteral("gpu"),
                              QStringLiteral("direct3d") };
    QWidget* host = mpvHost_ ? mpvHost_ : this;
    host->setGeometry(rect());
    host->show();

    bool started = false;
    for (const QString& vo : vos)
    {
        if (player_.start(host->winId(), vo))
        {
            started = true;
            break;
        }
    }
    if (!started)
    {
        lastError_ = QStringLiteral("mpv 起不来：%1").arg(player_.lastError());
        return false;
    }

    // 只出画面：声音继续由网页里的 <video> 播，避免两路声音叠加。
    player_.requestLogMessages(QStringLiteral("info"));
    player_.setPropertyString(QStringLiteral("audio"), QStringLiteral("no"));
    player_.setPropertyString(QStringLiteral("pause"), QStringLiteral("no"));
    player_.setPropertyString(QStringLiteral("osc"), QStringLiteral("no"));
    player_.setPropertyString(QStringLiteral("input-default-bindings"), QStringLiteral("no"));
    player_.setPropertyString(QStringLiteral("keep-open"), QStringLiteral("yes"));

    // 直播型输入：不要为了缓冲牺牲延迟。
    player_.setPropertyString(QStringLiteral("cache"), QStringLiteral("no"));
    player_.setPropertyString(QStringLiteral("demuxer-readahead-secs"), QStringLiteral("0.1"));
    player_.setPropertyString(QStringLiteral("video-sync"), QStringLiteral("display-vdrop"));

    // 画质底座：和「高画质」窗口保持一致，避免两处观感不一样。
    player_.setPropertyString(QStringLiteral("scale"), QStringLiteral("lanczos"));
    player_.setPropertyString(QStringLiteral("dscale"), QStringLiteral("mitchell"));
    player_.setPropertyString(QStringLiteral("linear-downscaling"), QStringLiteral("yes"));
    player_.setPropertyString(QStringLiteral("sigmoid-upscaling"), QStringLiteral("yes"));
    player_.setPropertyString(QStringLiteral("dither-depth"), QStringLiteral("auto"));
    player_.setPropertyString(QStringLiteral("deband"), QStringLiteral("no"));
    player_.setPropertyString(QStringLiteral("sub"), QStringLiteral("no"));

    // shader 链：抓到的画面本身已经是「屏幕尺寸」的放大像素，
    // 所以只在区域不算大时再补一级 x2 CNN 放大，其余只做修线 + 收高光。
    const QString root = shaderRoot();
    if (!root.isEmpty())
    {
        QStringList chain;
        chain << QDir(root).filePath(QStringLiteral("Anime4K_Clamp_Highlights.glsl"));

        const QString restore = QDir(root).filePath(
            frameW_ <= 1280 ? QStringLiteral("Anime4K_Restore_CNN_M.glsl")
                            : QStringLiteral("Anime4K_Restore_CNN_S.glsl"));
        if (QFileInfo::exists(restore))
        {
            chain << restore;
        }

        if (frameW_ <= 1280)
        {
            const QString up = QDir(root).filePath(QStringLiteral("Anime4K_Upscale_CNN_x2_M.glsl"));
            if (QFileInfo::exists(up))
            {
                chain << up;
            }
        }

        player_.applyShaderChain(chain);
        qDebug().noquote() << "[LIVE] shader 链" << chain.join(QStringLiteral(" + "));
    }
    else
    {
        qDebug().noquote() << "[LIVE] 找不到 Anime4K shader 目录，只走 libplacebo 放大";
    }

    return true;
}

bool LiveEnhanceOverlay::startEnhance(HWND window, QRect cropDevice, double fps, QString* error)
{
    stopEnhance();

    auto fail = [this, error](const QString& text)
    {
        lastError_ = text;
        if (error)
        {
            *error = text;
        }
        qWarning().noquote() << "[LIVE]" << text;
        return false;
    };

    frameW_ = cropDevice.width() & ~1;
    frameH_ = cropDevice.height() & ~1;
    fps_ = qBound(5.0, fps, 120.0);

    if (frameW_ < 16 || frameH_ < 16)
    {
        return fail(QStringLiteral("要增强的区域太小：%1x%2").arg(frameW_).arg(frameH_));
    }

    // 先建原生窗口，mpv 才能往里嵌。
    winId();
    show();

    if (!startMpv())
    {
        return fail(lastError_);
    }

    // 注册一条只读流：mpv 的 demuxer 线程会同步调用 readThunk，
    // 没有新帧就阻塞在这里等，正好当"实时推流"用。
    if (!player_.addReadStreamProtocol(QStringLiteral("mediahub-live"), this,
                                       &LiveEnhanceOverlay::readThunk, &closeThunk))
    {
        return fail(QStringLiteral("注册实时流失败：%1").arg(player_.lastError()));
    }

    {
        QMutexLocker lock(&mutex_);
        queue_.clear();
        pending_.clear();
        pushed_ = 0;
        dropped_ = 0;
        running_ = true;
    }

    player_.playRawStream(QStringLiteral("mediahub-live://stream"), frameW_, frameH_, fps_);

    if (!capture_.start(window, cropDevice,
                        [this](const uint8_t* rgb, int w, int h) { pushFrame(rgb, w, h); },
                        error))
    {
        const QString text = capture_.lastError();
        stopEnhance();
        return fail(text.isEmpty() ? QStringLiteral("抓不到画面") : text);
    }

    // mpv 起来之后会把子窗口塞进来，等一轮事件循环再统一打穿透标记。
    QTimer::singleShot(120, this, [this]()
    {
        makeClickThrough(reinterpret_cast<HWND>(winId()));
    });

    // 统计快照：每 3 秒记一行，方便看"抓到了但没送出去"这种情况。
    // 顺带 poll 一次：MpvPlayer 只在 poll 里读事件，不 poll 就永远不会置
    // fileLoaded_，也看不到 mpv 的报错。
    // （下面这个定时器就是用来自检的。）
    auto pollTimer = new QTimer(this);
    pollTimer->setInterval(100);
    connect(pollTimer, &QTimer::timeout, this, [this]()
    {
        player_.poll();
    });
    pollTimer->start();

    for (int delay : { 3000, 6000, 9000 })
    {
        QTimer::singleShot(delay, this, [this]()
        {
            qDebug().noquote() << "[LIVE]" << statusText()
                               << "mpv 文件加载=" << player_.hasLoadedFile();
        });
    }

    qDebug().noquote() << "[LIVE] 开始：抓" << frameW_ << "x" << frameH_ << "@" << fps_ << "fps";

    // 取证用：让 mpv 自己截一张当前渲染结果。
    // 窗口里是 DXGI 交换链，外部 PrintWindow/截屏抓不到内容，只能这样验证。
    const QString shotPath = qEnvironmentVariable("MEDIAHUB_LIVE_SHOT");
    if (!shotPath.isEmpty())
    {
        QTimer::singleShot(6000, this, [this, shotPath]()
        {
            const bool okShot = player_.command({ QStringLiteral("screenshot-to-file"),
                                                  shotPath, QStringLiteral("video") });
            qDebug().noquote() << "[LIVE] 截图" << (okShot ? "已请求" : "命令失败") << shotPath;
        });
    }

    return true;
}

bool LiveEnhanceOverlay::setCaptureCrop(QRect cropDevice)
{
    if (!running_)
    {
        return false;
    }
    if ((cropDevice.width() & ~1) != frameW_ || (cropDevice.height() & ~1) != frameH_)
    {
        return false;
    }
    return capture_.setCrop(cropDevice);
}

void LiveEnhanceOverlay::stopEnhance()
{
    {
        QMutexLocker lock(&mutex_);
        running_ = false;
        queue_.clear();
        pending_.clear();
    }
    frameReady_.wakeAll();

    capture_.stop();

    if (player_.isRunning())
    {
        player_.stop();
    }
}

bool LiveEnhanceOverlay::isEnhancing() const
{
    return capture_.isRunning();
}

void LiveEnhanceOverlay::pushFrame(const uint8_t* rgb, int width, int height)
{
    if (!rgb || width != frameW_ || height != frameH_)
    {
        QMutexLocker lock(&mutex_);
        ++dropped_;
        return;
    }

    QByteArray frame(reinterpret_cast<const char*>(rgb),
                     static_cast<int>(static_cast<qint64>(frameW_) * frameH_ * 3));

    {
        QMutexLocker lock(&mutex_);
        if (!running_)
        {
            return;
        }
        // 只留两帧：宁可丢帧也不能让延迟越积越大。
        while (queue_.size() >= 2)
        {
            queue_.pop_front();
            ++dropped_;
        }
        queue_.push_back(std::move(frame));
        ++pushed_;
    }
    frameReady_.wakeOne();
}

long long LiveEnhanceOverlay::readThunk(void* cookie, char* buf, unsigned long long nbytes)
{
    auto* self = static_cast<LiveEnhanceOverlay*>(cookie);
    if (!self)
    {
        return 0;
    }
    return self->readBytes(buf, nbytes);
}

long long LiveEnhanceOverlay::readBytes(char* buf, unsigned long long nbytes)
{
    if (!buf || nbytes == 0)
    {
        return 0;
    }

    unsigned long long filled = 0;
    mutex_.lock();

    while (filled < nbytes)
    {
        if (pending_.isEmpty())
        {
            if (!queue_.empty())
            {
                pending_ = queue_.front();
                queue_.pop_front();
                continue;
            }

            if (!running_)
            {
                break;
            }

            // 没帧就等，最多 200ms 回头看一眼 running_。
            frameReady_.wait(&mutex_, 200);
            continue;
        }

        const unsigned long long take = qMin<unsigned long long>(
            nbytes - filled, static_cast<unsigned long long>(pending_.size()));
        std::memcpy(buf + filled, pending_.constData(), static_cast<size_t>(take));
        filled += take;
        pending_.remove(0, static_cast<int>(take));
    }

    mutex_.unlock();

    // 0 表示 EOF：mpv 会结束这一路流，下次重开。
    return static_cast<long long>(filled);
}

int LiveEnhanceOverlay::capturedFrames() const
{
    return capture_.frameCount();
}

qint64 LiveEnhanceOverlay::pushedFrames() const
{
    QMutexLocker lock(&mutex_);
    return pushed_;
}

qint64 LiveEnhanceOverlay::droppedFrames() const
{
    QMutexLocker lock(&mutex_);
    return dropped_;
}

bool LiveEnhanceOverlay::readyToShow() const
{
    // vo-configured 由 mpv 在输出真正建好（交换链就绪）后置 true；
    // 重启会话后它会先掉回 false，正好当"这次重建完成了没"的信号。
    return pushedFrames() > 0 && player_.getFlag(QStringLiteral("vo-configured"));
}

QImage LiveEnhanceOverlay::freezeFrame()
{
    // 只有"已经在出画面"时冻结才有意义：还没出帧时拿到的是空图，
    // 上层会退回原来的做法（直接收起覆盖层）。
    if (!running_ || !player_.isRunning() || !readyToShow())
    {
        return QImage();
    }
    return player_.screenshotRaw();
}

bool LiveEnhanceOverlay::dumpSelfToPng(const QString& path)
{
    const double dpr = devicePixelRatioF();
    const QRect rect(0, 0, qRound(width() * dpr), qRound(height() * dpr));

    QString error;
    const bool ok = WindowCapture::grabToPng(reinterpret_cast<HWND>(winId()), rect, path, &error);
    qDebug().noquote() << "[LIVE] 抓覆盖层本身" << (ok ? "成功" : "失败") << path << error;
    return ok;
}

QString LiveEnhanceOverlay::statusText() const
{
    return QStringLiteral("%1x%2 @ %3fps · 抓 %4 帧 · 送 %5 · 丢 %6")
        .arg(frameW_)
        .arg(frameH_)
        .arg(fps_, 0, 'f', 0)
        .arg(capture_.frameCount())
        .arg(pushedFrames())
        .arg(droppedFrames());
}
