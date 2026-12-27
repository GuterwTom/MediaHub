// FormatDetectTest.cpp
//
// 格式识别验证程序。
//
// 用法：
//   MediaHubFormatTest <文件或目录> [...]
//
// 对每个文件打印：
//   - 是否被识别为图片（looksLikeImageFile）
//   - 实际格式描述（describeFormat）
//
// 用来确认「扩展名不可信」这条规则的覆盖面。

#include "HeicLoader.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QStringList>

#include <cstdio>

namespace {

void testOne(const QString& path)
{
    using MediaHub::Enhancement::HeicLoader;

    const QFileInfo info(path);
    const bool recognized = HeicLoader::looksLikeImageFile(path);
    const QString format = HeicLoader::describeFormat(path);

    std::printf("%-6s %-22s %s\n",
        recognized ? "[收]" : "[拒]",
        qPrintable(format),
        qPrintable(info.fileName()));
}

} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);

    const QStringList args = app.arguments();

    if (args.size() < 2)
    {
        std::printf("用法: MediaHubFormatTest <文件或目录> [...]\n");
        return 2;
    }

    std::printf("libheif 可用: %s\n\n",
        MediaHub::Enhancement::HeicLoader::isAvailable() ? "是" : "否");

    for (int i = 1; i < args.size(); ++i)
    {
        const QFileInfo info(args.at(i));

        if (info.isDir())
        {
            const QFileInfoList entries = QDir(args.at(i)).entryInfoList(
                QDir::Files | QDir::NoDotAndDotDot, QDir::Name);

            for (const QFileInfo& entry : entries)
                testOne(entry.absoluteFilePath());
        }
        else if (info.exists())
        {
            testOne(info.absoluteFilePath());
        }
        else
        {
            std::printf("[缺失] %s\n", qPrintable(args.at(i)));
        }
    }

    return 0;
}
