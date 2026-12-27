// LiveFrameProbe.js —— 在线视频取帧实验脚本
//
// 这是在 WebView2 页面里执行的一段 JS，用于验证实时增强的可行性：
//   1. 能否用 requestVideoFrameCallback 按帧回调；
//   2. 用 OffscreenCanvas + drawImage + getImageData 读一帧要多久；
//   3. 读到的数据能否通过 WebView2 的 postMessage 传出。
//
// 本实验只做「测量」，不做增强。测量结果会决定实时增强能用哪条路线。
//
// 注意：本文件不是编译进程序的源码，是 JS，通过 QStringLiteral 嵌进
// LiveFrameProbe.cpp 里的。这样做是为了在实验阶段方便单独修改脚本。

(() => {
    "use strict";

    // ----------------------------------------------------------
    // 工具：找页面上正在播放的视频
    // ----------------------------------------------------------

    function pickVideo() {
        const videos = Array.from(document.querySelectorAll("video"));

        // 优先选正在播放、有实际尺寸的。
        for (const v of videos) {
            if (!v.paused && !v.ended && v.videoWidth > 0) {
                return v;
            }
        }

        // 退而求其次：任何有尺寸的。
        for (const v of videos) {
            if (v.videoWidth > 0) {
                return v;
            }
        }

        return null;
    }

    // ----------------------------------------------------------
    // 测量一帧的读取耗时
    // ----------------------------------------------------------

    function measureOneFrame(video) {
        const start = performance.now();

        // 读取视频当前帧的原始尺寸。
        const vw = video.videoWidth;
        const vh = video.videoHeight;

        if (vw === 0 || vh === 0) {
            return { ok: false, reason: "视频尺寸为 0" };
        }

        // 把视频画到离屏 canvas 上。
        // OffscreenCanvas 不进入 DOM，不触发页面重排，比普通 canvas 快。
        let canvas = video._mhProbeCanvas;
        let ctx = video._mhProbeCtx;

        if (!canvas || canvas.width !== vw || canvas.height !== vh) {
            canvas = new OffscreenCanvas(vw, vh);
            ctx = canvas.getContext("2d", {
                alpha: false,
                desynchronized: true,
                willReadFrequently: true,
            });
            video._mhProbeCanvas = canvas;
            video._mhProbeCtx = ctx;
        }

        ctx.drawImage(video, 0, 0, vw, vh);

        const afterDraw = performance.now();

        // 读像素。
        // 这里读的是完整分辨率，RGB24 我们下一步在 C++ 侧转换。
        const imageData = ctx.getImageData(0, 0, vw, vh);

        const afterRead = performance.now();

        // 计算一个简单的校验和，用于确认数据真的是画面内容而不是全黑。
        // 只采样 1000 个像素，避免统计本身吃掉测量时间。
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
            bytes: imageData.data.length,
        };
    }

    // ----------------------------------------------------------
    // 主流程：连测 30 帧，统计分布
    // ----------------------------------------------------------

    return new Promise((resolve) => {
        const video = pickVideo();

        if (!video) {
            resolve({
                ok: false,
                reason: "页面上没有找到 video 元素",
                videoCount: document.querySelectorAll("video").length,
            });
            return;
        }

        // requestVideoFrameCallback 是拿到「真正的新一帧」的正确方式。
        // 它比 setInterval / requestAnimationFrame 更准：
        //   - rAF 按显示器刷新率触发，视频 30fps 时会重复读同一帧；
        //   - rVFC 只在视频产生新帧时触发。
        const hasRVFC = typeof video.requestVideoFrameCallback === "function";

        if (!hasRVFC) {
            // 退化路线：直接同步测一帧。
            const r = measureOneFrame(video);
            resolve({
                ok: r.ok,
                mode: "synchronous",
                hasRVFC: false,
                samples: r.ok ? [r] : [],
                reason: r.ok ? "" : r.reason,
            });
            return;
        }

        const samples = [];
        const delays = [];
        let lastCallbackTime = 0;
        const targetSamples = 30;
        const deadline = performance.now() + 10000; // 最多等 10 秒

        function onFrame(now, metadata) {
            // 记录两帧之间的间隔，用于估算视频实际帧率。
            if (lastCallbackTime > 0) {
                delays.push(now - lastCallbackTime);
            }
            lastCallbackTime = now;

            const r = measureOneFrame(video);

            if (r.ok) {
                r.mediaTime = metadata.mediaTime;
                r.presentedFrames = metadata.presentedFrames;
                samples.push(r);
            }

            if (samples.length < targetSamples && performance.now() < deadline) {
                video.requestVideoFrameCallback(onFrame);
            } else {
                finish();
            }
        }

        function finish() {
            const okSamples = samples.filter(s => s.ok);

            function stats(values) {
                if (values.length === 0) {
                    return { count: 0, min: 0, max: 0, avg: 0 };
                }
                const sorted = values.slice().sort((a, b) => a - b);
                let sum = 0;
                for (const v of values) sum += v;
                return {
                    count: values.length,
                    min: sorted[0],
                    max: sorted[sorted.length - 1],
                    avg: sum / values.length,
                    p50: sorted[Math.floor(sorted.length * 0.5)],
                    p90: sorted[Math.floor(sorted.length * 0.9)],
                };
            }

            const total = okSamples.map(s => s.totalMs);
            const read = okSamples.map(s => s.readMs);
            const draw = okSamples.map(s => s.drawMs);

            // 帧间隔转帧率。
            let fps = 0;
            if (delays.length > 5) {
                const sortedDelays = delays.slice().sort((a, b) => a - b);
                const medianDelay = sortedDelays[Math.floor(sortedDelays.length / 2)];
                if (medianDelay > 0) {
                    fps = 1000 / medianDelay;
                }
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
                total: stats(total),
                read: stats(read),
                draw: stats(draw),
                checksums: okSamples.slice(0, 5).map(s => s.checksum),
            });
        }

        video.requestVideoFrameCallback(onFrame);

        // 兜底超时：如果视频一直不出新帧（暂停了），10 秒后返回。
        setTimeout(() => {
            if (samples.length < targetSamples) {
                finish();
            }
        }, 10000);
    });
})()
