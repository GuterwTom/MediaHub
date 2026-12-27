#include "VideoProbe.h"

#include "FfmpegLocator.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <algorithm>
#include <cmath>

namespace MediaHub::Enhancement
{
    long long VideoInfo::estimatedFrameCount() const
    {
        if (frameCount > 0)
            return frameCount;

        if (frameRate > 0.0 && durationSeconds > 0.0)
            return static_cast<long long>(std::llround(durationSeconds * frameRate));

        return 0;
    }

    QString VideoInfo::summary() const
    {
        if (!valid)
            return QStringLiteral("（无法读取视频信息）");

        QStringList parts;

        parts << QStringLiteral("%1 × %2").arg(width).arg(height);

        if (frameRate > 0.0)
            parts << QStringLiteral("%1 fps").arg(frameRate, 0, 'f', 2);

        if (durationSeconds > 0.0)
        {
            const int totalSeconds = static_cast<int>(std::lround(durationSeconds));
            const int hours = totalSeconds / 3600;
            const int minutes = (totalSeconds % 3600) / 60;
            const int seconds = totalSeconds % 60;

            if (hours > 0)
            {
                parts << QStringLiteral("%1:%2:%3")
                    .arg(hours)
                    .arg(minutes, 2, 10, QLatin1Char('0'))
                    .arg(seconds, 2, 10, QLatin1Char('0'));
            }
            else
            {
                parts << QStringLiteral("%1:%2")
                    .arg(minutes)
                    .arg(seconds, 2, 10, QLatin1Char('0'));
            }
        }

        parts << (hasAudio
            ? QStringLiteral("有音轨")
            : QStringLiteral("无音轨"));

        return parts.join(QStringLiteral(" · "));
    }

    namespace
    {
        // 解析 "30000/1001" 这类分数形式的帧率。
        double parseFrameRate(const QString& text)
        {
            const QString trimmed = text.trimmed();

            if (trimmed.isEmpty())
                return 0.0;

            const int slash = trimmed.indexOf(QLatin1Char('/'));

            if (slash > 0)
            {
                bool numeratorOk = false;
                bool denominatorOk = false;

                const double numerator =
                    trimmed.left(slash).toDouble(&numeratorOk);

                const double denominator =
                    trimmed.mid(slash + 1).toDouble(&denominatorOk);

                if (numeratorOk && denominatorOk && denominator > 0.0)
                    return numerator / denominator;

                return 0.0;
            }

            bool ok = false;
            const double value = trimmed.toDouble(&ok);

            return ok ? value : 0.0;
        }

        // ffprobe 对同一个 key 可能给出字符串或数字，统一成 QString。
        QString jsonScalarToString(const QJsonValue& value)
        {
            if (value.isString())
                return value.toString();

            if (value.isDouble())
                return QString::number(value.toDouble(), 'g', 12);

            if (value.isBool())
                return value.toBool() ? QStringLiteral("1") : QStringLiteral("0");

            return QString();
        }

        QString tag(const QJsonObject& object, const QString& key)
        {
            return jsonScalarToString(object.value(key));
        }
    }

    bool VideoProbe::probe(const QString& filePath,
                           VideoInfo& info,
                           QString& error)
    {
        info = VideoInfo();
        error.clear();

        const QString executable = FfmpegLocator::ffprobePath();

        if (executable.isEmpty())
        {
            error = FfmpegLocator::unavailableReason();
            return false;
        }

        if (!QFileInfo::exists(filePath))
        {
            error = QStringLiteral("视频文件不存在：%1").arg(filePath);
            return false;
        }

        QProcess process;
        process.setProgram(executable);
        process.setArguments({
            QStringLiteral("-v"), QStringLiteral("error"),
            QStringLiteral("-print_format"), QStringLiteral("json"),
            QStringLiteral("-show_format"),
            QStringLiteral("-show_streams"),
            QDir::toNativeSeparators(filePath)
        });
        process.start();

        if (!process.waitForStarted(10000))
        {
            error = QStringLiteral("无法启动 ffprobe。");
            return false;
        }

        if (!process.waitForFinished(60000))
        {
            process.kill();
            process.waitForFinished(3000);
            error = QStringLiteral("读取视频信息超时。");
            return false;
        }

        const QByteArray output = process.readAllStandardOutput();

        if (output.isEmpty())
        {
            const QString stderrText =
                QString::fromLocal8Bit(process.readAllStandardError()).trimmed();

            error = stderrText.isEmpty()
                ? QStringLiteral("ffprobe 没有返回任何数据，文件可能不是有效的视频。")
                : QStringLiteral("无法解析视频：%1").arg(stderrText);

            return false;
        }

        QJsonParseError parseError{};
        const QJsonDocument document =
            QJsonDocument::fromJson(output, &parseError);

        if (parseError.error != QJsonParseError::NoError)
        {
            error = QStringLiteral("ffprobe 输出不是有效的 JSON：%1")
                .arg(parseError.errorString());
            return false;
        }

        const QJsonObject root = document.object();
        const QJsonObject format = root.value(QStringLiteral("format")).toObject();
        const QJsonArray streams = root.value(QStringLiteral("streams")).toArray();

        info.containerFormat = tag(format, QStringLiteral("format_name"));
        info.durationSeconds = tag(format, QStringLiteral("duration")).toDouble();

        bool foundVideo = false;

        for (const QJsonValue& value : streams)
        {
            const QJsonObject stream = value.toObject();

            const QString codecType = tag(stream, QStringLiteral("codec_type"));

            if (codecType == QStringLiteral("video") && !foundVideo)
            {
                foundVideo = true;

                info.videoCodec = tag(stream, QStringLiteral("codec_name"));
                info.pixelFormat = tag(stream, QStringLiteral("pix_fmt"));
                info.width = stream.value(QStringLiteral("width")).toInt();
                info.height = stream.value(QStringLiteral("height")).toInt();

                // 优先 avg_frame_rate（平均帧率，适合算总帧数），
                // 退而求其次用 r_frame_rate（基础帧率）。
                info.frameRate = parseFrameRate(
                    tag(stream, QStringLiteral("avg_frame_rate")));

                if (info.frameRate <= 0.0)
                {
                    info.frameRate = parseFrameRate(
                        tag(stream, QStringLiteral("r_frame_rate")));
                }

                // nb_frames 不一定存在（mkv/mp4 常见缺失）。
                const QString frameCountText =
                    tag(stream, QStringLiteral("nb_frames"));

                bool frameCountOk = false;
                const long long frameCount =
                    frameCountText.toLongLong(&frameCountOk);

                if (frameCountOk && frameCount > 0)
                    info.frameCount = frameCount;

                // 视频流自己的时长可能比容器更准（含音轨时容器更长）。
                const double streamDuration =
                    tag(stream, QStringLiteral("duration")).toDouble();

                if (streamDuration > 0.0)
                    info.durationSeconds = streamDuration;

                if (info.durationSeconds <= 0.0 && info.frameRate > 0.0 &&
                    info.frameCount > 0)
                {
                    info.durationSeconds =
                        static_cast<double>(info.frameCount) / info.frameRate;
                }
            }
            else if (codecType == QStringLiteral("audio") && !info.hasAudio)
            {
                info.hasAudio = true;
                info.audioCodec = tag(stream, QStringLiteral("codec_name"));
            }
        }

        if (!foundVideo)
        {
            error = QStringLiteral("这个文件里没有视频流。");
            return false;
        }

        if (info.width <= 0 || info.height <= 0)
        {
            error = QStringLiteral("无法读取视频分辨率。");
            return false;
        }

        info.valid = true;
        return true;
    }
}
