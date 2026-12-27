#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace MediaHub::Enhancement
{
    // 通用浮点张量
    struct Tensor
    {
        std::vector<int64_t> shape;
        std::vector<float> data;
    };

    // 推理后端统一接口
    //
    // 约定：
    //   * loadModel / run 返回 false 时，error 里是给用户看的说明；
    //   * 后端实现不得直接往 stdout / stderr 打印（GUI 程序没有控制台），
    //     需要记录日志时统一走 EnhancementLog；
    //   * run 是同步调用，可能在几百毫秒到数秒级别，
    //     调用方负责把它放到工作线程里执行。
    class IInferenceBackend
    {
    public:
        virtual ~IInferenceBackend() = default;

        virtual bool loadModel(
            const std::wstring& modelPath,
            std::string& error) = 0;

        virtual bool run(
            const Tensor& input,
            std::vector<Tensor>& outputs,
            std::string& error) = 0;

        virtual void unloadModel() = 0;

        virtual bool isModelLoaded() const = 0;

        // 模型输入张量的形状。未加载模型时返回空数组。
        // 动态维度以 -1 表示。
        virtual std::vector<int64_t> inputShape() const = 0;

        // 模型输出张量的形状（按输出序号）。未加载模型时返回空数组。
        virtual std::vector<int64_t> outputShape(size_t index = 0) const = 0;

        // 后端类型名，例如 "ONNX Runtime CPU"
        virtual std::string backendName() const = 0;

        // 具体设备名，例如 CPU 型号或 GPU 名称
        virtual std::string deviceName() const = 0;
    };
}
