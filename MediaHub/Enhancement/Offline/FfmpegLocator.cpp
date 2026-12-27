#include "FfmpegLocator.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

namespace MediaHub::Enhancement
{
    namespace
    {
        QString g_overrideDirectory;

        QString fileIn(const QString& directory, const QString& fileName)
        {
            if (directory.isEmpty())
                return QString();

            const QString candidate = QDir(directory).filePath(fileName);

            if (!QFileInfo(candidate).isFile())
                return QString();

            return QDir::toNativeSeparators(QFileInfo(candidate).absoluteFilePath());
        }

        // 在 PATH 里找可执行文件的完整路径。
        // QStandardPaths::findExecutable 已经处理了 .exe 后缀与 PATHEXT。
        QString findOnPath(const QString& name)
        {
            const QString found = QStandardPaths::findExecutable(name);

            return found.isEmpty()
                ? QString()
                : QDir::toNativeSeparators(found);
        }
    }

    void FfmpegLocator::overrideDirectory(const QString& directory)
    {
        g_overrideDirectory = directory;
    }

    QStringList FfmpegLocator::candidateDirectories()
    {
        QStringList directories;

        if (!g_overrideDirectory.isEmpty())
            directories.append(g_overrideDirectory);

        const QString envDirectory =
            qEnvironmentVariable("MEDIAHUB_FFMPEG_DIR");

        if (!envDirectory.isEmpty())
            directories.append(envDirectory);

        const QDir appDirectory(QCoreApplication::applicationDirPath());

        directories.append(appDirectory.filePath(QStringLiteral("ffmpeg")));
        directories.append(appDirectory.absolutePath());

        // 开发布局：<repo>/out/build/<cfg>/MediaHub  →  <repo>/third_party/ffmpeg
        // 往上走若干级去找 third_party/ffmpeg，覆盖不同深度的构建目录。
        QDir probe = appDirectory;

        for (int depth = 0; depth < 6; ++depth)
        {
            const QString candidate =
                probe.filePath(QStringLiteral("third_party/ffmpeg"));

            if (QFileInfo(candidate).isDir())
                directories.append(candidate);

            if (!probe.cdUp())
                break;
        }

        return directories;
    }

    QString FfmpegLocator::ffmpegPath()
    {
        for (const QString& directory : candidateDirectories())
        {
            const QString found = fileIn(directory, QStringLiteral("ffmpeg.exe"));

            if (!found.isEmpty())
                return found;
        }

        return findOnPath(QStringLiteral("ffmpeg"));
    }

    QString FfmpegLocator::ffprobePath()
    {
        for (const QString& directory : candidateDirectories())
        {
            const QString found = fileIn(directory, QStringLiteral("ffprobe.exe"));

            if (!found.isEmpty())
                return found;
        }

        return findOnPath(QStringLiteral("ffprobe"));
    }

    bool FfmpegLocator::isAvailable()
    {
        return !ffmpegPath().isEmpty() && !ffprobePath().isEmpty();
    }

    QString FfmpegLocator::unavailableReason()
    {
        const bool hasFfmpeg = !ffmpegPath().isEmpty();
        const bool hasProbe = !ffprobePath().isEmpty();

        if (hasFfmpeg && hasProbe)
            return QString();

        QString missing;

        if (!hasFfmpeg && !hasProbe)
            missing = QStringLiteral("ffmpeg.exe 和 ffprobe.exe");
        else if (!hasFfmpeg)
            missing = QStringLiteral("ffmpeg.exe");
        else
            missing = QStringLiteral("ffprobe.exe");

        return QStringLiteral(
            "没有找到 %1。\n\n"
            "请把 FFmpeg 的 ffmpeg.exe 与 ffprobe.exe 放到下面任意一个位置：\n"
            "  · 程序目录下的 ffmpeg 文件夹\n"
            "  · 程序目录本身\n"
            "  · 系统 PATH 中\n\n"
            "也可以设置环境变量 MEDIAHUB_FFMPEG_DIR 指向它们所在的目录。")
            .arg(missing);
    }

    QString FfmpegLocator::ffmpegVersion()
    {
        const QString executable = ffmpegPath();

        if (executable.isEmpty())
            return QString();

        QProcess process;
        process.setProgram(executable);
        process.setArguments({ QStringLiteral("-version") });
        process.start();

        if (!process.waitForStarted(5000))
            return QString();

        if (!process.waitForFinished(8000))
        {
            process.kill();
            process.waitForFinished(2000);
            return QString();
        }

        const QString output = QString::fromLocal8Bit(process.readAllStandardOutput());
        const QString firstLine = output.section(QLatin1Char('\n'), 0, 0).trimmed();

        return firstLine;
    }
}
