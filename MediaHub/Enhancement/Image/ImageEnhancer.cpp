#include "ImageEnhancer.h"

#include "../Core/EnhancementLog.h"

#include <QElapsedTimer>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <string>

namespace MediaHub
{
namespace Enhancement
{
    namespace
    {
        constexpr float kInv255 = 1.0f / 255.0f;

        // 校验放大后的尺寸是否可表示，同时避免 int 溢出。
        bool checkedImageSize(
            int width,
            int height,
            int scale,
            int& outputWidth,
            int& outputHeight)
        {
            const long long scaledWidth =
                static_cast<long long>(width) * scale;

            const long long scaledHeight =
                static_cast<long long>(height) * scale;

            constexpr long long kLimit = 1LL << 20; // 单边 1048576 像素

            if (scaledWidth <= 0 || scaledHeight <= 0 ||
                scaledWidth > kLimit || scaledHeight > kLimit)
            {
                return false;
            }

            outputWidth = static_cast<int>(scaledWidth);
            outputHeight = static_cast<int>(scaledHeight);

            return true;
        }

        // RGB888 分块 → NCHW float[0,1] 张量。
        bool makeInputTensor(const QImage& tile, Tensor& tensor)
        {
            if (tile.isNull())
                return false;

            const int width = tile.width();
            const int height = tile.height();

            const size_t planeSize =
                static_cast<size_t>(width) * static_cast<size_t>(height);

            if (planeSize > std::numeric_limits<size_t>::max() / 3)
                return false;

            tensor.shape = {
                1,
                3,
                static_cast<int64_t>(height),
                static_cast<int64_t>(width)};

            tensor.data.assign(planeSize * 3, 0.0f);

            for (int y = 0; y < height; ++y)
            {
                const uchar* row = tile.constScanLine(y);

                const size_t rowOffset = static_cast<size_t>(y) * width;

                for (int x = 0; x < width; ++x)
                {
                    const size_t index = rowOffset + x;

                    const uchar* pixel = row + static_cast<size_t>(x) * 3;

                    tensor.data[index] =
                        static_cast<float>(pixel[0]) * kInv255;

                    tensor.data[planeSize + index] =
                        static_cast<float>(pixel[1]) * kInv255;

                    tensor.data[planeSize * 2 + index] =
                        static_cast<float>(pixel[2]) * kInv255;
                }
            }

            return true;
        }

        // 四周各外扩 padding 像素，边缘用最外圈像素延展（clamp）。
        //
        // 目的：让"取块窗口"永远落在图内，边缘块也能拿到完整的
        // 上下文，而不是补一圈黑边导致画面边缘发暗。
        QImage padImage(const QImage& image, int padding)
        {
            if (padding <= 0 || image.isNull())
                return image;

            const int width = image.width();
            const int height = image.height();

            QImage padded(
                width + padding * 2,
                height + padding * 2,
                image.format());

            if (padded.isNull())
                return image;

            for (int y = 0; y < padded.height(); ++y)
            {
                // 把目标行坐标映射回原图行（clamp 到 [0, height-1]）
                const int sourceY = std::clamp(y - padding, 0, height - 1);

                const uchar* sourceRow = image.constScanLine(sourceY);
                uchar* destinationRow = padded.scanLine(y);

                const int sourceStride = image.bytesPerLine();

                // 左侧填充：整段用首列像素颜色铺开
                for (int x = 0; x < padding; ++x)
                {
                    destinationRow[x * 3 + 0] = sourceRow[0];
                    destinationRow[x * 3 + 1] = sourceRow[1];
                    destinationRow[x * 3 + 2] = sourceRow[2];
                }

                // 中间原图
                uchar* middle = destinationRow + static_cast<size_t>(padding) * 3;

                if (sourceStride == width * 3)
                {
                    std::copy_n(sourceRow, static_cast<size_t>(width) * 3, middle);
                }
                else
                {
                    for (int x = 0; x < width; ++x)
                    {
                        const uchar* pixel = sourceRow + static_cast<size_t>(x) * 3;

                        middle[x * 3 + 0] = pixel[0];
                        middle[x * 3 + 1] = pixel[1];
                        middle[x * 3 + 2] = pixel[2];
                    }
                }

                // 右侧填充：整段用末列像素颜色铺开
                const uchar* lastPixel = sourceRow + static_cast<size_t>(width - 1) * 3;

                uchar* right = middle + static_cast<size_t>(width) * 3;

                for (int x = 0; x < padding; ++x)
                {
                    right[x * 3 + 0] = lastPixel[0];
                    right[x * 3 + 1] = lastPixel[1];
                    right[x * 3 + 2] = lastPixel[2];
                }
            }

            return padded;
        }

        // 从（已补边的）source 上取一块固定 tileSize×tileSize 的分块。
        //
        // 尺寸恒定是 DirectML 的硬要求：
        // GPU 会话按 tileSize 固定了输入宽高，
        // 只要有一个分块的尺寸不同，整个推理就会失败。
        bool makeFixedTile(
            const QImage& source,
            int tileX,
            int tileY,
            int tileSize,
            QImage& tile)
        {
            if (tileX < 0 || tileY < 0 ||
                tileX + tileSize > source.width() ||
                tileY + tileSize > source.height())
            {
                return false;
            }

            tile = source.copy(tileX, tileY, tileSize, tileSize);

            return !tile.isNull();
        }
    }

    ImageEnhancer::ImageEnhancer() = default;

    ImageEnhancer::~ImageEnhancer()
    {
        unloadModel();
    }

    void ImageEnhancer::setPreferredGpuIndex(int index)
    {
        // 必须在 initialize() 之前生效，所以只记录到引擎上，
        // loadModel() 里 initialize() 会读这个值。
        m_engine.setPreferredGpuIndex(index);
    }

    std::vector<std::string> ImageEnhancer::availableGpuNames()
    {
        return EnhancementEngine::availableGpuNames();
    }

    bool ImageEnhancer::loadModel(
        const std::wstring& modelPath,
        std::string& error,
        DevicePreference preference,
        std::string* fallbackReason)
    {
        error.clear();

        // 记住模型路径：分块尺寸在 enhance() 时才知道，
        // 而 DirectML 会话必须按分块尺寸构建，
        // 所以这里先按默认尺寸建会话，尺寸变化时再重建。
        m_modelPath = modelPath;
        m_loadedTileSize = kDefaultTileSize;

        if (!m_engine.initialize(preference, fallbackReason))
        {
            error = "推理后端初始化失败。";
            return false;
        }

        m_engine.setPreferredTileSize(m_loadedTileSize);

        if (!m_engine.loadModel(modelPath, error))
        {
            if (!error.empty())
                error = "模型加载失败：" + error;
            else
                error = "模型加载失败。";

            return false;
        }

        EnhancementLog::info(
            "图片增强引擎就绪：后端=" + m_engine.backendName() +
            "，设备=" + m_engine.deviceName());

        // 从文件名里取一个可读的模型名，供界面显示。
        // 例如 "RealESR-AnimeVideo-v3_x4.onnx" → "RealESR-AnimeVideo-v3_x4"
        {
            QString displayName = QString::fromStdWString(modelPath);

            const int slash = displayName.lastIndexOf(QLatin1Char('/'));

            if (slash >= 0)
                displayName = displayName.mid(slash + 1);

            const int backslash = displayName.lastIndexOf(QLatin1Char('\\'));

            if (backslash >= 0)
                displayName = displayName.mid(backslash + 1);

            const int dot = displayName.lastIndexOf(QLatin1Char('.'));

            if (dot > 0)
                displayName = displayName.left(dot);

            m_modelDisplayName = displayName;
        }

        return true;
    }

    int ImageEnhancer::scale() const
    {
        const int detected = m_engine.scale();

        return detected > 0 ? detected : kImageEnhancementScale;
    }

    QString ImageEnhancer::modelName() const
    {
        return m_modelDisplayName.isEmpty()
            ? QStringLiteral("Real-ESRGAN")
            : m_modelDisplayName;
    }

    bool ImageEnhancer::ensureSessionTileSize(int tileSize)
    {
        if (tileSize == m_loadedTileSize)
            return true;

        if (!m_engine.isUsingGpu())
        {
            // CPU 会话支持动态宽高，不需要按尺寸重建。
            m_loadedTileSize = tileSize;
            return true;
        }

        if (m_modelPath.empty())
            return false;

        EnhancementLog::info(
            "分块尺寸变化（" + std::to_string(m_loadedTileSize) + " → " +
            std::to_string(tileSize) + "），重建 GPU 推理会话。");

        m_engine.unloadModel();
        m_engine.setPreferredTileSize(tileSize);

        std::string error;

        if (!m_engine.loadModel(m_modelPath, error))
        {
            EnhancementLog::error("重建 GPU 推理会话失败：" + error);

            // 恢复原尺寸的会话，尽量让调用方还能继续用。
            m_engine.setPreferredTileSize(m_loadedTileSize);

            std::string ignored;
            m_engine.loadModel(m_modelPath, ignored);

            return false;
        }

        m_loadedTileSize = tileSize;

        return true;
    }

    bool ImageEnhancer::enhance(
        const QImage& input,
        QImage& output,
        std::string& error,
        ProgressCallback progress,
        const std::atomic_bool* cancel,
        int tileSize,
        int overlap,
        EnhancementTiming* timing)
    {
        error.clear();
        output = QImage();

        if (timing)
            timing->reset();

        if (!m_engine.isReady())
        {
            error = "模型尚未加载。";
            return false;
        }

        if (input.isNull())
        {
            error = "输入图片为空。";
            return false;
        }

        if (tileSize < 32 || overlap < 0 || overlap * 2 >= tileSize)
        {
            error = "分块尺寸或重叠像素参数非法。";
            return false;
        }

        const int sourceWidth = input.width();
        const int sourceHeight = input.height();

        // 放大倍数由当前加载的模型决定（4x 模型为 4，2x 模型为 2），
        // 不再假定一定是 4 倍。
        const int scale = static_cast<int>(m_engine.scale());

        if (scale <= 0)
        {
            error = "模型放大倍数无效（需要先成功加载模型）。";
            return false;
        }

        int outputWidth = 0;
        int outputHeight = 0;

        if (!checkedImageSize(sourceWidth, sourceHeight, scale, outputWidth, outputHeight))
        {
            error = "图片尺寸超出可处理范围（" + std::to_string(scale) +
                " 倍放大后单边超过 1048576 像素）。";
            return false;
        }

        if (!ensureSessionTileSize(tileSize))
        {
            error = "GPU 推理会话无法适配新的分块尺寸。";
            return false;
        }

        // 统一成 RGB888。已经是该格式时 convertToFormat 不会拷贝。
        QElapsedTimer preprocessTimer;
        preprocessTimer.start();

        const QImage rgbSource = input.convertToFormat(QImage::Format_RGB888);

        // 每块能"净"覆盖的核心区宽度上限：patch 尺寸固定，
        // 核心区两侧还要各留 overlap 像素上下文。
        const int maxCore = tileSize - overlap * 2;

        const int columns = (sourceWidth + maxCore - 1) / maxCore;
        const int rows = (sourceHeight + maxCore - 1) / maxCore;

        // ---- 分块几何 ----
        //
        // 坐标系约定：
        //   * 输出坐标 = 原图坐标 * SCALE。
        //   * 第 (column,row) 块负责写回输出里的核心区域
        //     [tileX, tileX+coreW) x [tileY, tileY+coreH)（原图坐标），
        //     其中 tileX = column*B，B 是"步进"，见下。
        //
        // 为了给核心区提供上下文，patch 在核心区四周各多取 overlap 像素：
        //   patch 原点（原图坐标）= (tileX - overlap, tileY - overlap)
        //   patch 尺寸固定 = tileSize
        // 因此核心区在 patch 内的偏移恒为 overlap*SCALE，
        // 与 pad、tileX 全部无关 —— 这正是 DirectML 需要的"尺寸恒定"。
        //
        // 步进 B 的选择要满足两件事：
        //   1) B <= tileSize - 2*overlap，否则核心区宽于 patch 装不下；
        //   2) 最后一块的核心区也要落在 patch 内。
        // 取 B = tileSize - 2*overlap 可以让块数最少（GPU 上块数即开销），
        // 但最后一块可能只剩很少一点核心区、甚至核心区为空。
        // 因此改用"按原图尺寸均分"的步进：B = ceil(sourceSize / blocks)，
        // 保证最后一块的核心区接近满块。
        // 步进直接取 maxCore：相邻核心区严格相接、不重叠。
        // 若像早期那样用 ceil(source/blocks) 均分，step 会小于 maxCore，
        // 相邻核心区互相重叠最多 (maxCore-step) 像素，而 copy 是顺序覆盖的
        // —— 后一块的 patch 上下文（overlap 只有 32px，远小于感受野）
        // 会盖掉前一块已经算好的边缘，产生竖/横条接缝。
        const int stepX = maxCore;
        const int stepY = maxCore;

        // 补边量：patch 原点可能落在原图之外（第一块是 -overlap，
        // 最后一块右侧最多超出 stepX + overlap - sourceWidth）。
        // 补边图要把这些区域全部覆盖住，边缘用 clamp 延展。
        //
        // 注意：pad 只影响"能不能取到块"，绝不能影响核心区位置，
        // 所以下面所有坐标都以"原图坐标 + pad"换算，
        // 而不是像早期版本那样拿 pad 当偏移用。
        // 最后一个 patch 的原点（原图坐标）：
        const int lastOriginX = (columns - 1) * stepX - overlap;
        const int lastOriginY = (rows - 1) * stepY - overlap;

        // 补边图必须同时满足：
        //   左边界：0 + pad >= ... 即第一条 patch 原点 -overlap 也要 >= 0
        //          → pad >= overlap
        //   右边界：lastOrigin + tileSize <= sourceWidth + pad
        //          → pad >= lastOrigin + tileSize - sourceWidth
        const int padLeft = overlap;
        const int padTop = overlap;

        const int padRight = std::max(
            0, lastOriginX + tileSize - sourceWidth);

        const int padBottom = std::max(
            0, lastOriginY + tileSize - sourceHeight);

        const int padX = std::max(padLeft, padRight);
        const int padY = std::max(padTop, padBottom);
        const int pad = std::max(padX, padY);

        const QImage source = padImage(rgbSource, pad);

        // 核心区在 patch 内的偏移：恒定 = overlap * scale。
        // scale 由模型决定（4x 模型为 4，2x 模型为 2）。
        const int cropOffset = overlap * scale;

        // 原图坐标 → 补边图坐标
        const int padShiftX = pad;
        const int padShiftY = pad;
        QImage result(outputWidth, outputHeight, QImage::Format_RGB888);

        if (result.isNull())
        {
            error = "无法为输出图片分配内存（可能是内存不足）。";
            return false;
        }

        const int totalTiles = columns * rows;

        int doneTiles = 0;

        if (timing)
        {
            timing->preprocessMs = preprocessTimer.elapsed();
            timing->tileCount = totalTiles;
        }

        for (int row = 0; row < rows; ++row)
        {
            // 这一块负责写回的输出核心区（原图坐标）
            const int coreY = row * stepY;

            for (int column = 0; column < columns; ++column)
            {
                if (cancel && cancel->load())
                {
                    error = "已取消。";
                    return false;
                }

                const int coreX = column * stepX;

                // patch 原点（原图坐标）：核心区左上角再往外 overlap
                const int patchOriginX = coreX - overlap;
                const int patchOriginY = coreY - overlap;

                // 换算到补边图坐标
                const int patchLeft = patchOriginX + padShiftX;
                const int patchTop = patchOriginY + padShiftY;

                QElapsedTimer stageTimer;
                stageTimer.start();

                QImage patch;

                if (!makeFixedTile(source, patchLeft, patchTop, tileSize, patch))
                {
                    error = "取分块失败（内部计算越界）。";
                    return false;
                }

                Tensor inputTensor;

                if (!makeInputTensor(patch, inputTensor))
                {
                    error = "构建输入张量失败。";
                    return false;
                }

                if (timing)
                    timing->prepareMs += stageTimer.elapsed();

                stageTimer.restart();

                std::vector<Tensor> outputs;

                if (!m_engine.process(inputTensor, outputs, error))
                    return false;

                if (timing)
                    timing->inferenceMs += stageTimer.elapsed();

                stageTimer.restart();

                if (outputs.empty())
                {
                    error = "模型没有返回任何输出。";
                    return false;
                }

                const Tensor& tensor = outputs.front();

                if (tensor.shape.size() != 4 ||
                    tensor.shape[0] != 1 ||
                    tensor.shape[1] != 3)
                {
                    error = "模型输出张量形状异常。";
                    return false;
                }

                const int modelHeight = static_cast<int>(tensor.shape[2]);
                const int modelWidth = static_cast<int>(tensor.shape[3]);

                if (modelWidth != tileSize * scale ||
                    modelHeight != tileSize * scale)
                {
                    error = "模型输出不是输入的 " + std::to_string(scale) + " 倍。";
                    return false;
                }

                const size_t planeSize =
                    static_cast<size_t>(modelWidth) *
                    static_cast<size_t>(modelHeight);

                if (planeSize > std::numeric_limits<size_t>::max() / 3 ||
                    tensor.data.size() != planeSize * 3)
                {
                    error = "模型输出数据长度异常。";
                    return false;
                }

                // 这一块要写回输出的核心区域大小。
                //
                // coreX 是核心区起点（原图坐标），核心区宽度取
                //   min(tileSize - 2*overlap, sourceWidth - coreX)
                // 上界 tileSize - 2*overlap 来自"patch 尺寸固定"：
                // 核心区装进 patch 后左右还要各留 overlap 像素上下文。
                const int coreWidth = std::clamp(
                    sourceWidth - coreX, 0, maxCore);

                const int coreHeight = std::clamp(
                    sourceHeight - coreY, 0, maxCore);

                const int copyWidth = coreWidth * scale;
                const int copyHeight = coreHeight * scale;

                if (copyWidth <= 0 || copyHeight <= 0)
                {
                    if (timing)
                        timing->composeMs += stageTimer.elapsed();
                    continue;
                }

                const float* planeR = tensor.data.data();
                const float* planeG = planeR + planeSize;
                const float* planeB = planeG + planeSize;

                for (int y = 0; y < copyHeight; ++y)
                {
                    const int sourceY = cropOffset + y;
                    const int destinationY = coreY * scale + y;

                    if (sourceY >= modelHeight || destinationY >= outputHeight)
                        break;

                    uchar* destinationRow = result.scanLine(destinationY);

                    const size_t sourceRowOffset =
                        static_cast<size_t>(sourceY) * modelWidth;

                    for (int x = 0; x < copyWidth; ++x)
                    {
                        const int sourceX = cropOffset + x;

                        if (sourceX >= modelWidth)
                            break;

                        const size_t sourceIndex =
                            sourceRowOffset + static_cast<size_t>(sourceX);

                        const int destinationX = coreX * scale + x;

                        uchar* pixel = destinationRow +
                            static_cast<size_t>(destinationX) * 3;

                        const float r = std::clamp(planeR[sourceIndex], 0.0f, 1.0f);
                        const float g = std::clamp(planeG[sourceIndex], 0.0f, 1.0f);
                        const float b = std::clamp(planeB[sourceIndex], 0.0f, 1.0f);

                        pixel[0] = static_cast<uchar>(r * 255.0f + 0.5f);
                        pixel[1] = static_cast<uchar>(g * 255.0f + 0.5f);
                        pixel[2] = static_cast<uchar>(b * 255.0f + 0.5f);
                    }
                }

                ++doneTiles;

                if (timing)
                    timing->composeMs += stageTimer.elapsed();

                if (progress && !progress(doneTiles, totalTiles))
                {
                    error = "已取消。";
                    return false;
                }
            }
        }

        if (timing)
        {
            timing->totalMs = timing->preprocessMs +
                timing->prepareMs + timing->inferenceMs + timing->composeMs;
        }

        output = std::move(result);
        return true;
    }

    int ImageEnhancer::estimateTileCount(const QImage& input, int tileSize)
    {
        if (input.isNull() || tileSize <= 0)
            return 0;

        const int columns = (input.width() + tileSize - 1) / tileSize;
        const int rows = (input.height() + tileSize - 1) / tileSize;

        return columns * rows;
    }

    void ImageEnhancer::unloadModel()
    {
        m_engine.unloadModel();
    }

    bool ImageEnhancer::isReady() const
    {
        return m_engine.isReady();
    }

    bool ImageEnhancer::isUsingGpu() const
    {
        return m_engine.isUsingGpu();
    }

    const std::string& ImageEnhancer::backendName() const
    {
        return m_engine.backendName();
    }

    const std::string& ImageEnhancer::deviceName() const
    {
        return m_engine.deviceName();
    }
}
}
