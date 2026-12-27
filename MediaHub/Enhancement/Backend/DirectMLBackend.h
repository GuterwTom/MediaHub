#pragma once

#include "../Core/IInferenceBackend.h"

#include <memory>
#include <string>
#include <vector>

namespace MediaHub::Enhancement
{
    // 一张 DirectX 12 显卡的描述，用于在界面上显示"实际跑在哪块卡上"。
    struct GpuDeviceInfo
    {
        int index = -1;              // 在本机可用显卡列表中的位置（0 = 最优）
        std::string description;     // 例如 "NVIDIA GeForce RTX 5060 Laptop GPU"
        unsigned long long dedicatedVideoMemory = 0;  // 专用显存（字节）
        bool isSoftware = false;     // WARP 软件适配器
        bool isDiscrete = true;      // 非核显
    };

    class DirectMLBackend final : public IInferenceBackend
    {
    public:
        DirectMLBackend();
        ~DirectMLBackend() override;

        DirectMLBackend(const DirectMLBackend&) = delete;
        DirectMLBackend& operator=(const DirectMLBackend&) = delete;

        // 枚举系统中所有可用于 DirectML 的显卡（按显存从大到小排序）。
        // 该函数不创建推理会话，可以随时调用。
        static std::vector<GpuDeviceInfo> enumerateDevices();

        // 选择 deviceIndex 指定的显卡；deviceIndex < 0 表示自动挑选
        // 显存最大的一块（笔记本上通常是独显，而不是默认的 0 号核显）。
        bool selectDevice(int deviceIndex, std::string& error);

        // 把模型里动态的宽高固定成 width×height。
        //
        // DirectML 只有在 shape 已知时才能做常量折叠和权重预处理，
        // 动态尺寸会导致每次 Run 都重新准备算子，速度会掉一个量级。
        // 分块推理时每个 tile 都是同一个尺寸，正好可以利用这一点。
        // 传 0 表示该维度保持动态。
        //
        // 实测（RTX 5060 Laptop，Real-ESRGAN x4plus，ORT 1.24.4，
        // 745 个算子 100% 落在 DmlExecutionProvider 上）：
        //   tile=128（输入 128×128 → 输出 512×512）：约  85 ms
        //   tile=256（输入 256×256 → 输出 1024×1024）：约 333 ms
        //   即稳定在 3.1 MPix/s（按输出像素计）。
        // tile 减半时单块耗时约为 1/4，但块数是 4 倍，总耗时基本持平，
        // 所以分块尺寸不是调节性能的旋钮，只是控制峰值显存的手段。
        //
        // 同一台机器上 CPU 后端（Release）约为 0.005 MPix/s，
        // DirectML 大约快 600 倍；但相对 TensorRT 仍有很大差距，
        // 若将来要满足实时增强的帧率，需要另做 TensorRT / WinML 后端。
        void setFixedInputSize(int width, int height);

        bool loadModel(
            const std::wstring& modelPath,
            std::string& error) override;

        bool run(
            const Tensor& input,
            std::vector<Tensor>& outputs,
            std::string& error) override;

        void unloadModel() override;

        bool isModelLoaded() const override;

        std::vector<int64_t> inputShape() const override;

        std::vector<int64_t> outputShape(size_t index = 0) const override;

        std::string backendName() const override;

        std::string deviceName() const override;

    private:
        class Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
