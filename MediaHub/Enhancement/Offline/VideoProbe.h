#pragma once

#include <QString>

namespace MediaHub::Enhancement
{
    // 视频文件的基本信息，由 ffprobe 读取。
    struct VideoInfo
    {
        bool valid = false;

        // 容器与编码
        QString containerFormat;      // 例如 "mov,mp4,m4a,3gp,3g2,mj2"
        QString videoCodec;           // 例如 "h264"
        QString audioCodec;           // 为空表示没有音轨
        QString pixelFormat;          // 例如 "yuv420p"

        // 画面参数（视频流本身的分辨率）
        int width = 0;
        int height = 0;

        // 平均帧率。用 double 保存，避免 29.97 / 23.976 被截断。
        double frameRate = 0.0;

        // 总时长（秒）
        double durationSeconds = 0.0;

        // 总帧数。某些容器不提供，此时为 0，需要用时长 × 帧率估算。
        long long frameCount = 0;

        bool hasAudio = false;

        // 估算总帧数：优先用 frameCount，其次用时长 × 帧率。
        long long estimatedFrameCount() const;

        // 面向界面的简短描述，例如 "1920 × 1080 · 30.00 fps · 12.5 秒"。
        QString summary() const;
    };

    // 用 ffprobe 读取视频信息。
    class VideoProbe
    {
    public:
        // 成功时填充 info 并返回 true；失败时把原因写入 error。
        static bool probe(const QString& filePath,
                          VideoInfo& info,
                          QString& error);
    };
}
