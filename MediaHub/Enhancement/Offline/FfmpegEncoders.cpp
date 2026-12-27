#include "FfmpegEncoders.h"
#include "FfmpegLocator.h"

#include <QDebug>
#include <QProcess>

namespace MediaHub::Enhancement
{
    namespace
    {
        enum class ProbeState
        {
            Unknown,
            Available,
            Unavailable
        };

        ProbeState g_probe = ProbeState::Unknown;

        const char* const kFfmpegFallback = "ffmpeg";

        QString ffmpegBinary()
        {
            const QString located = FfmpegLocator::ffmpegPath();
            return located.isEmpty() ? QString::fromLatin1(kFfmpegFallback) : located;
        }
    }

    QString FfmpegEncoders::probeCommand()
    {
        return QStringLiteral("\"%1\" -hide_banner -loglevel error -f lavfi "
                              "-i nullsrc=s=256x144:d=0.2 -c:v h264_nvenc -preset p5 -f null -")
            .arg(ffmpegBinary());
    }

    bool FfmpegEncoders::nvencAvailable()
    {
        if (g_probe != ProbeState::Unknown)
        {
            return g_probe == ProbeState::Available;
        }

        QProcess probe;
        probe.setProgram(ffmpegBinary());
        probe.setArguments({
            QStringLiteral("-hide_banner"),
            QStringLiteral("-loglevel"), QStringLiteral("error"),
            QStringLiteral("-nostdin"),
            QStringLiteral("-f"), QStringLiteral("lavfi"),
            QStringLiteral("-i"), QStringLiteral("nullsrc=s=256x144:d=0.2"),
            QStringLiteral("-c:v"), QStringLiteral("h264_nvenc"),
            QStringLiteral("-preset"), QStringLiteral("p5"),
            QStringLiteral("-f"), QStringLiteral("null"),
            QStringLiteral("-")
        });
        probe.setProcessChannelMode(QProcess::SeparateChannels);

        // 探测本身要起一次 ffmpeg（约 0.3–1 秒），但只在第一次调用发生。
        probe.start();
        const bool finished = probe.waitForStarted(5000) &&
                              probe.waitForFinished(15000);

        g_probe = (finished && probe.exitStatus() == QProcess::NormalExit &&
                   probe.exitCode() == 0)
            ? ProbeState::Available
            : ProbeState::Unavailable;

        if (g_probe == ProbeState::Unavailable)
        {
            // 排障线索：程序、退出码、stderr 前 200 字节。
            // 常见原因：ffmpeg 不带 nvenc / 没有 N 卡 / 驱动太旧 / 被占用。
            const QString detail = QString::fromLocal8Bit(probe.readAllStandardError())
                                       .left(200)
                                       .simplified();
            qInfo().noquote() << QStringLiteral("[MediaHub/AI] NVENC 探测失败：%1 "
                                                "status=%2 exit=%3 %4")
                                     .arg(ffmpegBinary())
                                     .arg(static_cast<int>(probe.exitStatus()))
                                     .arg(probe.exitCode())
                                     .arg(detail);

            probe.kill();
            probe.waitForFinished(1000);
        }

        return g_probe == ProbeState::Available;
    }

    QString FfmpegEncoders::preferredH264()
    {
        return nvencAvailable() ? QStringLiteral("h264_nvenc")
                                : QStringLiteral("libx264");
    }

    void FfmpegEncoders::appendH264EncodeArgs(QStringList& args,
                                              const QString& preset,
                                              int crf,
                                              const QString& codec)
    {
        QString resolved = codec.trimmed();
        if (resolved.isEmpty() || resolved.compare(QStringLiteral("auto"),
                                                   Qt::CaseInsensitive) == 0)
        {
            resolved = preferredH264();
        }

        qInfo().noquote() << QStringLiteral("[MediaHub/AI] 选择编码器：%1（请求=%2，NVENC=%3）")
                                 .arg(resolved, codec.isEmpty() ? QStringLiteral("<空>") : codec,
                                      nvencAvailable() ? QStringLiteral("可用")
                                                       : QStringLiteral("不可用"));

        args << QStringLiteral("-c:v") << resolved;

        if (resolved.endsWith(QStringLiteral("_nvenc")))
        {
            // NVENC 没有 CRF，用 -rc vbr + -cq 逼近同样的「固定质量」语义。
            // -b:v 0 是必须的，否则 VBR 会退化成按码率分配、cq 被忽略。
            args << QStringLiteral("-preset") << QStringLiteral("p5")
                 << QStringLiteral("-tune") << QStringLiteral("hq")
                 << QStringLiteral("-rc") << QStringLiteral("vbr")
                 << QStringLiteral("-cq") << QString::number(crf)
                 << QStringLiteral("-b:v") << QStringLiteral("0");
        }
        else
        {
            args << QStringLiteral("-preset")
                 << (preset.isEmpty() ? QStringLiteral("medium") : preset)
                 << QStringLiteral("-crf") << QString::number(crf);
        }
    }
}
