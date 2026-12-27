#pragma once

#include "../Core/IInferenceBackend.h"

#include <memory>

namespace MediaHub::Enhancement
{
    // ONNX Runtime CPU 后端。
    //
    // 这是目前唯一已经验证通过的后端，GPU 后端接入后仍然保留它作为回退路径。
    class CpuBackend final : public IInferenceBackend
    {
    public:
        CpuBackend();
        ~CpuBackend() override;

        CpuBackend(const CpuBackend&) = delete;
        CpuBackend& operator=(const CpuBackend&) = delete;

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
