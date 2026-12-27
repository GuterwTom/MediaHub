#include "../Offline/FfmpegLocator.h"
#include "../Offline/OfflineVideoEnhancer.h"
#include "../Offline/VideoProbe.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QString>

#include <atomic>
#include <iostream>
#include <string>

#ifdef _WIN32
#include <windows.h>
#include <cstdio>

namespace
{
    LONG WINAPI onFatalException(EXCEPTION_POINTERS* info)
    {
        std::fprintf(stderr,
            "\n*** 未处理异常 code=0x%08lX addr=%p ***\n",
            static_cast<unsigned long>(info->ExceptionRecord->ExceptionCode),
            info->ExceptionRecord->ExceptionAddress);
        std::fflush(stderr);
        return EXCEPTION_EXECUTE_HANDLER;
    }
}
#endif

namespace
{
    using namespace MediaHub::Enhancement;

    void printUsage()
    {
        std::cerr
            << "Usage:\n"
            << "  MediaHubVideoTest.exe --check\n"
            << "  MediaHubVideoTest.exe --probe <video>\n"
            << "  MediaHubVideoTest.exe <input_video> <output_video> [options]\n"
            << "\nOptions:\n"
            << "  --model <文件名>        模型文件名，默认 RealESR-AnimeVideo-v3_x4.onnx\n"
            << "  --device cpu|gpu|auto   推理设备，默认 auto\n"
            << "  --tile <N>              分块尺寸，默认 256\n"
            << "  --overlap <N>           分块重叠，默认 32\n"
            << "  --crf <N>               输出质量 CRF（越小越好），默认 18\n"
            << "  --preset <名字>         x264 预设，默认 medium\n"
            << "  --max-frames <N>        只处理前 N 帧（快速试跑）\n";
    }
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);

#ifdef _WIN32
    SetUnhandledExceptionFilter(onFatalException);
#endif

    using namespace MediaHub::Enhancement;

    if (argc >= 2)
    {
        const QString first = QString::fromLocal8Bit(argv[1]);

        if (first == QStringLiteral("--check"))
        {
            std::cout << "ffmpeg  : "
                << (FfmpegLocator::ffmpegPath().isEmpty()
                    ? "NOT FOUND"
                    : FfmpegLocator::ffmpegPath().toStdString())
                << "\n";
            std::cout << "ffprobe : "
                << (FfmpegLocator::ffprobePath().isEmpty()
                    ? "NOT FOUND"
                    : FfmpegLocator::ffprobePath().toStdString())
                << "\n";
            std::cout << "version : "
                << FfmpegLocator::ffmpegVersion().toStdString() << "\n";
            return FfmpegLocator::isAvailable() ? 0 : 1;
        }

        if (first == QStringLiteral("--probe"))
        {
            if (argc < 3)
            {
                std::cerr << "缺少视频路径。\n";
                return 1;
            }

            VideoInfo info;
            QString error;

            if (!VideoProbe::probe(QString::fromLocal8Bit(argv[2]), info, error))
            {
                std::cerr << "probe failed: " << error.toStdString() << "\n";
                return 2;
            }

            std::cout << "codec      : " << info.videoCodec.toStdString()
                << " (" << info.pixelFormat.toStdString() << ")\n";
            std::cout << "size       : " << info.width << " x " << info.height << "\n";
            std::cout << "fps        : " << info.frameRate << "\n";
            std::cout << "duration   : " << info.durationSeconds << " s\n";
            std::cout << "frames     : " << info.frameCount
                << " (estimated " << info.estimatedFrameCount() << ")\n";
            std::cout << "audio      : "
                << (info.hasAudio ? info.audioCodec.toStdString() : "none") << "\n";
            std::cout << "summary    : " << info.summary().toStdString() << "\n";
            return 0;
        }
    }

    if (argc < 3)
    {
        printUsage();
        return 1;
    }

    const QString inputPath = QString::fromLocal8Bit(argv[1]);
    const QString outputPath = QString::fromLocal8Bit(argv[2]);

    OfflineVideoOptions options;
    options.modelPath = QDir(QCoreApplication::applicationDirPath())
        .filePath(QStringLiteral("Models/RealESR-AnimeVideo-v3_x4.onnx"));
    options.crf = 18;
    options.preset = QStringLiteral("medium");

    for (int i = 3; i < argc; ++i)
    {
        const QString argument = QString::fromLocal8Bit(argv[i]);

        if (argument == QStringLiteral("--model") && i + 1 < argc)
        {
            options.modelPath = QDir(QCoreApplication::applicationDirPath())
                .filePath(QStringLiteral("Models/") +
                          QString::fromLocal8Bit(argv[++i]));
        }
        else if (argument == QStringLiteral("--device") && i + 1 < argc)
        {
            const QString value = QString::fromLocal8Bit(argv[++i]).toLower();

            if (value == QStringLiteral("cpu"))
                options.preference = DevicePreference::Cpu;
            else if (value == QStringLiteral("gpu"))
                options.preference = DevicePreference::Gpu;
            else
                options.preference = DevicePreference::Auto;
        }
        else if (argument == QStringLiteral("--tile") && i + 1 < argc)
        {
            options.tileSize = QString::fromLocal8Bit(argv[++i]).toInt();
        }
        else if (argument == QStringLiteral("--overlap") && i + 1 < argc)
        {
            options.overlap = QString::fromLocal8Bit(argv[++i]).toInt();
        }
        else if (argument == QStringLiteral("--crf") && i + 1 < argc)
        {
            options.crf = QString::fromLocal8Bit(argv[++i]).toInt();
        }
        else if (argument == QStringLiteral("--preset") && i + 1 < argc)
        {
            options.preset = QString::fromLocal8Bit(argv[++i]);
        }
        else if (argument == QStringLiteral("--max-frames") && i + 1 < argc)
        {
            options.maxFrames = QString::fromLocal8Bit(argv[++i]).toLongLong();
        }
        else
        {
            std::cerr << "Unknown argument: " << argv[i] << "\n";
            printUsage();
            return 1;
        }
    }

    std::cout << "input  : " << inputPath.toStdString() << "\n";
    std::cout << "output : " << outputPath.toStdString() << "\n";
    std::cout << "model  : " << options.modelPath.toStdString() << "\n";

    std::atomic_bool cancel{ false };

    OfflineVideoEnhancer enhancer;

    const OfflineVideoResult result = enhancer.enhance(
        inputPath,
        outputPath,
        options,
        [](const OfflineVideoProgress& p)
        {
            std::cout << "  progress: " << p.processedFrames
                << "/" << p.totalFrames
                << " (" << static_cast<int>(p.percent()) << "%)"
                << "  " << p.averageFrameMs << " ms/frame";

            if (p.remainingSeconds >= 0.0)
                std::cout << "  eta " << static_cast<int>(p.remainingSeconds) << "s";

            std::cout << "\n";
        },
        &cancel);

    if (!result.ok)
    {
        std::cerr << "\nFAILED"
            << (result.canceled ? " (canceled)" : "")
            << ": " << result.error.toStdString() << "\n";
        return result.canceled ? 3 : 2;
    }

    std::cout << "\nDONE\n";
    std::cout << "  frames   : " << result.processedFrames << "\n";
    std::cout << "  elapsed  : " << result.elapsedSeconds << " s\n";
    std::cout << "  speed    : " << result.processedFps << " fps\n";
    std::cout << "  size     : " << result.sourceWidth << "x" << result.sourceHeight
        << " -> " << result.targetWidth << "x" << result.targetHeight << "\n";
    std::cout << "  backend  : " << result.backendName.toStdString()
        << " / " << result.deviceName.toStdString() << "\n";
    std::cout << "  output   : " << result.outputPath.toStdString() << "\n";

    return 0;
}
