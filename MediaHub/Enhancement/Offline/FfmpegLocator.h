#pragma once

#include <QString>
#include <QStringList>

namespace MediaHub::Enhancement
{
    // 定位 FFmpeg 工具（ffmpeg.exe / ffprobe.exe）。
    //
    // 查找顺序：
    //   1. 环境变量 MEDIAHUB_FFMPEG_DIR 指定的目录
    //   2. <程序目录>/ffmpeg/
    //   3. <程序目录>/            （工具直接放在 exe 旁边）
    //   4. <程序目录>/../third_party/ffmpeg/   （开发时的源码布局）
    //   5. PATH 里的 ffmpeg / ffprobe
    //
    // 找不到时给出可直接照做的提示，而不是仅仅返回一个空字符串。
    class FfmpegLocator
    {
    public:
        // 返回 ffmpeg.exe 的完整路径；找不到返回空 QString。
        static QString ffmpegPath();

        // 返回 ffprobe.exe 的完整路径；找不到返回空 QString。
        static QString ffprobePath();

        // 两个工具都可用时为 true。
        static bool isAvailable();

        // 面向用户的问题描述。可用时返回空字符串。
        static QString unavailableReason();

        // 把 ffmpeg -version 的第一行读出来，用于日志与界面显示。
        static QString ffmpegVersion();

        // 测试用：强制使用某个目录（传空则恢复自动查找）。
        static void overrideDirectory(const QString& directory);

    private:
        static QStringList candidateDirectories();
    };
}
