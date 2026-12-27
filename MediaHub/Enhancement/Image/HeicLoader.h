#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>

namespace MediaHub {
namespace Enhancement {

/**
 * HEIC / HEIF 图片解码器（基于 libheif + libde265）。
 *
 * Qt 6 官方不带 HEIC 解码器（HEVC 有专利，无法随 Qt 分发），
 * 而 iPhone 拍的照片默认就是 HEIC，所以这里自己集成一份。
 *
 * 设计要点：
 *   - 只依赖 libde265 解码器，不引入 x265 / aom / dav1d，
 *     因此可以直接静态链接，不产生额外 DLL。
 *   - 除了按扩展名识别，还提供 isHeicData() 做文件头嗅探，
 *     用来处理「扩展名是 .jpg 但内容其实是 HEIC」这种情况
 *     （从浏览器下载时经常被这样改名）。
 */
class HeicLoader
{
public:
    /// 编译时是否真的链接了 libheif。没有链接时所有接口安全降级。
    static bool isAvailable();

    /// 不可用时的原因，可直接显示给用户。
    static QString unavailableReason();

    /// 通过文件头嗅探判断是否为 HEIC / HEIF。
    /// 只看前若干个字节的 ftyp box，不读整个文件。
    static bool isHeicData(const QByteArray& header);

    /// 同上，从磁盘读取文件头后判断。
    static bool isHeicFile(const QString& filePath);

    /// 扩展名是否属于 HEIC 家族（.heic / .heif / .hif）。
    static bool hasHeicSuffix(const QString& filePath);

    /**
     * 文件内容嗅探：这个文件到底是不是一张「能解码的图片」。
     *
     * 判断只看文件头魔数，完全忽略扩展名。这样即使文件被改名
     * （例如从浏览器下载时 HEIC 被存成 .jpg），也仍然能被识别。
     *
     * @param header 文件开头至少 32 字节（建议读 64 字节）
     */
    static bool looksLikeImageData(const QByteArray& header);

    /// 同上，从磁盘读取文件头后判断。
    static bool looksLikeImageFile(const QString& filePath);

    /**
     * 用中文描述文件的实际格式，用于出错时告诉用户「这是什么」。
     *
     * 例："HEIC（iPhone 照片）"、"PNG"、"未知格式"。
     * 判断依据是文件头，与扩展名无关。
     */
    static QString describeFormat(const QString& filePath);

    /**
     * 解码为 QImage。
     *
     * @param filePath 输入文件路径
     * @param out      成功时写入解码结果（已转为 RGB888 / ARGB32）
     * @param error    失败时写入中文错误说明
     * @return 是否成功
     */
    static bool decode(const QString& filePath, QImage& out, QString& error);

    /// 只读取尺寸信息，不解码像素。用于快速预览或过滤。
    static bool probeSize(const QString& filePath, int& width, int& height, QString& error);
};

} // namespace Enhancement
} // namespace MediaHub
