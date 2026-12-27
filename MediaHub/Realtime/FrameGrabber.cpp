
#include "FrameGrabber.h"

#include "../Browser/WebViewWidget.h"

#include <QByteArray>
#include <QBuffer>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringLiteral>

namespace
{
    // 页面侧脚本：
    //   1. 装上 message 监听，宿主机发 "grab" 时抓一帧；
    //   2. 抓帧用 drawImage + canvas.toBlob('image/jpeg', 0.85)；
    //   3. 把 Blob 转成 base64 发回宿主。
    //
    // 为什么是 JPEG 而不是原始像素：
    //   1280x720 的 RGBA 是 3.7 MB/帧，30fps 就是 110 MB/s 的进程间拷贝。
    //   720p JPEG(q85) 约 100 KB，传输开销可以忽略；AI 超分只看亮度结构，
    //   JPEG 的块效应在 4 倍超分后基本看不出来。
    //
    // 为什么不用 requestVideoFrameCallback：
    //   本项目的 WebView2 里它对正在正常播放的 video 元素完全不回调
    //   （实测 video readyState=4、currentTime 在走，但回调 0 次）。
    //   所以这里由宿主定时驱动，页面只负责"给我当前这一帧"。
    QString buildPageScript()
    {
        return QStringLiteral(R"JS(
// mh-script: mhgrab
(() => {
    if (window.__mhGrab && window.__mhGrab.installed) { return "already"; }

    const g = {
        installed: true,
        seq: 0,
        busy: false,
        quality: 0.85,
        canvas: null,
        ctx: null,

        // ---- 增强画面叠加层 ----
        // 一个覆盖在 video 上方的 <canvas>，用来显示 AI 增强后的帧。
        // 用 position:fixed + 跟随 video 的 getBoundingClientRect 保持位置一致，
        // 这样能适配各种网站对 video 的排版（flex/grid/绝对定位）。
        overlay: null,
        overlayCtx: null,
        overlayVideo: null,
        overlayActive: false,
        overlayHasFrame: false,
        overlayHoverControls: false,

        ensureOverlay(video) {
            if (!g.overlay) {
                const c = document.createElement("canvas");
                c.id = "__mhEnhancedOverlay";
                c.style.position = "fixed";
                c.style.pointerEvents = "none";
                c.style.zIndex = "2147483647";
                c.style.display = "none";
                c.style.objectFit = "contain";
                document.documentElement.appendChild(c);
                g.overlay = c;
                g.overlayCtx = c.getContext("2d");
            }
            if (g.overlay.parentNode !== document.documentElement) {
                document.documentElement.appendChild(g.overlay);
            }
            g.overlayVideo = video;
            return g.overlay;
        },

        syncOverlayRect() {
            if (!g.overlay || !g.overlayVideo) { return; }
            const r = g.overlayVideo.getBoundingClientRect();
            const st = g.overlay.style;
            st.left = r.left + "px";
            st.top = r.top + "px";
            st.width = r.width + "px";
            st.height = r.height + "px";
        },

        // 鼠标移到视频底部原生控件那条带上时，临时收起叠加层，
        // 否则画布会把进度条/播放按钮整个盖住，用户没法暂停和拖动。
        isOverControls(e) {
            if (!g.overlayVideo) { return false; }
            const r = g.overlayVideo.getBoundingClientRect();
            if (r.width <= 0 || r.height <= 0) { return false; }
            const band = Math.min(72, r.height * 0.3);
            return e.clientX >= r.left && e.clientX <= r.right &&
                   e.clientY >= r.bottom - band && e.clientY <= r.bottom;
        },

        refreshOverlayVisibility() {
            if (!g.overlay || !g.overlayActive) { return; }
            const show = g.overlayHasFrame && !g.overlayHoverControls;
            g.overlay.style.visibility = show ? "visible" : "hidden";
        },

        showEnhanced(b64) {
            if (!g.overlayActive) { return; }
            const video = g.overlayVideo || g.pickVideo();
            if (!video) { return; }
            g.ensureOverlay(video);
            g.syncOverlayRect();
            g.overlay.style.display = "block";

            const img = new Image();
            img.onload = () => {
                if (!g.overlayActive) { return; }
                try {
                    g.overlay.width = img.naturalWidth;
                    g.overlay.height = img.naturalHeight;
                    g.overlayCtx.drawImage(img, 0, 0);
                    // enableOverlay() 为了不闪白先把画布设成 hidden，
                    // 必须在第一帧真正画上去之后再显形，否则叠加层永远不可见。
                    g.overlayHasFrame = true;
                    g.refreshOverlayVisibility();
                } catch (e) { /* 忽略单帧绘制异常 */ }
            };
            img.src = "data:image/jpeg;base64," + b64;
        },

        enableOverlay() {
            g.overlayActive = true;
            g.overlayHasFrame = false;
            g.overlayHoverControls = false;
            const v = g.pickVideo();
            if (v) {
                g.ensureOverlay(v);
                g.syncOverlayRect();
                g.overlay.style.display = "block";
                g.overlay.style.visibility = "hidden";
            }
            if (!g._overlayTimer) {
                g._overlayTimer = setInterval(() => {
                    if (g.overlayActive) { g.syncOverlayRect(); }
                }, 100);
            }
            if (!g._onScroll) {
                g._onScroll = () => { if (g.overlayActive) { g.syncOverlayRect(); } };
                window.addEventListener("scroll", g._onScroll, true);
                window.addEventListener("resize", g._onScroll, true);
            }
            if (!g._onMouseMove) {
                g._onMouseMove = (e) => {
                    if (!g.overlayActive) { return; }
                    g.overlayHoverControls = g.isOverControls(e);
                    g.refreshOverlayVisibility();
                };
                document.addEventListener("mousemove", g._onMouseMove, true);
            }
            return true;
        },

        disableOverlay() {
            g.overlayActive = false;
            g.overlayHasFrame = false;
            g.overlayHoverControls = false;
            if (g.overlay) { g.overlay.style.display = "none"; }
            if (g._overlayTimer) {
                clearInterval(g._overlayTimer);
                g._overlayTimer = null;
            }
            if (g._onScroll) {
                window.removeEventListener("scroll", g._onScroll, true);
                window.removeEventListener("resize", g._onScroll, true);
                g._onScroll = null;
            }
            if (g._onMouseMove) {
                document.removeEventListener("mousemove", g._onMouseMove, true);
                g._onMouseMove = null;
            }
            g.overlayVideo = null;
            return true;
        },

        pickVideo() {
            const videos = Array.from(document.querySelectorAll("video"));
            let best = null;
            for (const v of videos) {
                if (v.videoWidth > 0 && v.videoHeight > 0) {
                    if (!best) { best = v; continue; }
                    if (!v.paused && best.paused) { best = v; }
                }
            }
            return best;
        },

        post(obj) {
            try { window.chrome.webview.postMessage(JSON.stringify(obj)); }
            catch (e) {
                // 通道不可用；记一下，让下一次请求时能看到。
                window.__mhPostError = String(e);
            }
        },

        ensureCanvas(w, h) {
            if (!g.canvas || g.canvas.width !== w || g.canvas.height !== h) {
                g.canvas = document.createElement("canvas");
                g.canvas.width = w;
                g.canvas.height = h;
                g.ctx = g.canvas.getContext("2d", { alpha: false, willReadFrequently: false });
            }
            return g.ctx;
        },

        grab() {
            if (g.busy) { return; }
            const video = g.pickVideo();
            if (!video) {
                g.post({ kind: "error", message: "页面里没有正在播放的 video 元素" });
                return;
            }

            const w = video.videoWidth;
            const h = video.videoHeight;
            if (w === 0 || h === 0) {
                g.post({ kind: "error", message: "视频还没有解码出画面" });
                return;
            }

            const ctx = g.ensureCanvas(w, h);
            if (!ctx) {
                g.post({ kind: "error", message: "拿不到 2d context" });
                return;
            }

            const t0 = performance.now();
            g.busy = true;
            const seq = ++g.seq;

            try {
                ctx.drawImage(video, 0, 0, w, h);
            } catch (e) {
                g.busy = false;
                g.post({ kind: "error", message: "drawImage 失败: " + String(e) });
                return;
            }
            const tDraw = performance.now();

            // toBlob 是异步的，但比同步的 getImageData + base64 省很多内存带宽。
            // 注意：file:// 页面里 canvas 画本地视频会被标记为 tainted，
            // toBlob/getImageData 会同步抛 SecurityError，必须包 try，
            // 否则异常会让 busy 永远为 true，后面的请求全部被挡住（一帧都回不来）。
            try {
            g.canvas.toBlob((blob) => {
                if (!blob) {
                    g.busy = false;
                    g.post({ kind: "error", message: "toBlob 返回空" });
                    return;
                }
                const tEncode = performance.now();
                const reader = new FileReader();
                reader.onload = () => {
                    try {
                        const dataUrl = String(reader.result || "");
                        const comma = dataUrl.indexOf(",");
                        const b64 = comma >= 0 ? dataUrl.substring(comma + 1) : dataUrl;
                        const tRead = performance.now();
                        g.post({
                            kind: "jpeg",
                            seq: seq,
                            w: w,
                            h: h,
                            bytes: blob.size,
                            drawMs: tDraw - t0,
                            encodeMs: tEncode - tDraw,
                            readMs: tRead - tEncode,
                            totalMs: tRead - t0,
                            b64: b64
                        });
                    } catch (e) {
                        g.post({ kind: "error", message: "FileReader 失败: " + String(e) });
                    }
                    g.busy = false;
                };
                reader.onerror = () => {
                    g.busy = false;
                    g.post({ kind: "error", message: "读取 Blob 失败" });
                };
                reader.readAsDataURL(blob);
            }, "image/jpeg", g.quality);
            } catch (e) {
                g.busy = false;
                g.post({ kind: "error", message: "toBlob 抛异常（可能是 file:// 视频导致 canvas 被 taint）: " + String(e) });
            }
        },

        // 彻底卸载：移除消息监听、清掉叠加层和定时器。
        // 只改 installed 标记是不够的，监听器还在页面上就会继续吃 grab。
        dispose() {
            try {
                if (g._onMessage) {
                    window.chrome.webview.removeEventListener("message", g._onMessage);
                    g._onMessage = null;
                }
            } catch (e) { /* 通道已销毁时忽略 */ }
            try { g.disableOverlay(); } catch (e) { /* 忽略 */ }
            if (g._overlayTimer) { clearInterval(g._overlayTimer); g._overlayTimer = null; }
            if (g._onScroll) {
                window.removeEventListener("scroll", g._onScroll, true);
                window.removeEventListener("resize", g._onScroll, true);
                g._onScroll = null;
            }
            if (g._onMouseMove) {
                document.removeEventListener("mousemove", g._onMouseMove, true);
                g._onMouseMove = null;
            }
            if (g.overlay && g.overlay.parentNode) {
                g.overlay.parentNode.removeChild(g.overlay);
            }
            g.overlay = null;
            g.overlayCtx = null;
            g.canvas = null;
            g.ctx = null;
            g.busy = false;
            g.installed = false;
            if (window.__mhGrab === g) { window.__mhGrab = null; }
        },

        handle(event) {
            const msg = event && event.data;

            // 增强后的帧回显到网页：{kind:"enhanced", b64:"..."}
            if (msg && typeof msg === "object" && msg.kind === "enhanced") {
                g.showEnhanced(msg.b64 || "");
                return;
            }
            if (msg && typeof msg === "object" && msg.cmd === "overlay") {
                if (msg.enabled) { g.enableOverlay(); } else { g.disableOverlay(); }
                return;
            }

            if (msg === "grab") { g.grab(); return; }
            if (msg && msg.cmd === "quality") {
                const q = Number(msg.value);
                if (q > 0.3 && q <= 1) { g.quality = q; }
                return;
            }
            if (msg === "info") {
                const videos = Array.from(document.querySelectorAll("video"));
                const playing = videos.filter(v => !v.paused && !v.ended).length;
                const v = g.pickVideo();
                g.post({
                    kind: "info",
                    videos: videos.length,
                    playing: playing,
                    w: v ? v.videoWidth : 0,
                    h: v ? v.videoHeight : 0
                });
            }
        }
    };

    window.__mhGrab = g;
    try {
        // 把监听函数挂在 g 上，卸载时才能精确移除。
        // 以前 stop() 只是把 installed 置成 false，监听器还留在页面上，
        // 于是每"开始/停止"一次就多一个监听器，一次 grab 会被回好几帧，
        // 统计里就会出现"收到帧数 > 请求帧数"、帧率虚高的怪现象。
        g._onMessage = (e) => g.handle(e);
        window.chrome.webview.addEventListener("message", g._onMessage);
    } catch (e) {
        return "no-webview-channel";
    }
    return "ok";
})()
)JS");
    }

    int extractInt(const QJsonObject& obj, const char* key, int fallback = 0)
    {
        return obj.value(QLatin1String(key)).toInt(fallback);
    }

    double extractDouble(const QJsonObject& obj, const char* key, double fallback = 0.0)
    {
        return obj.value(QLatin1String(key)).toDouble(fallback);
    }
}

FrameGrabber::FrameGrabber(WebViewWidget* view,
                           int fps,
                           FrameCallback onFrame,
                           LogCallback onLog)
    : view_(view)
    , onFrame_(std::move(onFrame))
    , onLog_(std::move(onLog))
    , fps_(qBound(1, fps, 120))
{
    ticker_.setTimerType(Qt::PreciseTimer);
    ticker_.setInterval(1000 / fps_);

    // 定时器主线程驱动：按 fps 向页面要一帧。
    QObject::connect(&ticker_, &QTimer::timeout, [this]()
    {
        requestFrame();
    });
}

FrameGrabber::~FrameGrabber()
{
    stop();
}

QString FrameGrabber::pageScript()
{
    return buildPageScript();
}

bool FrameGrabber::start()
{
    if (!view_)
    {
        if (onLog_) onLog_(QStringLiteral("取帧失败：没有可用的网页标签"));
        return false;
    }

    if (running_)
    {
        return true;
    }

    const QString script = buildPageScript();

    bool installed = false;
    view_->addDocumentScript(script, &installed);

    if (!installed)
    {
        if (onLog_) onLog_(QStringLiteral("取帧失败：无法在页面里安装取帧脚本"));
        return false;
    }

    // 已经在跑的页面（脚本之前注入过）也要重新执行一次，
    // 否则当前这次导航可能还没装上监听。
    view_->executeScript(script, nullptr);

    // 开启网页内的增强画面叠加层（幂等）。
    overlayEnabled_ = false;
    setOverlayEnabled(true);

    running_ = true;
    waitingForFrame_ = false;
    reportedSecurityError_ = false;
    requested_ = 0;
    received_ = 0;
    dropped_ = 0;
    duplicate_ = 0;
    lastAcceptedSeq_ = 0;
    runTimer_.start();
    lastLatencyMs_ = 0.0;
    averageLatencyMs_ = 0.0;

    // 页面→宿主的 WebMessage 回调。用 this 捕获没有悬垂风险：
    // 析构时会 stop()，而 stop() 里会清掉这条回调。
    if (view_)
    {
        view_->setWebMessageCallback(
            [this](const QString& message) { handleMessage(message); });
    }

    ticker_.start();

    if (onLog_)
    {
        onLog_(QStringLiteral("已开始取帧（目标 %1 fps）").arg(fps_));
    }

    return true;
}

void FrameGrabber::stop()
{
    ticker_.stop();

    if (!running_)
    {
        return;
    }

    running_ = false;
    waitingForFrame_ = false;

    if (view_)
    {
        // 先关闭页面里的增强画面叠加层，再断开回调。
        view_->postWebMessage(
            QStringLiteral("{\"cmd\":\"overlay\",\"enabled\":false}"));
        overlayEnabled_ = false;

        // 先断开回调，再卸脚本，避免卸载过程中的页面消息打到已停用的对象。
        view_->setWebMessageCallback(nullptr);
        view_->executeScript(
            QStringLiteral("window.__mhGrab && window.__mhGrab.dispose && window.__mhGrab.dispose();"),
            nullptr);
        view_->removeDocumentScript(QStringLiteral("mhgrab"));
    }

    if (onLog_)
    {
        onLog_(QStringLiteral("已停止取帧（收到 %1 帧）").arg(received_));
    }
}

void FrameGrabber::setFps(int fps)
{
    fps_ = qBound(1, fps, 120);
    ticker_.setInterval(1000 / fps_);
}

void FrameGrabber::pushEnhancedFrame(const QImage& enhanced)
{
    if (!view_ || enhanced.isNull())
    {
        return;
    }

    // 先把页面叠加层打开（幂等），再推这一帧。
    setOverlayEnabled(true);

    // 把增强后的帧编码成 JPEG 推回页面，由页面叠加层画在 video 上方。
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    enhanced.save(&buffer, "JPG", 90);
    buffer.close();

    if (jpeg.isEmpty())
    {
        return;
    }

    const QByteArray b64 = jpeg.toBase64();

    // 拼成一条 WebMessage JSON：{"kind":"enhanced","b64":"..."}
    view_->postWebMessage(
        QStringLiteral("{\"kind\":\"enhanced\",\"b64\":\"%1\"}")
            .arg(QString::fromLatin1(b64)));
}

void FrameGrabber::setOverlayEnabled(bool enabled)
{
    if (!view_)
    {
        return;
    }

    if (enabled == overlayEnabled_)
    {
        return;
    }

    overlayEnabled_ = enabled;

    view_->postWebMessage(
        enabled
            ? QStringLiteral("{\"cmd\":\"overlay\",\"enabled\":true}")
            : QStringLiteral("{\"cmd\":\"overlay\",\"enabled\":false}"));
}

QString FrameGrabber::statisticsText() const
{
    // 实际帧率 = 真正收到的帧 / 真实经过的时间。
    // 旧写法是"收到 / 请求 × 目标帧率"，一旦出现重复回包或请求被丢弃，
    // 算出来会比物理上限还高（实测出现过 42 fps 这种不可能的数字）。
    const double seconds = runTimer_.isValid()
        ? static_cast<double>(runTimer_.elapsed()) / 1000.0
        : 0.0;
    const double effective = (seconds > 0.5 && received_ > 0)
        ? static_cast<double>(received_) / seconds
        : 0.0;

    QString text = QStringLiteral("请求 %1 帧 / 收到 %2 帧 / 平均 %3 ms / 实际约 %4 fps")
        .arg(requested_)
        .arg(received_)
        .arg(averageLatencyMs_, 0, 'f', 1)
        .arg(effective, 0, 'f', 1);

    if (duplicate_ > 0)
    {
        text += QStringLiteral("（重复回包 %1 帧已丢弃）").arg(duplicate_);
    }
    return text;
}

void FrameGrabber::requestFrame()
{
    if (!running_ || !view_)
    {
        return;
    }

    // 上一帧还没回来就跳过这一次，避免请求堆积。
    if (waitingForFrame_)
    {
        ++dropped_;
        return;
    }

    ++requested_;
    waitingForFrame_ = true;

    view_->postWebMessage("grab");
}

void FrameGrabber::postCommand(const QString& command)
{
    if (view_)
    {
        view_->postWebMessage(command);
    }
}

void FrameGrabber::handleMessage(const QString& message)
{
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(message.toUtf8(), &parseError);

    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        if (onLog_) onLog_(QStringLiteral("取帧消息解析失败：%1").arg(message.left(120)));
        return;
    }

    const QJsonObject obj = doc.object();
    const QString kind = obj.value(QStringLiteral("kind")).toString();

    if (kind == QLatin1String("error"))
    {
        waitingForFrame_ = false;

        const QString errorDetail = obj.value(QStringLiteral("message")).toString();

        // 页面是 file:// 时 canvas 会被 taint，toBlob 每次都会抛同一个错误，
        // 只提示一次，避免把日志刷爆。
        if (errorDetail.contains(QLatin1String("SecurityError")))
        {
            if (reportedSecurityError_)
            {
                return;
            }

            reportedSecurityError_ = true;

            if (onLog_)
            {
                onLog_(QStringLiteral(
                    "取帧失败：页面里的 canvas 被浏览器标记为 taint，无法导出画面。"
                    "这是 file:// 本地页面的安全限制，网站（http/https）不受影响。"));
            }

            return;
        }

        if (onLog_) onLog_(errorDetail);
        return;
    }

    if (kind == QLatin1String("info"))
    {
        // 页面侧自报的诊断信息（例如收到 grab 请求）。
        if (onLog_)
        {
            onLog_(QStringLiteral("取帧信息：%1")
                .arg(obj.value(QStringLiteral("note")).toString()));
        }
        return;
    }

    if (kind != QLatin1String("jpeg"))
    {
        return;
    }

    // 去重：页面用自增 seq 标记每一帧。
    // 如果这一帧的序号不比上一帧新，说明是重复回包（旧监听器没卸干净时会出现），
    // 直接丢掉，既不重复解码，也不让"收到帧数"虚高。
    const qint64 seq = obj.value(QStringLiteral("seq")).toVariant().toLongLong();
    if (seq > 0 && seq <= lastAcceptedSeq_)
    {
        ++duplicate_;
        return;
    }
    lastAcceptedSeq_ = seq;

    const QByteArray jpeg = QByteArray::fromBase64(
        obj.value(QStringLiteral("b64")).toString().toLatin1());

    if (jpeg.isEmpty())
    {
        waitingForFrame_ = false;
        return;
    }

    QImage frame;
    if (!frame.loadFromData(jpeg, "JPG"))
    {
        waitingForFrame_ = false;
        ++dropped_;
        return;
    }

    waitingForFrame_ = false;
    ++received_;

    noteFrame(frame, extractDouble(obj, "totalMs", 0.0));

    if (onFrame_)
    {
        onFrame_(frame);
    }
}

void FrameGrabber::noteFrame(const QImage& frame, double latencyMs)
{
    lastWidth_ = frame.width();
    lastHeight_ = frame.height();

    lastLatencyMs_ = latencyMs;

    // 指数滑动平均，避免单帧抖动让数字乱跳。
    if (averageLatencyMs_ <= 0.0)
    {
        averageLatencyMs_ = latencyMs;
    }
    else
    {
        averageLatencyMs_ = averageLatencyMs_ * 0.85 + latencyMs * 0.15;
    }
}
