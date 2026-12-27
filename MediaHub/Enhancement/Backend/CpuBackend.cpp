#include "CpuBackend.h"

#include "../Core/EnhancementLog.h"
#include "OrtSessionSupport.h"

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <windows.h>

namespace MediaHub::Enhancement
{
    namespace
    {
        // 取一次 CPU 型号，用于界面上显示"当前推理设备"。
        std::string queryProcessorName()
        {
            char brand[64] = {};

            DWORD size = static_cast<DWORD>(sizeof(brand));

            if (::RegGetValueA(
                    HKEY_LOCAL_MACHINE,
                    "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                    "ProcessorNameString",
                    RRF_RT_REG_SZ,
                    nullptr,
                    brand,
                    &size) != ERROR_SUCCESS)
            {
                return "CPU";
            }

            std::string text(brand);

            const auto first = text.find_first_not_of(' ');
            const auto last = text.find_last_not_of(' ');

            if (first != std::string::npos && last != std::string::npos)
                text = text.substr(first, last - first + 1);

            if (text.empty())
                return "CPU";

            return text;
        }
    }

    class CpuBackend::Impl
    {
    public:
        std::unique_ptr<Ort::Session> session;

        std::vector<std::string> inputNames;
        std::vector<std::string> outputNames;

        std::vector<const char*> inputNamePointers;
        std::vector<const char*> outputNamePointers;

        std::string deviceName = "CPU";

        Impl()
            : deviceName(queryProcessorName())
        {}

        void clearSessionState()
        {
            session.reset();

            inputNames.clear();
            outputNames.clear();

            inputNamePointers.clear();
            outputNamePointers.clear();
        }
    };

    CpuBackend::CpuBackend()
        : m_impl(std::make_unique<Impl>())
    {}

    CpuBackend::~CpuBackend()
    {
        unloadModel();
    }

    bool CpuBackend::loadModel(
        const std::wstring& modelPath,
        std::string& error)
    {
        error.clear();

        try
        {
            unloadModel();

            if (!std::filesystem::exists(modelPath))
            {
                error = "模型文件不存在。";
                return false;
            }

            // SessionOptions 按需创建：每次加载模型都是一套全新的配置，
            // 避免上一次加载失败留下的残留设置影响下一次。
            Ort::SessionOptions options;

            options.SetIntraOpNumThreads(0);
            options.SetInterOpNumThreads(0);

            options.SetGraphOptimizationLevel(
                GraphOptimizationLevel::ORT_ENABLE_ALL
            );

            options.SetExecutionMode(
                ExecutionMode::ORT_SEQUENTIAL
            );

            m_impl->session = std::make_unique<Ort::Session>(
                OrtSupport::sharedEnvironment(),
                modelPath.c_str(),
                options
            );

            Ort::AllocatorWithDefaultOptions allocator;

            const size_t inputCount = m_impl->session->GetInputCount();
            const size_t outputCount = m_impl->session->GetOutputCount();

            if (inputCount == 0 || outputCount == 0)
            {
                error = "模型没有有效的输入或输出。";
                unloadModel();
                return false;
            }

            for (size_t i = 0; i < inputCount; ++i)
            {
                auto name = m_impl->session->GetInputNameAllocated(i, allocator);
                m_impl->inputNames.emplace_back(name.get());
            }

            for (size_t i = 0; i < outputCount; ++i)
            {
                auto name = m_impl->session->GetOutputNameAllocated(i, allocator);
                m_impl->outputNames.emplace_back(name.get());
            }

            for (const auto& name : m_impl->inputNames)
                m_impl->inputNamePointers.push_back(name.c_str());

            for (const auto& name : m_impl->outputNames)
                m_impl->outputNamePointers.push_back(name.c_str());

            // 模型结构信息只记录一次，用日志输出而不是 std::cout。
            EnhancementLog::info(
                "模型已加载，输入数=" + std::to_string(inputCount) +
                "，输出数=" + std::to_string(outputCount));

            for (size_t i = 0; i < inputCount; ++i)
            {
                EnhancementLog::debug(OrtSupport::describeIo(
                    *m_impl->session, true, i, m_impl->inputNames[i]));
            }

            for (size_t i = 0; i < outputCount; ++i)
            {
                EnhancementLog::debug(OrtSupport::describeIo(
                    *m_impl->session, false, i, m_impl->outputNames[i]));
            }

            return true;
        }
        catch (const Ort::Exception& e)
        {
            error = OrtSupport::describeOrtException("加载 ONNX 模型失败", e);

            unloadModel();
            return false;
        }
        catch (const std::exception& e)
        {
            error = std::string("加载 ONNX 模型失败：") + e.what();
            unloadModel();
            return false;
        }
    }

    bool CpuBackend::run(
        const Tensor& input,
        std::vector<Tensor>& outputs,
        std::string& error)
    {
        error.clear();
        outputs.clear();

        if (!isModelLoaded())
        {
            error = "尚未加载任何模型。";
            return false;
        }

        if (!OrtSupport::validateInputTensor(input, error))
            return false;

        try
        {
            Ort::MemoryInfo memoryInfo = Ort::MemoryInfo::CreateCpu(
                OrtArenaAllocator,
                OrtMemTypeDefault
            );

            Ort::Value inputTensor = Ort::Value::CreateTensor<float>(
                memoryInfo,
                const_cast<float*>(input.data.data()),
                input.data.size(),
                input.shape.data(),
                input.shape.size()
            );

            Ort::RunOptions runOptions;

            auto ortOutputs = m_impl->session->Run(
                runOptions,
                m_impl->inputNamePointers.data(),
                &inputTensor,
                1,
                m_impl->outputNamePointers.data(),
                m_impl->outputNamePointers.size()
            );

            for (auto& ortOutput : ortOutputs)
            {
                Tensor output;

                if (!OrtSupport::readOutputTensor(ortOutput, output, error))
                {
                    outputs.clear();
                    return false;
                }

                outputs.push_back(std::move(output));
            }

            return true;
        }
        catch (const Ort::Exception& e)
        {
            error = OrtSupport::describeOrtException("ONNX 推理失败", e);

            outputs.clear();
            return false;
        }
        catch (const std::exception& e)
        {
            error = std::string("ONNX 推理失败：") + e.what();
            outputs.clear();
            return false;
        }
    }

    void CpuBackend::unloadModel()
    {
        if (!m_impl)
            return;

        m_impl->clearSessionState();
    }

    bool CpuBackend::isModelLoaded() const
    {
        return m_impl && m_impl->session != nullptr;
    }

    std::vector<int64_t> CpuBackend::inputShape() const
    {
        if (!isModelLoaded())
            return {};

        return OrtSupport::ioShape(*m_impl->session, true, 0);
    }

    std::vector<int64_t> CpuBackend::outputShape(size_t index) const
    {
        if (!isModelLoaded())
            return {};

        return OrtSupport::ioShape(*m_impl->session, false, index);
    }

    std::string CpuBackend::backendName() const
    {
        return "ONNX Runtime CPU";
    }

    std::string CpuBackend::deviceName() const
    {
        if (!m_impl)
            return "CPU";

        return m_impl->deviceName;
    }
}
