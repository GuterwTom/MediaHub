#include "OfflineVideoEnhancer.h"

#include "../Core/EnhancementLog.h"
#include "../Image/ImageEnhancer.h"
#include "FfmpegEncoders.h"
#include "FfmpegLocator.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QProcessEnvironment>

#include <algorithm>
#include <cmath>

namespace MediaHub::Enhancement
{
    double OfflineVideoProgress::percent() const
    {
        if (totalFrames <= 0)
            return 0.0;

        const double value =
            static_cast<double>(processedFrames) /
            static_cast<double>(totalFrames) * 100.0;

        return std::clamp(value, 0.0, 100.0);
    }

    struct OfflineVideoEnhancer::Impl
    {
        // 解码端：ffmpeg -i input -f rawvideo -pix_fmt rgb24 -
        QProcess decoder;

        // 编码端：ffmpeg -f rawvideo -pix_fmt rgb24 -s WxH -r FPS -i - ... output
        QProcess encoder;

        bool decoderStderrCollected = false;
        QString decoderStderrTail;
        QString encoderStderrTail;
    };

    OfflineVideoEnhancer::OfflineVideoEnhancer()
        : m_impl(std::make_unique<Impl>())
    {
    }

    OfflineVideoEnhancer::~OfflineVideoEnhancer() = default;

    void OfflineVideoEnhancer::computeOutputSize(const VideoInfo& info,
                                                 int scale,
                                                 int& outWidth,
                                                 int& outHeight)
    {
        const int safeScale = scale > 0 ? scale : 1;

        outWidth = info.width * safeScale;
        outHeight = info.height * safeScale;

        // H.264/H.265 要求编码尺寸是偶数（yuv420p 的色度是 2×2 采样）。
        // 源分辨率乘整数倍后可能仍是奇数（例如 641 → 2564，仍是偶数；
        // 但 255 → 1020 也是偶数……真正会出问题的是源宽高本身为奇数，
        // 例如 853×480 ×1 = 853 是奇数）。这里统一向上补到偶数。
        if (outWidth % 2 != 0)
            ++outWidth;

        if (outHeight % 2 != 0)
            ++outHeight;
    }

    QString OfflineVideoEnhancer::buildOutputPath(const QString& inputPath, int scale)
    {
        const QFileInfo info(inputPath);
        const int safeScale = scale > 0 ? scale : 1;

        const QString baseName =
            info.completeBaseName() + QStringLiteral("_%1x").arg(safeScale);

        return info.absoluteDir().filePath(baseName + QStringLiteral(".mp4"));
    }

    namespace
    {
        // 从管道里精确读满 wantBytes 字节。
        //
        // 原因：read() 可能一次只给一部分数据（帧边界不对齐），
        // 必须自己累积，否则解码出来的画面会错位。
        // 返回实际读到的字节数，小于 wantBytes 表示流结束。
        qint64 readFully(QProcess& process, char* buffer, qint64 wantBytes,
                         std::atomic_bool const* cancelFlag)
        {
            qint64 total = 0;

            while (total < wantBytes)
            {
                if (cancelFlag && cancelFlag->load())
                    return total;

                const qint64 chunk = process.read(buffer + total, wantBytes - total);

                if (chunk > 0)
                {
                    total += chunk;
                    continue;
                }

                if (process.state() == QProcess::NotRunning && !process.waitForReadyRead(50))
                {
                    // 进程已结束且缓冲区空 —— 真正结束。
                    if (process.bytesAvailable() == 0)
                        break;
                }

                if (!process.waitForReadyRead(200))
                {
                    if (process.state() == QProcess::NotRunning &&
                        process.bytesAvailable() == 0)
                    {
                        break;
                    }
                }
            }

            return total;
        }

        // 把 ffmpeg 的 stderr 尾部读出来，用于报错。
        QString tailOf(const QByteArray& sink, int maxLines = 6)
        {
            const QString text = QString::fromLocal8Bit(sink);
            const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);

            const int start = std::max(0, static_cast<int>(lines.size()) - maxLines);

            return lines.mid(start).join(QLatin1Char('\n')).trimmed();
        }
    }

    OfflineVideoResult OfflineVideoEnhancer::enhance(
        const QString& inputPath,
        const QString& outputPath,
        const OfflineVideoOptions& options,
        ProgressCallback progress,
        const std::atomic_bool* cancelFlag)
    {
        OfflineVideoResult result;

        // ---------- 0. 前置检查 ----------

        if (!FfmpegLocator::isAvailable())
        {
            result.error = FfmpegLocator::unavailableReason();
            return result;
        }

        if (!QFileInfo::exists(inputPath))
        {
            result.error = QStringLiteral("找不到输入视频：%1").arg(inputPath);
            return result;
        }

        if (options.modelPath.isEmpty() || !QFileInfo::exists(options.modelPath))
        {
            result.error = QStringLiteral("找不到模型文件：%1").arg(options.modelPath);
            return result;
        }

        // ---------- 1. 读取视频信息 ----------

        VideoInfo info;
        QString probeError;

        if (!VideoProbe::probe(inputPath, info, probeError))
        {
            result.error = probeError;
            return result;
        }

        EnhancementLog::info(
            QStringLiteral("视频信息：%1 / %2 / %3")
                .arg(info.videoCodec)
                .arg(info.pixelFormat)
                .arg(info.summary())
                .toStdString());

        if (info.frameRate <= 0.0)
        {
            result.error = QStringLiteral(
                "无法确定视频帧率，暂不支持可变帧率（VFR）视频。");
            return result;
        }

        // ---------- 2. 加载模型 ----------

        ImageEnhancer enhancer;
        enhancer.setPreferredGpuIndex(-1);

        std::string loadError;
        std::string fallbackReason;

        if (!enhancer.loadModel(options.modelPath.toStdWString(),
                                loadError,
                                options.preference,
                                &fallbackReason))
        {
            result.error = QStringLiteral("模型加载失败：%1")
                .arg(QString::fromStdString(loadError));
            return result;
        }

        if (!fallbackReason.empty())
        {
            EnhancementLog::warning(QString::fromStdString(fallbackReason).toStdString());
        }

        const int scale = enhancer.scale();

        if (scale <= 0)
        {
            result.error = QStringLiteral("模型放大倍数无效。");
            return result;
        }

        int targetWidth = 0;
        int targetHeight = 0;
        computeOutputSize(info, scale, targetWidth, targetHeight);

        result.sourceWidth = info.width;
        result.sourceHeight = info.height;
        result.targetWidth = targetWidth;
        result.targetHeight = targetHeight;
        result.sourceFps = info.frameRate;
        result.modelName = enhancer.modelName();
        result.backendName = QString::fromStdString(enhancer.backendName());
        result.deviceName = QString::fromStdString(enhancer.deviceName());

        const long long totalFrames =
            options.maxFrames > 0
                ? std::min<long long>(options.maxFrames, info.estimatedFrameCount())
                : info.estimatedFrameCount();

        EnhancementLog::info(
            QStringLiteral("开始离线增强：%1 → %2，%3 帧，模型 %4")
                .arg(info.summary())
                .arg(QStringLiteral("%1 × %2").arg(targetWidth).arg(targetHeight))
                .arg(totalFrames)
                .arg(result.modelName)
                .toStdString());

        // ---------- 3. 启动解码器 ----------

        Impl& impl = *m_impl;

        if (impl.decoder.state() != QProcess::NotRunning)
            impl.decoder.kill();

        impl.decoderStderrTail.clear();

        impl.decoder.setProgram(FfmpegLocator::ffmpegPath());
        impl.decoder.setArguments({
            QStringLiteral("-hide_banner"),
            QStringLiteral("-loglevel"), QStringLiteral("error"),
            QStringLiteral("-nostdin"),
            QStringLiteral("-i"), QDir::toNativeSeparators(inputPath),
            QStringLiteral("-map"), QStringLiteral("0:v:0"),
            QStringLiteral("-f"), QStringLiteral("rawvideo"),
            QStringLiteral("-pix_fmt"), QStringLiteral("rgb24"),
            QStringLiteral("-")
        });
        impl.decoder.setProcessChannelMode(QProcess::SeparateChannels);
        impl.decoder.start();

        if (!impl.decoder.waitForStarted(15000))
        {
            result.error = QStringLiteral("无法启动解码进程（ffmpeg）。");
            return result;
        }

        // ---------- 4. 启动编码器 ----------

        if (impl.encoder.state() != QProcess::NotRunning)
            impl.encoder.kill();

        impl.encoderStderrTail.clear();

        QStringList encoderArguments{
            QStringLiteral("-hide_banner"),
            QStringLiteral("-loglevel"), QStringLiteral("error"),
            QStringLiteral("-nostdin"),
            QStringLiteral("-y"),
            QStringLiteral("-f"), QStringLiteral("rawvideo"),
            QStringLiteral("-pix_fmt"), QStringLiteral("rgb24"),
            QStringLiteral("-s"), QStringLiteral("%1x%2").arg(targetWidth).arg(targetHeight),
            QStringLiteral("-r"), QString::number(info.frameRate, 'f', 6),
            QStringLiteral("-i"), QStringLiteral("-"),
            QStringLiteral("-i"), QDir::toNativeSeparators(inputPath),
            QStringLiteral("-map"), QStringLiteral("0:v:0")
        };

        if (options.copyAudio && info.hasAudio)
        {
            encoderArguments << QStringLiteral("-map") << QStringLiteral("1:a:0?");
            encoderArguments << QStringLiteral("-c:a") << QStringLiteral("copy");
        }
        else
        {
            encoderArguments << QStringLiteral("-an");
        }

        // 编码器参数必须放在「输入之后、输出之前」：写在 -i 前面会被 ffmpeg
        // 当成输入解码器选项（会报 Unknown decoder 'libx264'）。
        QStringList encodeArgs;
        FfmpegEncoders::appendH264EncodeArgs(encodeArgs,
                                             options.preset,
                                             options.crf,
                                             options.videoCodec);
        encoderArguments += encodeArgs;

        encoderArguments
            << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
            << QStringLiteral("-movflags") << QStringLiteral("+faststart");

        encoderArguments << QDir::toNativeSeparators(outputPath);

        impl.encoder.setProgram(FfmpegLocator::ffmpegPath());
        impl.encoder.setArguments(encoderArguments);
        impl.encoder.setProcessChannelMode(QProcess::SeparateChannels);
        impl.encoder.start();

        if (!impl.encoder.waitForStarted(15000))
        {
            impl.decoder.kill();
            impl.decoder.waitForFinished(3000);
            result.error = QStringLiteral("无法启动编码进程（ffmpeg）。");
            return result;
        }

        // ---------- 5. 主循环：解码 → 增强 → 编码 ----------

        QElapsedTimer timer;
        timer.start();

        const qint64 frameBytes =
            static_cast<qint64>(info.width) * static_cast<qint64>(info.height) * 3;

        std::vector<char> frameBuffer(static_cast<size_t>(frameBytes));

        long long processedFrames = 0;

        const auto reportProgress = [&]()
        {
            if (!progress)
                return;

            OfflineVideoProgress snapshot;
            snapshot.processedFrames = processedFrames;
            snapshot.totalFrames = totalFrames;
            snapshot.elapsedSeconds = static_cast<double>(timer.elapsed()) / 1000.0;

            if (processedFrames > 0)
            {
                snapshot.averageFrameMs =
                    static_cast<double>(timer.elapsed()) /
                    static_cast<double>(processedFrames);

                if (totalFrames > processedFrames)
                {
                    const double remainingFrames =
                        static_cast<double>(totalFrames - processedFrames);

                    snapshot.remainingSeconds =
                        snapshot.averageFrameMs * remainingFrames / 1000.0;
                }
            }

            progress(snapshot);
        };

        bool encoderFailed = false;

        while (true)
        {
            if (cancelFlag && cancelFlag->load())
            {
                result.canceled = true;
                break;
            }

            if (options.maxFrames > 0 && processedFrames >= options.maxFrames)
                break;

            const qint64 got = readFully(impl.decoder, frameBuffer.data(),
                                         frameBytes, cancelFlag);

            if (got < frameBytes)
                break;  // 正常结束，或中途被取消

            // QImage 直接包住这块内存，不做拷贝。
            // 注意：QImage 用的是 RGB888，与 ffmpeg 的 rgb24 布局一致。
            const QImage frame(
                reinterpret_cast<const uchar*>(frameBuffer.data()),
                info.width,
                info.height,
                info.width * 3,
                QImage::Format_RGB888);

            QImage enhanced;
            std::string enhanceError;

            if (!enhancer.enhance(frame, enhanced, enhanceError,
                                  nullptr, cancelFlag,
                                  options.tileSize, options.overlap))
            {
                if (cancelFlag && cancelFlag->load())
                {
                    result.canceled = true;
                    break;
                }

                result.error = QStringLiteral("第 %1 帧增强失败：%2")
                    .arg(processedFrames + 1)
                    .arg(QString::fromStdString(enhanceError));
                break;
            }

            // 增强结果的尺寸必须与编码器声明的尺寸完全一致。
            const qint64 outBytes =
                static_cast<qint64>(enhanced.width()) *
                static_cast<qint64>(enhanced.height()) * 3;

            if (enhanced.width() != targetWidth || enhanced.height() != targetHeight)
            {
                result.error = QStringLiteral(
                    "增强结果尺寸 %1×%2 与预期 %3×%4 不一致。")
                    .arg(enhanced.width())
                    .arg(enhanced.height())
                    .arg(targetWidth)
                    .arg(targetHeight);
                break;
            }

            // 逐行写，避免假设 QImage 的行跨度恰好等于 width*3。
            bool wroteAll = true;

            for (int y = 0; y < enhanced.height() && wroteAll; ++y)
            {
                const uchar* line = enhanced.constScanLine(y);
                qint64 written = 0;

                while (written < enhanced.width() * 3)
                {
                    if (cancelFlag && cancelFlag->load())
                    {
                        wroteAll = false;
                        result.canceled = true;
                        break;
                    }

                    const qint64 chunk = impl.encoder.write(
                        reinterpret_cast<const char*>(line) + written,
                        enhanced.width() * 3 - written);

                    if (chunk > 0)
                    {
                        written += chunk;
                        continue;
                    }

                    if (impl.encoder.state() == QProcess::NotRunning)
                    {
                        wroteAll = false;
                        encoderFailed = true;
                        break;
                    }

                    impl.encoder.waitForBytesWritten(100);
                }
            }

            if (!wroteAll)
                break;

            ++processedFrames;
            result.processedFrames = processedFrames;

            // 每 5 帧报一次进度，避免界面刷得太快。
            if (processedFrames % 5 == 0)
                reportProgress();
        }

        // ---------- 6. 收尾 ----------

        // 关闭编码器输入，让它把缓冲的帧写进文件。
        impl.encoder.closeWriteChannel();

        if (impl.encoder.state() != QProcess::NotRunning)
        {
            if (!impl.encoder.waitForFinished(120000))
            {
                impl.encoder.kill();
                impl.encoder.waitForFinished(5000);
            }
        }

        const QByteArray encoderStderr = impl.encoder.readAllStandardError();
        impl.encoderStderrTail = tailOf(encoderStderr);

        if (impl.decoder.state() != QProcess::NotRunning)
        {
            // 正常情况解码器已经结束；取消时它可能还堵在管道里。
            impl.decoder.kill();
            impl.decoder.waitForFinished(5000);
        }

        const QByteArray decoderStderr = impl.decoder.readAllStandardError();
        impl.decoderStderrTail = tailOf(decoderStderr);

        result.elapsedSeconds = static_cast<double>(timer.elapsed()) / 1000.0;
        result.outputPath = outputPath;

        if (result.elapsedSeconds > 0.0 && processedFrames > 0)
        {
            result.processedFps =
                static_cast<double>(processedFrames) / result.elapsedSeconds;
        }

        reportProgress();

        // 取消时删掉半成品，避免用户拿到一个残缺文件。
        if (result.canceled)
        {
            enhancer.unloadModel();

            if (QFileInfo::exists(outputPath))
            {
                if (!QFile::remove(outputPath))
                    EnhancementLog::warning("无法删除未完成的输出文件。");
            }

            return result;
        }

        if (!result.error.isEmpty())
        {
            enhancer.unloadModel();

            if (QFileInfo::exists(outputPath))
                QFile::remove(outputPath);

            return result;
        }

        if (processedFrames == 0)
        {
            enhancer.unloadModel();

            result.error = QStringLiteral("没有解码出任何视频帧。");
            return result;
        }

        if (encoderFailed || impl.encoder.exitStatus() != QProcess::NormalExit ||
            impl.encoder.exitCode() != 0)
        {
            enhancer.unloadModel();

            if (QFileInfo::exists(outputPath))
                QFile::remove(outputPath);

            result.error = QStringLiteral("视频编码失败：%1")
                .arg(impl.encoderStderrTail.isEmpty()
                    ? QStringLiteral("ffmpeg 退出码 %1").arg(impl.encoder.exitCode())
                    : impl.encoderStderrTail);

            return result;
        }

        if (!QFileInfo::exists(outputPath) || QFileInfo(outputPath).size() == 0)
        {
            enhancer.unloadModel();

            result.error = QStringLiteral("输出文件没有生成。%1")
                .arg(impl.encoderStderrTail);

            return result;
        }

        enhancer.unloadModel();

        result.ok = true;

        EnhancementLog::info(
            QStringLiteral("离线增强完成：%1 帧，用时 %2 秒，平均 %3 fps")
                .arg(processedFrames)
                .arg(result.elapsedSeconds, 0, 'f', 2)
                .arg(result.processedFps, 0, 'f', 2)
                .toStdString());

        return result;
    }
}
