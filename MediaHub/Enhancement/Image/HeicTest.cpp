// HeicTest.cpp
//
// HEIC 解码的独立验证程序。
//
// 用法：
//   MediaHubHeicTest <输入.heic> [输出.png]
//
// 不带输出参数时只探测尺寸并解码到内存，打印基本信息；
// 带输出参数时把解码结果存成 PNG，方便目视检查。

#include "HeicLoader.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QString>
#include <QStringList>

#include <cstdio>

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);

    using namespace MediaHub::Enhancement;

    const QStringList args = app.arguments();

    if (args.size() < 2)
    {
        std::printf("用法: MediaHubHeicTest <输入.heic> [输出.png]\n");
        return 2;
    }

    const QString inputPath = args.at(1);
    const QString outputPath = args.size() > 2 ? args.at(2) : QString();

    std::printf("libheif 可用: %s\n", HeicLoader::isAvailable() ? "是" : "否");

    if (!HeicLoader::isAvailable())
    {
        std::printf("原因: %s\n", qPrintable(HeicLoader::unavailableReason()));
        return 1;
    }

    // ---- 文件头嗅探 ----
    const bool bySuffix = HeicLoader::hasHeicSuffix(inputPath);
    const bool byMagic = HeicLoader::isHeicFile(inputPath);

    std::printf("文件: %s\n", qPrintable(inputPath));
    std::printf("  扩展名判定: %s\n", bySuffix ? "HEIC" : "不是");
    std::printf("  文件头判定: %s\n", byMagic ? "HEIC" : "不是");

    if (!byMagic)
    {
        std::printf("这不是 HEIC 文件。\n");
        return 1;
    }

    // ---- 只读尺寸 ----
    int width = 0;
    int height = 0;
    QString error;

    if (!HeicLoader::probeSize(inputPath, width, height, error))
    {
        std::printf("读取尺寸失败: %s\n", qPrintable(error));
        return 1;
    }

    std::printf("  尺寸: %d x %d\n", width, height);

    // ---- 完整解码 ----
    QElapsedTimer timer;
    timer.start();

    QImage image;
    if (!HeicLoader::decode(inputPath, image, error))
    {
        std::printf("解码失败: %s\n", qPrintable(error));
        return 1;
    }

    const qint64 elapsedMs = timer.elapsed();

    std::printf("  解码耗时: %lld ms\n", static_cast<long long>(elapsedMs));
    std::printf("  输出尺寸: %d x %d\n", image.width(), image.height());
    std::printf("  格式: %s\n", image.format() == QImage::Format_RGB888 ? "RGB888"
        : image.format() == QImage::Format_RGBA8888 ? "RGBA8888" : "其它");

    if (!outputPath.isEmpty())
    {
        if (image.save(outputPath, "PNG"))
            std::printf("已保存: %s\n", qPrintable(outputPath));
        else
            std::printf("保存失败: %s\n", qPrintable(outputPath));
    }

    return 0;
}
