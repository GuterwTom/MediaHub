#include "EnhancementEngine.h"

#include "EnhancementLog.h"

#include "../Backend/CpuBackend.h"
#include "../Backend/DirectMLBackend.h"
#include "../Backend/OrtSessionSupport.h"

#include <string>
#include <vector>

namespace MediaHub::Enhancement
{
    EnhancementEngine::EnhancementEngine() = default;

    EnhancementEngine::~EnhancementEngine() = default;

    bool EnhancementEngine::initializeCpu()
    {
        return initialize(DevicePreference::Cpu, nullptr);
    }

    bool EnhancementEngine::tryInitializeGpu(std::string& failureReason)
    {
        failureReason.clear();

        try
        {
            auto gpu = std::make_unique<DirectMLBackend>();

            std::string error;

            // -1 = 自动挑选：独显优先、显存优先。
            // 笔记本上 DirectML 的 0 号设备常常是核显，
            // 直接用 0 会白白损失一大截性能。
            if (!gpu->selectDevice(m_preferredGpuIndex, error))
            {
                failureReason = error;
                return false;
            }

            if (m_preferredTileSize > 0)
                gpu->setFixedInputSize(m_preferredTileSize, m_preferredTileSize);

            m_backend = std::move(gpu);
            m_usingGpu = true;
            m_backendName = m_backend->backendName();
            m_deviceName = m_backend->deviceName();

            EnhancementLog::info(
                "推理后端已就绪：" + m_backend->backendName() +
                " / " + m_backend->deviceName());

            return true;
        }
        catch (const std::exception& e)
        {
            failureReason = std::string("DirectML 初始化异常：") + e.what();
            return false;
        }
        catch (...)
        {
            failureReason = "DirectML 初始化出现未知异常。";
            return false;
        }
    }

    bool EnhancementEngine::initialize(
        DevicePreference preference,
        std::string* fallbackReason)
    {
        if (fallbackReason)
            fallbackReason->clear();

        // 只卸载模型，不销毁后端对象本身，
        // 避免每切换一次设备就重建一次 ONNX Runtime 环境。
        unloadModel();

        m_usingGpu = false;
        m_fallbackToCpu = false;

        if (preference != DevicePreference::Cpu)
        {
            std::string failureReason;

            if (tryInitializeGpu(failureReason))
                return true;

            // GPU 不可用：回退到 CPU，并把原因带回界面。
            m_fallbackToCpu = true;

            if (fallbackReason)
                *fallbackReason = failureReason;

            EnhancementLog::warning(
                "GPU 推理不可用，" + failureReason + " 已回退到 CPU 推理。");
        }

        m_backend = std::make_unique<CpuBackend>();
        m_backendName = m_backend->backendName();
        m_deviceName = m_backend->deviceName();
        EnhancementLog::info("推理后端已就绪：" + m_backendName);

        return true;
    }

    void EnhancementEngine::setPreferredTileSize(int tileSize)
    {
        m_preferredTileSize = tileSize > 0 ? tileSize : 0;

        if (auto* gpu = dynamic_cast<DirectMLBackend*>(m_backend.get()))
        {
            gpu->setFixedInputSize(m_preferredTileSize, m_preferredTileSize);
        }
    }

    bool EnhancementEngine::loadModel(
        const std::wstring& modelPath,
        std::string& error)
    {
        m_scale = 0;

        if (!m_backend)
        {
            error = "推理后端尚未初始化。";
            return false;
        }

        if (m_backend->loadModel(modelPath, error))
        {
            // 放大倍数由模型自身决定，不能假定一定是 4 倍。
            std::string scaleError;

            if (!detectScale(scaleError))
            {
                // 探测失败只影响后续分块校验，不阻止模型加载；
                // 但必须记录，避免悄无声息地跑出错位的结果。
                EnhancementLog::warning("无法确定模型放大倍数：" + scaleError);
            }

            return true;
        }

        // GPU 在真正创建会话时才暴露出问题（例如驱动过旧、
        // 显卡不支持模型里的某些算子）。这种情况必须能自动
        // 回到 CPU，否则用户会直接看到"加载失败"而无法使用。
        if (!m_usingGpu)
            return false;

        const std::string gpuError = error;

        EnhancementLog::warning(
            "DirectML 加载模型失败，回退到 CPU：" + gpuError);

        std::string cpuError;

        m_backend = std::make_unique<CpuBackend>();
        m_usingGpu = false;
        m_fallbackToCpu = true;
        m_backendName = m_backend->backendName();
        m_deviceName = m_backend->deviceName();

        if (m_backend->loadModel(modelPath, cpuError))
        {
            EnhancementLog::info(
                "已回退到 CPU 推理：" + m_backend->deviceName());

            std::string scaleError;

            if (!detectScale(scaleError))
                EnhancementLog::warning("无法确定模型放大倍数：" + scaleError);

            return true;
        }

        error = "GPU 推理失败（" + gpuError + "），回退 CPU 后仍然失败：" +
            cpuError;

        return false;
    }

    bool EnhancementEngine::detectScale(std::string& error)
    {
        m_scale = 0;

        if (!m_backend || !m_backend->isModelLoaded())
        {
            error = "模型尚未加载。";
            return false;
        }

        const std::vector<int64_t> inShape = m_backend->inputShape();
        const std::vector<int64_t> outShape = m_backend->outputShape(0);

        // 期望 NCHW：输入 [1,3,H,W]，输出 [1,3,H*s,W*s]
        if (inShape.size() != 4 || outShape.size() != 4)
        {
            error = "模型输入/输出不是 4 维 NCHW 张量，无法推断放大倍数。";
            return false;
        }

        // 任意一维为动态（<=0）时无法比较宽高。
        // DirectML 会话会把握把固定成 tileSize，所以这里通常能拿到具体值；
        // CPU 会话拿到的是 -1 时退回到"加载时指定的分块尺寸"。
        const int64_t inH = inShape[2];
        const int64_t inW = inShape[3];
        const int64_t outH = outShape[2];
        const int64_t outW = outShape[3];

        if (inH > 0 && inW > 0 && outH > 0 && outW > 0)
        {
            if (outH % inH != 0 || outW % inW != 0 || (outH / inH) != (outW / inW))
            {
                error = "模型输出的宽高比例不是整数倍。";
                return false;
            }

            m_scale = static_cast<int>(outH / inH);

            EnhancementLog::info(
                "模型放大倍数：" + std::to_string(m_scale) +
                "x（输入 " + OrtSupport::shapeToString(inShape) +
                " → 输出 " + OrtSupport::shapeToString(outShape) + "）");

            return m_scale > 0;
        }

        // 动态维度的兜底：真的跑一次小推理来量出倍数。
        //
        // CPU 后端的 sessions 通常保留模型的动态宽高
        // （Real-ESRGAN 导出时就是 [-1,3,-1,-1]），只看 shape
        // 是量不出倍数的，必须实际喂一张小图对比输出尺寸。
        // 代价是一次 32×32 的推理（几毫秒），只在加载模型时发生一次。
        constexpr int probeSize = 32;

        Tensor probe;
        probe.shape = { 1, 3, probeSize, probeSize };
        probe.data.assign(
            static_cast<size_t>(3) * probeSize * probeSize, 0.5f);

        std::vector<Tensor> probeOutputs;
        std::string probeError;

        if (!m_backend->run(probe, probeOutputs, probeError))
        {
            error = "模型输入/输出含动态维度（"
                + OrtSupport::shapeToString(inShape) + " → "
                + OrtSupport::shapeToString(outShape)
                + "），尝试实跑探测倍数失败：" + probeError;
            return false;
        }

        if (probeOutputs.empty() || probeOutputs.front().shape.size() != 4)
        {
            error = "实跑探测未能取到 4 维输出张量。";
            return false;
        }

        const std::vector<int64_t>& probeShape = probeOutputs.front().shape;
        const int64_t probeH = probeShape[2];
        const int64_t probeW = probeShape[3];

        if (probeH <= 0 || probeW <= 0 ||
            probeH % probeSize != 0 || probeW % probeSize != 0 ||
            (probeH / probeSize) != (probeW / probeSize))
        {
            error = "实跑探测得到的输出尺寸不成整数倍（"
                + OrtSupport::shapeToString(probeShape) + "）。";
            return false;
        }

        m_scale = static_cast<int>(probeH / probeSize);

        EnhancementLog::info(
            "模型放大倍数：" + std::to_string(m_scale) +
            "x（实跑探测：" + std::to_string(probeSize) + "×" +
            std::to_string(probeSize) + " → " +
            std::to_string(probeW) + "×" + std::to_string(probeH) + "）");

        return m_scale > 0;
    }

    bool EnhancementEngine::process(
        const Tensor& input,
        std::vector<Tensor>& outputs,
        std::string& error)
    {
        if (!m_backend)
        {
            error = "推理后端尚未初始化。";
            return false;
        }

        return m_backend->run(input, outputs, error);
    }

    void EnhancementEngine::unloadModel()
    {
        if (m_backend)
            m_backend->unloadModel();
    }

    bool EnhancementEngine::isReady() const
    {
        return m_backend && m_backend->isModelLoaded();
    }

    bool EnhancementEngine::isUsingGpu() const
    {
        return m_usingGpu;
    }

    bool EnhancementEngine::didFallbackToCpu() const
    {
        return m_fallbackToCpu;
    }

    const std::string& EnhancementEngine::backendName() const
    {
        return m_backendName;
    }

    const std::string& EnhancementEngine::deviceName() const
    {
        return m_deviceName;
    }

    std::vector<std::string> EnhancementEngine::availableGpuNames()
    {
        std::vector<std::string> names;

        try
        {
            for (const auto& info : DirectMLBackend::enumerateDevices())
                names.push_back(info.description);
        }
        catch (...)
        {
        }

        return names;
    }
}
