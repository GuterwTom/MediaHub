#pragma once

#include "../Core/EnhancementEngine.h"
#include "VideoProbe.h"

#include <QString>

#include <atomic>
#include <functional>
#include <memory>

namespace MediaHub::Enhancement
{
    class ImageEnhancer;

    // 离线视频增强的配置。
    struct OfflineVideoOptions
    {
        // 使用的模型文件（绝对路径）
        QString modelPath;

        // 模型放大倍数。留 0 表示让引擎自己探测。
        int scale = 0;

        // 分块参数（tile 越小显存占用越低）
        int tileSize = 256;
        int overlap = 32;

        // 输出编码参数。
        // videoCodec 留 "auto"：有 NVENC 就用 h264_nvenc，否则回退 libx264。
        // 显式指定 "libx264" 时不会自动换（离线试跑、对齐画质时用）。
        QString videoCodec = QStringLiteral("auto");
        QString preset = QStringLiteral("medium");
        int crf = 18;

        // 音频：源视频有音轨时直接复制，不重新编码。
        bool copyAudio = true;

        // 是否启用 GPU（false 时强制 CPU）
        DevicePreference preference = DevicePreference::Auto;

        // 最大帧数，0 表示处理到结尾。用于快速试跑。
        long long maxFrames = 0;
    };

    // 处理进度。所有回调都在工作线程里被调用。
    struct OfflineVideoProgress
    {
        long long processedFrames = 0;
        long long totalFrames = 0;
        double elapsedSeconds = 0.0;

        // 平均每帧耗时（毫秒），已处理帧数不足时为 0
        double averageFrameMs = 0.0;

        // 预计剩余秒数；无法估算时为 -1
        double remainingSeconds = -1.0;

        double percent() const;
    };

    // 处理结果。
    struct OfflineVideoResult
    {
        bool ok = false;
        bool canceled = false;

        QString outputPath;
        QString error;

        // 统计
        long long processedFrames = 0;
        double elapsedSeconds = 0.0;
        double sourceFps = 0.0;
        double processedFps = 0.0;

        // 分辨率（源 → 目标）
        int sourceWidth = 0;
        int sourceHeight = 0;
        int targetWidth = 0;
        int targetHeight = 0;

        // 实际使用的模型与后端
        QString modelName;
        QString backendName;
        QString deviceName;
    };

    // 离线视频增强：解码 → 逐帧 AI 增强 → 重新编码。
    //
    // 管线设计：
    //
    //   ffmpeg (解码) --rawvideo RGB24--> 本进程 (AI 增强) --rawvideo RGB24--> ffmpeg (编码)
    //
    // 两段 ffmpeg 都用 -f rawvideo 走管道，不落中间文件，
    // 所以不会因为临时文件占满磁盘，也不需要清理。
    //
    // 为什么用 RGB24 而不是 NV12：
    // 实测 CPU 侧转换只占 5% 时间，推理占 94%，
    // 优化颜色空间转换的收益远小于复杂度。等真的需要再改。
    class OfflineVideoEnhancer
    {
    public:
        using ProgressCallback = std::function<void(const OfflineVideoProgress&)>;

        OfflineVideoEnhancer();
        ~OfflineVideoEnhancer();

        OfflineVideoEnhancer(const OfflineVideoEnhancer&) = delete;
        OfflineVideoEnhancer& operator=(const OfflineVideoEnhancer&) = delete;

        // 执行一次完整的离线增强。阻塞直到完成或取消。
        //
        // 取消：从另一个线程把 cancelFlag 置 true。
        OfflineVideoResult enhance(const QString& inputPath,
                                   const QString& outputPath,
                                   const OfflineVideoOptions& options,
                                   ProgressCallback progress,
                                   const std::atomic_bool* cancelFlag);

        // 根据源信息与模型倍数推断输出分辨率。
        static void computeOutputSize(const VideoInfo& info,
                                      int scale,
                                      int& outWidth,
                                      int& outHeight);

        // 生成输出文件路径：<原名>_<倍数>x.mp4
        static QString buildOutputPath(const QString& inputPath, int scale);

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
