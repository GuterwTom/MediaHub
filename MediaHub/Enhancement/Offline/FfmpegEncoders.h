#pragma once

#include <QString>
#include <QStringList>

namespace MediaHub::Enhancement
{
    // H.264 编码器选择。
    //
    // 超分之后的重编码是离线视频增强里仅次于推理的第二大开销：
    // AI 推理跑在 GPU 上，结果却要回一趟 CPU 交给 libx264，
    // 1080p 往往能吃掉整条管线一半的时间。NVENC 直接吃显存里的帧，
    // 速度通常快 3–5 倍，代价是同画质下码率略高。
    //
    // 这里做「能用就用」：启动时用一段 0.2 秒的 nullsrc 试编码一次，
    // 成功才认为 NVENC 可用（装了 ffmpeg 但没有 N 卡 / 驱动太旧都会失败）。
    namespace FfmpegEncoders
    {
        // NVENC（h264_nvenc）是否真的能编码。结果缓存，只探测一次。
        bool nvencAvailable();

        // 优先级：h264_nvenc → libx264。
        QString preferredH264();

        // 往参数表里追加编码器与质量参数（不含 pix_fmt / movflags）。
        //   codec 传空 或 "auto" 时用 preferredH264()。
        //   crf 语义保持不变：越小画质越好，NVENC 侧用 -cq 表达。
        //   preset 只对 libx264 生效（NVENC 固定 p5）。
        void appendH264EncodeArgs(QStringList& args,
                                  const QString& preset,
                                  int crf,
                                  const QString& codec = QString());

        // 探测用的实际命令，排障时打印出来能直接复制运行。
        QString probeCommand();
    }
}
