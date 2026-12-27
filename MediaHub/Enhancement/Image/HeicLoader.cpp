#include "HeicLoader.h"

#include "Core/EnhancementLog.h"

#include <QFile>
#include <QFileInfo>
#include <QStringList>

#include <cstring>
#include <memory>

#if MEDIAHUB_HAVE_HEIC
#include <libheif/heif.h>
#endif

namespace MediaHub {
namespace Enhancement {

#if MEDIAHUB_HAVE_HEIC

namespace {

/// libheif 的上下文与句柄都用 RAII 包一层，避免任何提前 return 泄漏。
struct ContextDeleter {
    void operator()(heif_context* ctx) const
    {
        if (ctx) {
            heif_context_free(ctx);
        }
    }
};

struct HandleDeleter {
    void operator()(heif_image_handle* handle) const
    {
        if (handle) {
            heif_image_handle_release(handle);
        }
    }
};

struct ImageDeleter {
    void operator()(heif_image* image) const
    {
        if (image) {
            heif_image_release(image);
        }
    }
};

using ContextPtr = std::unique_ptr<heif_context, ContextDeleter>;
using HandlePtr = std::unique_ptr<heif_image_handle, HandleDeleter>;
using ImagePtr = std::unique_ptr<heif_image, ImageDeleter>;

/// 把 heif_error 转成中文错误文本。
QString describeHeifError(const heif_error& error, const QString& stage)
{
    QString message = error.message ? QString::fromUtf8(error.message) : QStringLiteral("(无详细信息)");
    return QStringLiteral("%1失败（错误码 %2）：%3")
        .arg(stage)
        .arg(static_cast<int>(error.code))
        .arg(message);
}

/// libheif 只接受 UTF-8 路径，这里做一次转换。
QByteArray toUtf8Path(const QString& path)
{
    return path.toUtf8();
}

} // namespace

bool HeicLoader::isAvailable()
{
#if MEDIAHUB_HAVE_HEIC
    return true;
#else
    return false;
#endif
}

QString HeicLoader::unavailableReason()
{
#if MEDIAHUB_HAVE_HEIC
    return QString();
#else
    return QStringLiteral("当前构建未集成 libheif，无法解码 HEIC / HEIF 图片。"
                          "请确认 third_party/libheif 目录存在后重新配置构建。");
#endif
}

bool HeicLoader::hasHeicSuffix(const QString& filePath)
{
    static const QStringList suffixes = {
        QStringLiteral("heic"),
        QStringLiteral("heif"),
        QStringLiteral("hif"),
    };

    const QString suffix = QFileInfo(filePath).suffix().toLower();
    return suffixes.contains(suffix);
}

bool HeicLoader::isHeicData(const QByteArray& header)
{
    // ISO BMFF 的结构：前 4 字节是 box 长度，紧接着 4 字节是 box 类型。
    // HEIC 的第一个 box 几乎总是 ftyp，其 major_brand 形如 heic / heix / mif1 / msf1。
    if (header.size() < 12) {
        return false;
    }

    const char* data = header.constData();

    if (std::memcmp(data + 4, "ftyp", 4) != 0) {
        return false;
    }

    const char* brand = data + 8;

    static const char* const kBrands[] = {
        "heic", "heix", "hevc", "hevx",
        "heim", "heis", "hevm", "hevs",
        "mif1", "msf1",
    };

    for (const char* candidate : kBrands) {
        if (std::memcmp(brand, candidate, 4) == 0) {
            return true;
        }
    }

    return false;
}

bool HeicLoader::isHeicFile(const QString& filePath)
{
    if (hasHeicSuffix(filePath)) {
        return true;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    // 只需要前 64 字节就能判断 ftyp 与 major_brand。
    const QByteArray header = file.read(64);
    file.close();

    return isHeicData(header);
}

bool HeicLoader::looksLikeImageData(const QByteArray& header)
{
    if (header.size() < 12) {
        return false;
    }

    const unsigned char* d = reinterpret_cast<const unsigned char*>(header.constData());

    // PNG: 89 50 4E 47 0D 0A 1A 0A
    if (d[0] == 0x89 && d[1] == 0x50 && d[2] == 0x4E && d[3] == 0x47
        && d[4] == 0x0D && d[5] == 0x0A && d[6] == 0x1A && d[7] == 0x0A) {
        return true;
    }

    // JPEG: FF D8 FF
    if (d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) {
        return true;
    }

    // GIF: "GIF87a" / "GIF89a"
    if (std::memcmp(d, "GIF8", 4) == 0) {
        return true;
    }

    // BMP: "BM"
    if (d[0] == 'B' && d[1] == 'M') {
        return true;
    }

    // WebP: "RIFF" .... "WEBP"
    if (std::memcmp(d, "RIFF", 4) == 0 && std::memcmp(d + 8, "WEBP", 4) == 0) {
        return true;
    }

    // TIFF: "II*\0" / "MM\0*"
    if ((d[0] == 'I' && d[1] == 'I' && d[2] == 0x2A && d[3] == 0x00)
        || (d[0] == 'M' && d[1] == 'M' && d[2] == 0x00 && d[3] == 0x2A)) {
        return true;
    }

    // ICO: 00 00 01 00
    if (d[0] == 0x00 && d[1] == 0x00 && d[2] == 0x01 && d[3] == 0x00) {
        return true;
    }

    // HEIC / HEIF：ISO BMFF 的 ftyp box
    if (isHeicData(header)) {
        return true;
    }

    // AVIF：同样是 ftyp，但 brand 是 avif / avis，Qt 6.12 自带解码器
    if (std::memcmp(d + 4, "ftyp", 4) == 0) {
        const char* brand = header.constData() + 8;
        if (std::memcmp(brand, "avif", 4) == 0 || std::memcmp(brand, "avis", 4) == 0) {
            return true;
        }
    }

    return false;
}

bool HeicLoader::looksLikeImageFile(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    const QByteArray header = file.read(64);
    file.close();

    return looksLikeImageData(header);
}

QString HeicLoader::describeFormat(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return QStringLiteral("无法打开文件");
    }

    const QByteArray header = file.read(64);
    file.close();

    if (header.size() < 12) {
        return QStringLiteral("文件太小，不是有效图片");
    }

    const unsigned char* d = reinterpret_cast<const unsigned char*>(header.constData());

    if (isHeicData(header)) {
        return QStringLiteral("HEIC（iPhone 照片）");
    }
    if (std::memcmp(d + 4, "ftyp", 4) == 0) {
        const char* brand = header.constData() + 8;
        if (std::memcmp(brand, "avif", 4) == 0 || std::memcmp(brand, "avis", 4) == 0) {
            return QStringLiteral("AVIF");
        }
        if (std::memcmp(brand, "qt  ", 4) == 0) {
            return QStringLiteral("QuickTime 视频");
        }
        if (std::memcmp(brand, "isom", 4) == 0 || std::memcmp(brand, "mp42", 4) == 0
            || std::memcmp(brand, "M4V ", 4) == 0) {
            return QStringLiteral("MP4 视频");
        }
        return QStringLiteral("其它 ISO BMFF 格式");
    }
    if (d[0] == 'P' && d[1] <= '6' && d[1] >= '1') {
        return QStringLiteral("PNM");
    }
    if (d[0] == 0xFF && d[1] == 0xD8) {
        return QStringLiteral("JPEG");
    }
    if (d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G') {
        return QStringLiteral("PNG");
    }
    if (d[0] == 'P' && d[1] == 'K') {
        return QStringLiteral("ZIP 压缩包");
    }
    if (d[0] == 0x25 && d[1] == 0x50 && d[2] == 0x44 && d[3] == 0x46) {
        return QStringLiteral("PDF");
    }
    if (d[0] == 0xD0 && d[1] == 0xCF) {
        return QStringLiteral("Office 文档（旧格式）");
    }
    if (d[0] == 'R' && d[1] == 'a' && d[2] == 'r') {
        return QStringLiteral("RAR 压缩包");
    }
    if (d[0] == 0x1F && d[1] == 0x8B) {
        return QStringLiteral("GZip 压缩包");
    }
    if (d[0] == 'B' && d[1] == 'M') {
        return QStringLiteral("BMP");
    }
    if (std::memcmp(d, "GIF8", 4) == 0) {
        return QStringLiteral("GIF");
    }
    if (std::memcmp(d, "RIFF", 4) == 0 && std::memcmp(d + 8, "WEBP", 4) == 0) {
        return QStringLiteral("WebP");
    }
    if ((d[0] == 'I' && d[1] == 'I' && d[2] == 0x2A) || (d[0] == 'M' && d[1] == 'M' && d[2] == 0x00)) {
        return QStringLiteral("TIFF");
    }
    if (d[0] == 0xEF && d[1] == 0xBB && d[2] == 0xBF) {
        return QStringLiteral("UTF-8 文本");
    }

    // 全可打印字符基本就是文本。
    bool printable = true;
    for (int i = 0; i < 16 && i < header.size(); ++i) {
        const unsigned char c = d[i];
        if (c != '\t' && c != '\n' && c != '\r' && (c < 0x20 || c > 0x7E)) {
            printable = false;
            break;
        }
    }
    if (printable) {
        return QStringLiteral("文本文件");
    }

    return QStringLiteral("未知格式");
}

bool HeicLoader::probeSize(const QString& filePath, int& width, int& height, QString& error)
{
    width = 0;
    height = 0;

    ContextPtr context(heif_context_alloc());
    if (!context) {
        error = QStringLiteral("libheif 上下文创建失败（内存不足）。");
        return false;
    }

    const QByteArray path = toUtf8Path(filePath);
    heif_error result = heif_context_read_from_file(context.get(), path.constData(), nullptr);
    if (result.code != heif_error_Ok) {
        error = describeHeifError(result, QStringLiteral("读取 HEIC 文件"));
        return false;
    }

    heif_image_handle* rawHandle = nullptr;
    result = heif_context_get_primary_image_handle(context.get(), &rawHandle);
    if (result.code != heif_error_Ok) {
        error = describeHeifError(result, QStringLiteral("获取 HEIC 主图像"));
        return false;
    }

    HandlePtr handle(rawHandle);
    width = heif_image_handle_get_width(handle.get());
    height = heif_image_handle_get_height(handle.get());

    if (width <= 0 || height <= 0) {
        error = QStringLiteral("HEIC 文件里的图像尺寸无效。");
        return false;
    }

    return true;
}

bool HeicLoader::decode(const QString& filePath, QImage& out, QString& error)
{
    out = QImage();

    ContextPtr context(heif_context_alloc());
    if (!context) {
        error = QStringLiteral("libheif 上下文创建失败（内存不足）。");
        return false;
    }

    const QByteArray path = toUtf8Path(filePath);
    heif_error result = heif_context_read_from_file(context.get(), path.constData(), nullptr);
    if (result.code != heif_error_Ok) {
        error = describeHeifError(result, QStringLiteral("读取 HEIC 文件"));
        return false;
    }

    heif_image_handle* rawHandle = nullptr;
    result = heif_context_get_primary_image_handle(context.get(), &rawHandle);
    if (result.code != heif_error_Ok) {
        error = describeHeifError(result, QStringLiteral("获取 HEIC 主图像"));
        return false;
    }

    HandlePtr handle(rawHandle);

    const int width = heif_image_handle_get_width(handle.get());
    const int height = heif_image_handle_get_height(handle.get());
    if (width <= 0 || height <= 0) {
        error = QStringLiteral("HEIC 文件里的图像尺寸无效。");
        return false;
    }

    const bool hasAlpha = heif_image_handle_has_alpha_channel(handle.get()) != 0;

    // 统一解成 8 位 RGB(A)。HDR / 10bit 内容也先转成 8 位，
    // 因为后续的 AI 增强管线本来就是按 8 位 RGB 工作的。
    heif_decoding_options* options = heif_decoding_options_alloc();
    if (options) {
        options->convert_hdr_to_8bit = 1;
    }

    heif_image* rawImage = nullptr;
    result = heif_decode_image(handle.get(),
                               &rawImage,
                               heif_colorspace_RGB,
                               hasAlpha ? heif_chroma_interleaved_RGBA
                                        : heif_chroma_interleaved_RGB,
                               options);

    if (options) {
        heif_decoding_options_free(options);
    }

    if (result.code != heif_error_Ok) {
        error = describeHeifError(result, QStringLiteral("解码 HEIC 像素数据"));
        return false;
    }

    ImagePtr image(rawImage);

    int stride = 0;
    const uint8_t* plane = heif_image_get_plane_readonly(
        image.get(), heif_channel_interleaved, &stride);
    if (!plane || stride <= 0) {
        error = QStringLiteral("HEIC 解码结果无法读取像素平面。");
        return false;
    }

    const int bytesPerPixel = hasAlpha ? 4 : 3;

    // libheif 的 interleaved_RGB(A) 是 R,G,B(,A) 顺序，
    // 正好和 QImage::Format_RGB888 / Format_RGBA8888 一致。
    if (hasAlpha) {
        QImage decoded(width, height, QImage::Format_RGBA8888);
        if (decoded.isNull()) {
            error = QStringLiteral("内存不足，无法为 %1 × %2 的 HEIC 图像分配缓冲区。")
                        .arg(width)
                        .arg(height);
            return false;
        }

        const int rowBytes = width * bytesPerPixel;
        for (int y = 0; y < height; ++y) {
            std::memcpy(decoded.scanLine(y), plane + static_cast<qsizetype>(y) * stride, rowBytes);
        }
        out = decoded;
    } else {
        QImage decoded(width, height, QImage::Format_RGB888);
        if (decoded.isNull()) {
            error = QStringLiteral("内存不足，无法为 %1 × %2 的 HEIC 图像分配缓冲区。")
                        .arg(width)
                        .arg(height);
            return false;
        }

        const int rowBytes = width * bytesPerPixel;
        for (int y = 0; y < height; ++y) {
            std::memcpy(decoded.scanLine(y), plane + static_cast<qsizetype>(y) * stride, rowBytes);
        }
        out = decoded;
    }

    EnhancementLog::info(
        QStringLiteral("HEIC 解码完成：%1（%2 × %3%4）")
            .arg(QFileInfo(filePath).fileName())
            .arg(width)
            .arg(height)
            .arg(hasAlpha ? QStringLiteral("，含透明通道") : QString())
            .toStdString());

    return true;
}

#else // !MEDIAHUB_HAVE_HEIC

// 未启用 HEIC 时（例如 Debug 配置：third_party 只有 Release 版 heif.lib，
// 链接不上），这几个函数必须给出「不支持」的答复，否则调用方会 LNK2019
// ——以前从没在 Debug 下编过，所以一直没暴露。
bool HeicLoader::isAvailable()
{
    return false;
}

QString HeicLoader::unavailableReason()
{
    return QStringLiteral("这个构建（Debug）没有集成 libheif：third_party 里的 "
                          "heif.lib 是 Release 版，和 Debug 的 /MDd 运行时对不上，"
                          "链接会失败。要看 HEIC 请用 x64 Release 配置。");
}

bool HeicLoader::hasHeicSuffix(const QString& filePath)
{
    static const QStringList suffixes = {
        QStringLiteral("heic"), QStringLiteral("heif"), QStringLiteral("hif"),
        QStringLiteral("avif"),
    };
    return suffixes.contains(QFileInfo(filePath).suffix().toLower());
}

// ftyp 还是能认出来，但没解码能力，一律按"不支持"处理，
// 让上层走「格式不支持」的提示，而不是当成 JPG 硬解。
bool HeicLoader::isHeicData(const QByteArray& header)
{
    Q_UNUSED(header);
    return false;
}

bool HeicLoader::isHeicFile(const QString& filePath)
{
    Q_UNUSED(filePath);
    return false;
}

// 内容嗅探不依赖 libheif，未启用 HEIC 时也照常工作，
// 这样「格式不支持的图片」仍然能被正确识别出来并给出清晰提示。
bool HeicLoader::looksLikeImageData(const QByteArray& header)
{
    if (header.size() < 12) {
        return false;
    }

    const unsigned char* d = reinterpret_cast<const unsigned char*>(header.constData());

    // PNG: 89 50 4E 47 0D 0A 1A 0A
    if (d[0] == 0x89 && d[1] == 0x50 && d[2] == 0x4E && d[3] == 0x47
        && d[4] == 0x0D && d[5] == 0x0A && d[6] == 0x1A && d[7] == 0x0A) {
        return true;
    }

    // JPEG: FF D8 FF
    if (d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) {
        return true;
    }

    // GIF: "GIF87a" / "GIF89a"
    if (std::memcmp(d, "GIF8", 4) == 0) {
        return true;
    }

    // BMP: "BM"
    if (d[0] == 'B' && d[1] == 'M') {
        return true;
    }

    // WebP: "RIFF" .... "WEBP"
    if (std::memcmp(d, "RIFF", 4) == 0 && std::memcmp(d + 8, "WEBP", 4) == 0) {
        return true;
    }

    // TIFF: "II*\0" / "MM\0*"
    if ((d[0] == 'I' && d[1] == 'I' && d[2] == 0x2A && d[3] == 0x00)
        || (d[0] == 'M' && d[1] == 'M' && d[2] == 0x00 && d[3] == 0x2A)) {
        return true;
    }

    // ICO: 00 00 01 00
    if (d[0] == 0x00 && d[1] == 0x00 && d[2] == 0x01 && d[3] == 0x00) {
        return true;
    }

    // HEIC / HEIF：ISO BMFF 的 ftyp box
    if (isHeicData(header)) {
        return true;
    }

    // AVIF：同样是 ftyp，但 brand 是 avif / avis，Qt 6.12 自带解码器
    if (std::memcmp(d + 4, "ftyp", 4) == 0) {
        const char* brand = header.constData() + 8;
        if (std::memcmp(brand, "avif", 4) == 0 || std::memcmp(brand, "avis", 4) == 0) {
            return true;
        }
    }

    return false;
}

bool HeicLoader::looksLikeImageFile(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    const QByteArray header = file.read(64);
    file.close();

    return looksLikeImageData(header);
}

QString HeicLoader::describeFormat(const QString& filePath)
{
    // 未启用 HEIC 时无法读取任何格式信息，
    // 但为了给用户清楚的提示，这里仍然做基本的魔数判断。
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return QStringLiteral("无法打开文件");
    }

    const QByteArray header = file.read(64);
    file.close();

    if (header.size() < 12) {
        return QStringLiteral("文件太小，不是有效图片");
    }

    const unsigned char* d = reinterpret_cast<const unsigned char*>(header.constData());

    if (std::memcmp(d + 4, "ftyp", 4) == 0) {
        const char* brand = header.constData() + 8;
        if (std::memcmp(brand, "heic", 4) == 0 || std::memcmp(brand, "heix", 4) == 0
            || std::memcmp(brand, "mif1", 4) == 0 || std::memcmp(brand, "msf1", 4) == 0) {
            return QStringLiteral("HEIC（iPhone 照片，当前构建未启用解码器）");
        }
        if (std::memcmp(brand, "avif", 4) == 0) {
            return QStringLiteral("AVIF");
        }
        return QStringLiteral("其它 ISO BMFF 格式");
    }

    if (d[0] == 0xFF && d[1] == 0xD8) {
        return QStringLiteral("JPEG");
    }
    if (std::memcmp(d, "PK", 2) == 0) {
        return QStringLiteral("ZIP 压缩包");
    }

    return QStringLiteral("未知格式");
}

bool HeicLoader::probeSize(const QString& filePath, int& width, int& height, QString& error)
{
    Q_UNUSED(filePath)
    width = 0;
    height = 0;
    error = unavailableReason();
    return false;
}

bool HeicLoader::decode(const QString& filePath, QImage& out, QString& error)
{
    Q_UNUSED(filePath)
    out = QImage();
    error = unavailableReason();
    return false;
}

#endif // MEDIAHUB_HAVE_HEIC

} // namespace Enhancement
} // namespace MediaHub
