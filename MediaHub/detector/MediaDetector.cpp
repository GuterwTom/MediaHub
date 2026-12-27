#include "MediaDetector.h"

#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonValue>
#include <QJsonParseError>
#include <QJsonObject>
#include <QVariant>

QString MediaDetector::detectionScript()
{
    return QStringLiteral(R"JS(
(() => {
    const result = {
        pageTitle: document.title || "",
        currentUrl: location.href,

        videoCount: 0,
        playingVideoCount: 0,

        hasVideo: false,
        hasVideoMetadata: false,
        hasLiveEvidence: false,

        isPlaying: false,
        isPaused: false,

        duration: 0,
        videoWidth: 0,
        videoHeight: 0,

        status: "检测完成",
        reason: ""
    };

    try {
        // 获取当前页面中的 video 元素。
        const videos = Array.from(document.querySelectorAll("video"));

        result.videoCount = videos.length;
        result.hasVideo = videos.length > 0;

        let playingCount = 0;
        let hasInfiniteDuration = false;
        let hasFiniteDuration = false;

        for (const video of videos) {
            if (!video.paused && !video.ended && video.readyState >= 2) {
                playingCount++;
            }

            if (video.duration === Infinity) {
                hasInfiniteDuration = true;
            }

            if (Number.isFinite(video.duration) && video.duration > 0) {
                hasFiniteDuration = true;
            }

            // 记录第一个有效视频的基本状态。
            if (result.videoWidth === 0 && video.videoWidth > 0) {
                result.videoWidth = video.videoWidth;
                result.videoHeight = video.videoHeight;

                result.isPlaying =
                    !video.paused && !video.ended;

                result.isPaused = video.paused;

                if (Number.isFinite(video.duration)) {
                    result.duration = video.duration;
                }
            }
        }

        result.playingVideoCount = playingCount;

        if (playingCount > 0) {
            result.isPlaying = true;
            result.isPaused = false;
        }

        // 检查 Open Graph 视频元数据。
        const ogVideo = document.querySelector(
            'meta[property="og:video"],' +
            'meta[property="og:video:url"],' +
            'meta[name="twitter:player"]'
        );

        // 检查 video 相关结构化数据。
        let hasVideoObject = false;
        let hasBroadcastEvent = false;

        const jsonLdScripts = document.querySelectorAll(
            'script[type="application/ld+json"]'
        );

        function inspectSchema(value) {
            if (!value)
                return;

            if (Array.isArray(value)) {
                value.forEach(inspectSchema);
                return;
            }

            if (typeof value !== "object")
                return;

            const type = value["@type"];

            if (type === "VideoObject" ||
                (Array.isArray(type) && type.includes("VideoObject"))) {
                hasVideoObject = true;
            }

            if (type === "BroadcastEvent" ||
                (Array.isArray(type) && type.includes("BroadcastEvent"))) {
                hasBroadcastEvent = true;
            }

            if (value["@graph"]) {
                inspectSchema(value["@graph"]);
            }

            if (value.itemListElement) {
                inspectSchema(value.itemListElement);
            }
        }

        for (const script of jsonLdScripts) {
            try {
                inspectSchema(JSON.parse(script.textContent));
            } catch (_) {
                // 忽略格式错误的 JSON-LD。
            }
        }

        result.hasVideoMetadata =
            !!ogVideo || hasVideoObject;

        // 直播判断需要视频元素或视频元数据作为前提。
        // Infinity 时长是常见直播特征，但不是绝对证据。
        const hasMediaContent =
            result.hasVideo || result.hasVideoMetadata;

        result.hasLiveEvidence =
            hasMediaContent &&
            (hasInfiniteDuration || hasBroadcastEvent);

        if (result.hasLiveEvidence) {
            result.reason = hasBroadcastEvent
                ? "发现 BroadcastEvent 直播结构化数据"
                : "视频时长为 Infinity，符合常见直播特征";
        }
        else if (result.hasVideo || result.hasVideoMetadata) {
            if (hasFiniteDuration) {
                result.reason = "发现具有有限时长的视频";
            } else {
                result.reason = "发现视频元素或视频元数据，尚无明确直播证据";
            }
        }
        else {
            result.reason = "没有发现 video 元素或常见视频元数据";
        }

        return result;
    }
    catch (error) {
        result.status = "检测异常";
        result.reason = String(error);
        return result;
    }
})()
)JS");
}

QString MediaDetector::liveFrameProbeScript()
{
    // 这段脚本在页面里执行，测量「把视频当前帧读出来」的真实开销。
    // 结果用于决定实时增强的技术路线，不参与正式功能。
    return QStringLiteral(R"JS(
(() => {
    "use strict";

    function pickVideo() {
        const videos = Array.from(document.querySelectorAll("video"));
        for (const v of videos) {
            if (!v.paused && !v.ended && v.videoWidth > 0) return v;
        }
        for (const v of videos) {
            if (v.videoWidth > 0) return v;
        }
        return null;
    }

    function measureOneFrame(video) {
        const start = performance.now();
        const vw = video.videoWidth;
        const vh = video.videoHeight;
        if (vw === 0 || vh === 0) {
            return { ok: false, reason: "视频尺寸为 0" };
        }

        let canvas = video._mhProbeCanvas;
        let ctx = video._mhProbeCtx;
        if (!canvas || canvas.width !== vw || canvas.height !== vh) {
            canvas = new OffscreenCanvas(vw, vh);
            ctx = canvas.getContext("2d", {
                alpha: false,
                desynchronized: true,
                willReadFrequently: true
            });
            video._mhProbeCanvas = canvas;
            video._mhProbeCtx = ctx;
        }

        ctx.drawImage(video, 0, 0, vw, vh);
        const afterDraw = performance.now();

        const imageData = ctx.getImageData(0, 0, vw, vh);
        const afterRead = performance.now();

        const d = imageData.data;
        let checksum = 0;
        const totalPixels = vw * vh;
        const step = Math.max(1, Math.floor(totalPixels / 1000));
        for (let i = 0; i < totalPixels; i += step) {
            const p = i * 4;
            checksum = (checksum + d[p] + d[p + 1] + d[p + 2]) % 65536;
        }
        const afterChecksum = performance.now();

        return {
            ok: true,
            width: vw,
            height: vh,
            drawMs: afterDraw - start,
            readMs: afterRead - afterDraw,
            checksumMs: afterChecksum - afterRead,
            totalMs: afterChecksum - start,
            checksum: checksum,
            bytes: imageData.data.length
        };
    }

    function stats(values) {
        if (values.length === 0) return { count: 0, min: 0, max: 0, avg: 0, p50: 0, p90: 0 };
        const sorted = values.slice().sort((a, b) => a - b);
        let sum = 0;
        for (const v of values) sum += v;
        return {
            count: values.length,
            min: sorted[0],
            max: sorted[sorted.length - 1],
            avg: sum / values.length,
            p50: sorted[Math.floor(sorted.length * 0.5)],
            p90: sorted[Math.floor(sorted.length * 0.9)]
        };
    }

    return new Promise((resolve) => {
        const video = pickVideo();
        if (!video) {
            resolve({
                ok: false,
                reason: "页面上没有找到 video 元素",
                videoCount: document.querySelectorAll("video").length
            });
            return;
        }

        const hasRVFC = typeof video.requestVideoFrameCallback === "function";
        if (!hasRVFC) {
            const r = measureOneFrame(video);
            resolve({
                ok: r.ok,
                mode: "synchronous",
                hasRVFC: false,
                samples: r.ok ? [r] : [],
                reason: r.ok ? "" : r.reason
            });
            return;
        }

        const samples = [];
        const delays = [];
        let lastTime = 0;
        const target = 30;
        const deadline = performance.now() + 12000;

        function finish() {
            const okSamples = samples.filter(s => s.ok);
            let fps = 0;
            if (delays.length > 5) {
                const sd = delays.slice().sort((a, b) => a - b);
                const med = sd[Math.floor(sd.length / 2)];
                if (med > 0) fps = 1000 / med;
            }
            resolve({
                ok: okSamples.length > 0,
                mode: "requestVideoFrameCallback",
                hasRVFC: true,
                videoCount: document.querySelectorAll("video").length,
                width: okSamples.length ? okSamples[0].width : 0,
                height: okSamples.length ? okSamples[0].height : 0,
                bytesPerFrame: okSamples.length ? okSamples[0].bytes : 0,
                estimatedFps: fps,
                samples: okSamples.length,
                total: stats(okSamples.map(s => s.totalMs)),
                read: stats(okSamples.map(s => s.readMs)),
                draw: stats(okSamples.map(s => s.drawMs)),
                checksums: okSamples.slice(0, 5).map(s => s.checksum)
            });
        }

        function onFrame(now, metadata) {
            if (lastTime > 0) delays.push(now - lastTime);
            lastTime = now;

            const r = measureOneFrame(video);
            if (r.ok) {
                r.mediaTime = metadata.mediaTime;
                r.presentedFrames = metadata.presentedFrames;
                samples.push(r);
            }

            if (samples.length < target && performance.now() < deadline) {
                video.requestVideoFrameCallback(onFrame);
            } else {
                finish();
            }
        }

        video.requestVideoFrameCallback(onFrame);
        setTimeout(() => { if (samples.length < target) finish(); }, 12000);
    });
})()
)JS");
}

MediaInfo MediaDetector::parseResult(const QString& result)
{
    MediaInfo info;

    if (result.isEmpty()) {
        info.status = QStringLiteral("检测结果为空");
        return info;
    }

    QJsonParseError error;
    const QJsonDocument document =
        QJsonDocument::fromJson(result.toUtf8(), &error);

    if (error.error != QJsonParseError::NoError) {
        info.status = QStringLiteral("JSON 解析失败");
        info.reason = error.errorString();
        return info;
    }

    if (!document.isObject()) {
        info.status = QStringLiteral("检测结果格式不正确");
        return info;
    }

    return parseObject(document.object());
}

MediaInfo MediaDetector::parseObject(const QJsonObject& object)
{
    MediaInfo info;

    info.pageTitle = object.value("pageTitle").toString();
    info.currentUrl = object.value("currentUrl").toString();

    info.videoCount = object.value("videoCount").toInt();
    info.playingVideoCount = object.value("playingVideoCount").toInt();

    info.hasVideo = object.value("hasVideo").toBool();
    info.hasVideoMetadata = object.value("hasVideoMetadata").toBool();
    info.hasLiveEvidence = object.value("hasLiveEvidence").toBool();

    info.isPlaying = object.value("isPlaying").toBool();
    info.isPaused = object.value("isPaused").toBool();

    info.duration = object.value("duration").toDouble();
    info.videoWidth = object.value("videoWidth").toInt();
    info.videoHeight = object.value("videoHeight").toInt();

    info.status = object.value("status").toString();
    info.reason = object.value("reason").toString();

    if (info.hasLiveEvidence) {
        info.type = MediaType::Live;
    }
    else if (info.hasVideo || info.hasVideoMetadata) {
        info.type = MediaType::Video;
    }
    else {
        info.type = MediaType::WebPage;
    }

    return info;
}