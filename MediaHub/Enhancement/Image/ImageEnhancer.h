

#pragma once

#include "../Core/EnhancementEngine.h"

#include <QImage>

#include <atomic>
#include <functional>
#include <string>

namespace MediaHub::Enhancement
{
    // Real-ESRGAN x4plus 的固定放大倍数。
    constexpr int kImageEnhancementScale = 4;

    // 分块推理的默认参数。
    //
    // tile 越大，GPU 并行度越高、内核启动开销摊得越薄，但显存占用上升；
    // overlap 必须大于模型感受野的一半，否则相邻块接缝可见。
    // Real-ESRGAN 的感受野约 96 像素，256/32 是实测比较稳的组合。
    constexpr int kDefaultTileSize = 256;
    constexpr int kDefaultOverlap = 32;

    // 一次 enhance() 的耗时分解。
    //
    // 目的是回答一个问题：把图像从 CPU 搬到 GPU、再搬回来，
    // 到底占了多少时间？如果 cpuSideMs 相对推理很小，
    // 那么 NV12 零拷贝管线的收益就有限，不该优先做。
    struct EnhancementTiming
    {
        // 取分块 + RGB888 → NCHW float 张量
        long long prepareMs = 0;

        // 后端 run()，即真正的推理（含 ORT 的显存上传/回读）
        long long inferenceMs = 0;

        // float 输出 → QImage RGB888 写回
        long long composeMs = 0;

        // 整图预处理：转格式 + 补边
        long long preprocessMs = 0;

        // 以上四项之和
        long long totalMs = 0;

        int tileCount = 0;

        void reset() { *this = EnhancementTiming{}; }
    };

    class ImageEnhancer
    {
    public:
        // 进度回调：value/total 均为"块"的数量，返回 false 表示请求取消。
        using ProgressCallback =
            std::function<bool(int value, int total)>;

        ImageEnhancer();
        ~ImageEnhancer();

        ImageEnhancer(const ImageEnhancer&) = delete;
        ImageEnhancer& operator=(const ImageEnhancer&) = delete;

        // 选择推理设备并加载模型。
        bool loadModel(
            const std::wstring& modelPath,
            std::string& error,
            DevicePreference preference = DevicePreference::Cpu,
            std::string* fallbackReason = nullptr
        );

        // 指定 DirectML 使用的显卡序号（对应 availableGpuNames() 的顺序）。
        // -1 = 自动挑选。需在 loadModel() 之前调用。
        void setPreferredGpuIndex(int index);

        // 列出本机可用于 DirectML 的显卡名称。
        static std::vector<std::string> availableGpuNames();

        // 分块推理，结果通过 output 返回。
        //
        // cancel 为非空时，每个 tile 开始前会检查一次；
        // 一旦被置位就立刻返回 false，error 为"已取消"。
        // timing 为非空时回填各阶段耗时（用于性能分析）。
        bool enhance(
            const QImage& input,
            QImage& output,
            std::string& error,
            ProgressCallback progress = nullptr,
            const std::atomic_bool* cancel = nullptr,
            int tileSize = kDefaultTileSize,
            int overlap = kDefaultOverlap,
            EnhancementTiming* timing = nullptr
        );

        // 估算分块数量，用于在界面上显示进度百分比。
        static int estimateTileCount(
            const QImage& input,
            int tileSize = kDefaultTileSize
        );

        void unloadModel();

        bool isReady() const;

        bool isUsingGpu() const;

        const std::string& backendName() const;

        const std::string& deviceName() const;

        // 当前已加载模型的放大倍数（加载后由引擎实测得出，动态输入模型也能正确处理）。
        // 未加载模型时返回 kImageEnhancementScale 作为名义值。
        int scale() const;

        // 当前使用的人类可读模型名。未加载模型时返回 "Real-ESRGAN"。
        QString modelName() const;

    private:
        bool ensureSessionTileSize(int tileSize);

        EnhancementEngine m_engine;

        // DirectML 会话按分块尺寸固定输入宽高，
        // 因此必须记住当前会话是按哪个尺寸建的。
        std::wstring m_modelPath;
        int m_loadedTileSize = kDefaultTileSize;

        // 加载时记录的模型显示名，供界面与日志显示。
        QString m_modelDisplayName;
    };
}
