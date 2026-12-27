
#include "ImageEnhancer.h"
#include "../Models/ModelCatalog.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QString>

#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <cstdio>

namespace
{
    LONG WINAPI onFatalException(EXCEPTION_POINTERS* info)
    {
        const DWORD code = info->ExceptionRecord->ExceptionCode;
        const void* address = info->ExceptionRecord->ExceptionAddress;

        std::fprintf(stderr,
            "\n*** 未处理异常 code=0x%08lX addr=%p ***\n",
            static_cast<unsigned long>(code),
            address);

        std::fflush(stderr);
        return EXCEPTION_EXECUTE_HANDLER;
    }
}
#endif

namespace
{
    QString formatMs(qint64 ms)
    {
        return QString::number(ms) + QStringLiteral(" ms");
    }
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);

#ifdef _WIN32
    SetUnhandledExceptionFilter(onFatalException);
#endif

    // --list-models 是单参数形式，必须在 argc 检查之前处理。
    for (int i = 1; i < argc; ++i)
    {
        if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--list-models"))
        {
            using namespace MediaHub::Enhancement;

            const auto installedModels = ModelCatalog::installed();

            std::cout << "Installed models (" << installedModels.size() << "):\n";

            for (const ModelDescriptor& model : installedModels)
            {
                std::cout << "  " << model.id.toStdString()
                    << "  | " << model.displayName.toStdString()
                    << "  | " << model.declaredScale << "x"
                    << "  | " << contentKindText(model.intendedFor).toStdString()
                    << "\n";
            }

            std::cout << "\nAll registry entries:\n";

            for (const ModelDescriptor& model : ModelCatalog::available())
            {
                const bool present = QFileInfo::exists(
                    ModelCatalog::resolvePath(model));

                std::cout << "  " << model.id.toStdString()
                    << "  | " << model.fileName.toStdString()
                    << (present ? "  [已安装]" : "  [缺失]")
                    << "\n";
            }

            return 0;
        }
    }

    if (argc < 3)
    {
        std::cerr << "Usage:\n"
            << "  MediaHubImageTest.exe <input_image> <output_image>\n"
            << "  MediaHubImageTest.exe <input_image> <output_image> --device cpu|gpu|auto\n"
            << "  MediaHubImageTest.exe <input_image> <output_image> --tile 192 --overlap 24\n"
            << "  MediaHubImageTest.exe <input_image> <output_image> --model RealESRGAN_x4plus.onnx\n"
            << "  MediaHubImageTest.exe <input_image> <output_image> --auto-model anime|live|detect --want-scale 2\n"
            << "  MediaHubImageTest.exe --list-models\n"
            << "  MediaHubImageTest.exe <input_image> <output_image> --gpu-index <N>  (--gpu-index list 列出所有显卡)\n";
        return 1;
    }

    const QString inputPath = QString::fromLocal8Bit(argv[1]);
    const QString outputPath = QString::fromLocal8Bit(argv[2]);

    MediaHub::Enhancement::DevicePreference preference =
        MediaHub::Enhancement::DevicePreference::Cpu;

    int tileSize = 192;
    int overlap = 24;

    // 默认模型仍用 RealESRGAN_x4plus；换成 4 倍以外的模型时
    // 需要同时通过 --model 指定模型文件、--scale 指定放大倍数。
    QString modelFileName = QStringLiteral("RealESRGAN_x4plus.onnx");
    int expectedScale = MediaHub::Enhancement::kImageEnhancementScale;

    // -1 = 自动挑选（独显优先）
    int gpuIndex = -1;

    // ---- 模型注册表相关 ----
    bool useAutoModel = false;
    MediaHub::Enhancement::ContentKind autoContent =
        MediaHub::Enhancement::ContentKind::Unknown;

    // 0 = 不限倍数
    int wantedScale = 0;

    for (int i = 3; i < argc; ++i)
    {
        const QString argument = QString::fromLocal8Bit(argv[i]);

        if (argument == QStringLiteral("--device") && i + 1 < argc)
        {
            const QString value = QString::fromLocal8Bit(argv[++i]).toLower();

            if (value == QStringLiteral("cpu"))
                preference = MediaHub::Enhancement::DevicePreference::Cpu;
            else if (value == QStringLiteral("gpu"))
                preference = MediaHub::Enhancement::DevicePreference::Gpu;
            else if (value == QStringLiteral("auto"))
                preference = MediaHub::Enhancement::DevicePreference::Auto;
            else
            {
                std::cerr << "Unknown --device value: " << argv[i] << "\n";
                return 1;
            }
        }
        else if (argument == QStringLiteral("--tile") && i + 1 < argc)
        {
            tileSize = QString::fromLocal8Bit(argv[++i]).toInt();
        }
        else if (argument == QStringLiteral("--overlap") && i + 1 < argc)
        {
            overlap = QString::fromLocal8Bit(argv[++i]).toInt();
        }
        else if (argument == QStringLiteral("--model") && i + 1 < argc)
        {
            modelFileName = QString::fromLocal8Bit(argv[++i]);
        }
        else if (argument == QStringLiteral("--scale") && i + 1 < argc)
        {
            expectedScale = QString::fromLocal8Bit(argv[++i]).toInt();
        }
        else if (argument == QStringLiteral("--gpu-index") && i + 1 < argc)
        {
            const QString value = QString::fromLocal8Bit(argv[++i]).trimmed();

            if (value.compare(QStringLiteral("list"), Qt::CaseInsensitive) == 0)
            {
                const auto names =
                    MediaHub::Enhancement::ImageEnhancer::availableGpuNames();

                if (names.empty())
                {
                    std::cout << "No DirectML-capable GPU found.\n";
                }
                else
                {
                    std::cout << "Available DirectML devices:\n";

                    for (size_t index = 0; index < names.size(); ++index)
                    {
                        std::cout << "  [" << index << "] "
                            << names[index] << "\n";
                    }
                }

                return 0;
            }

            bool ok = false;
            const int parsed = value.toInt(&ok);

            if (!ok)
            {
                std::cerr << "Invalid --gpu-index value: "
                    << value.toStdString() << "\n";
                return 1;
            }

            gpuIndex = parsed;
        }
        else if (argument == QStringLiteral("--auto-model") && i + 1 < argc)
        {
            // 自动选型：按内容类型 + 目标倍数从注册表里挑模型，
            // 覆盖前面 --model 指定的文件名。
            const QString value = QString::fromLocal8Bit(argv[++i]).trimmed().toLower();

            if (value == QStringLiteral("anime"))
                autoContent = MediaHub::Enhancement::ContentKind::Anime;
            else if (value == QStringLiteral("live"))
                autoContent = MediaHub::Enhancement::ContentKind::LiveAction;
            else if (value == QStringLiteral("detect"))
                autoContent = MediaHub::Enhancement::ContentKind::Unknown;
            else
            {
                std::cerr << "Unknown --auto-model value: "
                    << value.toStdString() << "\n";
                return 1;
            }

            useAutoModel = true;
        }
        else if (argument == QStringLiteral("--want-scale") && i + 1 < argc)
        {
            wantedScale = QString::fromLocal8Bit(argv[++i]).toInt();
        }
        else if (argument == QStringLiteral("--list-models"))
        {
            using namespace MediaHub::Enhancement;

            const auto installedModels = ModelCatalog::installed();

            std::cout << "Installed models (" << installedModels.size() << "):\n";

            for (const ModelDescriptor& model : installedModels)
            {
                std::cout << "  " << model.id.toStdString()
                    << "  | " << model.displayName.toStdString()
                    << "  | " << model.declaredScale << "x"
                    << "  | " << contentKindText(model.intendedFor).toStdString()
                    << "\n";
            }

            std::cout << "\nAll registry entries:\n";

            for (const ModelDescriptor& model : ModelCatalog::available())
            {
                const bool present = QFileInfo::exists(
                    ModelCatalog::resolvePath(model));

                std::cout << "  " << model.id.toStdString()
                    << "  | " << model.fileName.toStdString()
                    << (present ? "  [已安装]" : "  [缺失]")
                    << "\n";
            }

            return 0;
        }
        else
        {
            std::cerr << "Unknown argument: " << argv[i] << "\n";
            return 1;
        }
    }

    // ---- 自动选型 ----
    {
        using namespace MediaHub::Enhancement;

        if (useAutoModel || wantedScale > 0)
        {
            QImage probe(inputPath);

            ContentKind content = autoContent;

            if (content == ContentKind::Unknown && !probe.isNull())
            {
                content = ModelCatalog::classifyImage(probe);

                std::cout << "Content detected as: "
                    << contentKindText(content).toStdString() << "\n";
            }

            const auto installedModels = ModelCatalog::installed();

            if (const ModelDescriptor* picked =
                    ModelCatalog::pick(content, wantedScale, installedModels))
            {
                modelFileName = picked->fileName;
                expectedScale = picked->declaredScale;

                std::cout << "Auto-selected model: "
                    << picked->displayName.toStdString()
                    << " (" << picked->fileName.toStdString()
                    << ", " << picked->declaredScale << "x)\n";
            }
            else
            {
                std::cerr << "No installed model available.\n";
                return 1;
            }
        }
    }

    const QString modelPath = QDir(QCoreApplication::applicationDirPath())
        .filePath(QStringLiteral("Models/") + modelFileName);

    std::cout << "Loading input image...\n";

    QImage input(inputPath);

    if (input.isNull())
    {
        std::cerr << "Failed to load input image.\n";
        return 2;
    }

    std::cout << "Input size: "
        << input.width() << " x " << input.height() << "\n";

    std::cout << "Model file: " << modelPath.toStdString() << "\n";
    std::cout << "Tile size: " << tileSize
        << ", overlap: " << overlap << "\n";
    std::cout << "Expected scale: " << expectedScale << "x\n";

    QElapsedTimer loadTimer;
    loadTimer.start();

    MediaHub::Enhancement::ImageEnhancer enhancer;

    std::string error;
    std::string fallbackReason;

    std::cout << "Loading Real-ESRGAN model...\n";

    if (gpuIndex >= 0)
    {
        enhancer.setPreferredGpuIndex(gpuIndex);
    }

    if (!enhancer.loadModel(modelPath.toStdWString(), error, preference, &fallbackReason))
    {
        std::cerr << "Model loading failed: " << error << "\n";
        return 3;
    }

    const qint64 loadMs = loadTimer.elapsed();

    if (!fallbackReason.empty())
        std::cout << "Note: " << fallbackReason << "\n";

    std::cout << "Model loaded successfully.\n";
    std::cout << "Backend: " << enhancer.backendName() << "\n";
    std::cout << "Device:  " << enhancer.deviceName() << "\n";
    std::cout << "Model load time: " << formatMs(loadMs).toStdString() << "\n";

    QImage output;

    QElapsedTimer enhanceTimer;
    enhanceTimer.start();

    const int totalTiles = MediaHub::Enhancement::ImageEnhancer::estimateTileCount(
        input, tileSize);

    int lastReported = 0;

    const auto progress = [&](int value, int total) -> bool
    {
        // 每 10% 打一行，避免刷屏。
        const int percent = total > 0 ? value * 100 / total : 100;

        if (percent >= lastReported + 10 || value == total)
        {
            lastReported = percent;
            std::cout << "  progress: " << value << "/" << total
                << " (" << percent << "%)\n";
        }

        return true;
    };

    std::cout << "Enhancing image (" << totalTiles << " tiles)...\n";
    std::cout.flush();

    MediaHub::Enhancement::EnhancementTiming timing;

    if (!enhancer.enhance(input, output, error, progress, nullptr, tileSize, overlap, &timing))
    {
        std::cerr << "Enhancement failed: " << error << "\n";
        return 4;
    }

    const qint64 enhanceMs = enhanceTimer.elapsed();

    if (!output.save(outputPath))
    {
        std::cerr << "Failed to save output image.\n";
        return 5;
    }

    const double megaPixels =
        (static_cast<double>(input.width()) * input.height()) / 1'000'000.0;

    std::cout << "Enhancement completed!\n";
    std::cout << "Output size: "
        << output.width() << " x " << output.height() << "\n";
    std::cout << "Enhance time: " << formatMs(enhanceMs).toStdString() << "\n";

    // ---- 耗时分解 ----
    // prepare   = 取分块 + RGB888 -> NCHW float（纯 CPU）
    // inference = 后端 run()（含 ORT 显存上传/回读）
    // compose   = float -> QImage RGB888（纯 CPU）
    // preprocess= 整图转格式 + 补边
    if (timing.totalMs > 0)
    {
        const auto percentOf = [&timing](long long part) -> std::string
        {
            if (timing.totalMs <= 0)
                return "0.0";
            return QString::number(
                static_cast<double>(part) * 100.0 / static_cast<double>(timing.totalMs),
                'f', 1).toStdString();
        };

        const long long cpuSide =
            timing.prepareMs + timing.composeMs;

        std::cout << "\n--- timing breakdown (" << timing.tileCount << " tiles) ---\n";
        std::cout << "  preprocess : "
            << formatMs(timing.preprocessMs).toStdString()
            << " (" << percentOf(timing.preprocessMs) << "%)\n";
        std::cout << "  prepare    : "
            << formatMs(timing.prepareMs).toStdString()
            << " (" << percentOf(timing.prepareMs) << "%)\n";
        std::cout << "  inference  : "
            << formatMs(timing.inferenceMs).toStdString()
            << " (" << percentOf(timing.inferenceMs) << "%)\n";
        std::cout << "  compose    : "
            << formatMs(timing.composeMs).toStdString()
            << " (" << percentOf(timing.composeMs) << "%)\n";
        std::cout << "  ----------------------------\n";
        std::cout << "  CPU-side   : "
            << formatMs(cpuSide).toStdString()
            << " (" << percentOf(cpuSide) << "%)\n";
    }

    if (enhanceMs > 0)
    {
        std::cout << "Throughput: "
            << QString::number(megaPixels / (static_cast<double>(enhanceMs) / 1000.0), 'f', 3).toStdString()
            << " MPix/s\n";
    }

    std::cout << "Saved to: " << outputPath.toStdString() << "\n";

    enhancer.unloadModel();

    return 0;
}
