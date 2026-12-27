#pragma once

#include "IInferenceBackend.h"

#include <memory>
#include <string>
#include <vector>

namespace MediaHub::Enhancement
{
    // 推理设备的偏好设置。
    //   Cpu  —— 只用 CPU；
    //   Gpu  —— 优先 GPU，GPU 初始化失败时自动回退 CPU；
    //   Auto —— 与 Gpu 相同，保留该值用于以后按设备性能做更细的策略。
    enum class DevicePreference
    {
        Cpu,
        Gpu,
        Auto
    };

    // 增强结果的元信息。
    // 见交接说明书 8.2：必须分别记录原始分辨率与 AI 输出分辨率，
    // 不能让用户把 AI 放大结果误认为视频源的原生分辨率。
    struct EnhancementReport
    {
        int sourceWidth = 0;
        int sourceHeight = 0;

        int outputWidth = 0;
        int outputHeight = 0;

        int scale = 0;

        std::string modelName;
        std::string backendName;
        std::string deviceName;

        long long elapsedMs = 0;
    };

    class EnhancementEngine
    {
    public:
        EnhancementEngine();
        ~EnhancementEngine();

        EnhancementEngine(const EnhancementEngine&) = delete;
        EnhancementEngine& operator=(const EnhancementEngine&) = delete;

        bool initializeCpu();

        // 指定 DirectML 使用的显卡序号（对应 availableGpuNames() 的顺序）。
        // 传 -1 表示自动挑选（独显优先、显存优先）。
        // 必须在 initialize() 之前调用才生效。
        void setPreferredGpuIndex(int index) { m_preferredGpuIndex = index; }

        int preferredGpuIndex() const { return m_preferredGpuIndex; }

        // 按偏好选择推理设备。GPU 不可用时会回退 CPU，
        // 并通过 fallbackReason 把原因回报给界面。
        // 只要有一个可用后端就返回 true（CPU 永远可用）。
        bool initialize(DevicePreference preference, std::string* fallbackReason = nullptr);

        // GPU 分块推理前调用：把模型的动态宽高固定成该尺寸。
        // 只对 DirectML 后端有效；CPU 后端会忽略它。
        void setPreferredTileSize(int tileSize);

        bool loadModel(
            const std::wstring& modelPath,
            std::string& error
        );

        bool process(
            const Tensor& input,
            std::vector<Tensor>& outputs,
            std::string& error
        );

        // 卸载模型，但保留已经初始化好的后端。
        // 这样卸载后 backendName() 仍然能告诉调用方"刚才用的是哪个后端"。
        void unloadModel();

        bool isReady() const;

        // 当前后端是否真的跑在 GPU 上
        bool isUsingGpu() const;

        // 上一次 initialize() 是否发生了回退
        bool didFallbackToCpu() const;

        const std::string& backendName() const;

        const std::string& deviceName() const;

        // 当前模型的空间放大倍数（由模型输出宽高 / 输入宽高得出）。
        // 未加载模型或尚未探测时为 0。
        int scale() const { return m_scale; }

        // 列出本机所有可用于 DirectML 的显卡名称，供设置界面显示
        static std::vector<std::string> availableGpuNames();

    private:
        bool tryInitializeGpu(std::string& failureReason);

        // 模型加载成功后探测放大倍数并缓存到 m_scale。
        bool detectScale(std::string& error);

        std::unique_ptr<IInferenceBackend> m_backend;

        // backendName()/deviceName() 按引用返回，需要一个稳定对象
        // 在卸载后仍然有效（交接书 8.2 要求卸载后仍能报告后端名称）。
        std::string m_backendName = "None";
        std::string m_deviceName = "None";

        int m_preferredTileSize = 0;

        // DirectML 使用的显卡序号；-1 = 自动挑选。
        int m_preferredGpuIndex = -1;

        // 由模型输入/输出形状推断出的放大倍数；0 表示未知。
        int m_scale = 0;

        bool m_usingGpu = false;
        bool m_fallbackToCpu = false;
    };
}
