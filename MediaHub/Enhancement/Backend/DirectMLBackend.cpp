#include "DirectMLBackend.h"

#include "../Core/EnhancementLog.h"
#include "OrtSessionSupport.h"

#include <onnxruntime_cxx_api.h>

// dml_provider_factory.h 需要 DirectML.h / d3d12.h。
// 这两个头文件由 Windows SDK 提供，无需额外依赖。
#include <dml_provider_factory.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <windows.h>

using Microsoft::WRL::ComPtr;

namespace MediaHub::Enhancement
{
    namespace
    {
        // 把宽字符设备名转成 UTF-8，供界面与日志显示。
        std::string wideToUtf8(const wchar_t* text)
        {
            if (text == nullptr || *text == L'\0')
                return std::string();

            const int size = ::WideCharToMultiByte(
                CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);

            if (size <= 1)
                return std::string();

            std::string result(static_cast<size_t>(size) - 1, '\0');

            ::WideCharToMultiByte(
                CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);

            return result;
        }

        std::string describeHResult(long hr)
        {
            std::ostringstream stream;
            stream << "0x" << std::hex
                   << static_cast<unsigned long>(hr & 0xFFFFFFFFL);
            return stream.str();
        }

        // ---- 运行时加载 DirectX 依赖 ----
        //
        // 这里刻意不用 link 时的静态导入（createDXGIFactory1 / D3D12CreateDevice
        // / OrtSessionOptionsAppendExecutionProvider_DML），而是全部 GetProcAddress。
        //
        // 原因：静态导入是在进程加载阶段解析的。如果用户机器上缺少
        // DirectML.dll，或者它被安全软件截断、与系统版本不匹配，进程会直接
        // 在启动时退出（0xC06D007E / 0xC0000135），连 main 都进不去，
        // 更谈不上"GPU 不可用时回退到 CPU"。
        //
        // 运行时加载可以把这类失败变成一条可读的错误信息，
        // 让 EnhancementEngine 正常走 CPU 回退路径。
        struct DirectXRuntime
        {
            HMODULE dxgi = nullptr;
            HMODULE d3d12 = nullptr;
            HMODULE directml = nullptr;

            decltype(&::CreateDXGIFactory1) createFactory1 = nullptr;
            decltype(&::D3D12CreateDevice) createDevice = nullptr;
            decltype(&OrtSessionOptionsAppendExecutionProvider_DML) appendDml =
                nullptr;

            std::string lastError;

            ~DirectXRuntime()
            {
                if (directml) ::FreeLibrary(directml);
                if (d3d12) ::FreeLibrary(d3d12);
                if (dxgi) ::FreeLibrary(dxgi);
            }
        };

        // 进程内只加载一次；失败后也记住失败原因，避免反复尝试。
        DirectXRuntime& directXRuntime()
        {
            static DirectXRuntime runtime;

            static bool attempted = false;

            if (attempted)
                return runtime;

            attempted = true;

            runtime.dxgi = ::LoadLibraryW(L"dxgi.dll");

            if (!runtime.dxgi)
            {
                runtime.lastError = "无法加载 dxgi.dll。";
                return runtime;
            }

            runtime.d3d12 = ::LoadLibraryW(L"d3d12.dll");

            if (!runtime.d3d12)
            {
                runtime.lastError = "无法加载 d3d12.dll。";
                return runtime;
            }

            // 优先用 exe 同目录下随程序分发的 DirectML.dll，
            // 其次才是系统目录里的版本。
            runtime.directml = ::LoadLibraryW(L"DirectML.dll");

            if (!runtime.directml)
            {
                runtime.lastError =
                    "无法加载 DirectML.dll（程序目录和系统目录都没找到）。";
                return runtime;
            }

            runtime.createFactory1 = reinterpret_cast<decltype(&::CreateDXGIFactory1)>(
                ::GetProcAddress(runtime.dxgi, "CreateDXGIFactory1"));

            runtime.createDevice = reinterpret_cast<decltype(&::D3D12CreateDevice)>(
                ::GetProcAddress(runtime.d3d12, "D3D12CreateDevice"));

            // DirectML 的执行后端入口由 onnxruntime.dll 导出，
            // 而不是 DirectML.dll，所以要从进程里找。
            HMODULE onnxruntime = ::GetModuleHandleW(L"onnxruntime.dll");

            if (!onnxruntime)
                onnxruntime = ::LoadLibraryW(L"onnxruntime.dll");

            if (onnxruntime)
            {
                runtime.appendDml = reinterpret_cast<
                    decltype(&OrtSessionOptionsAppendExecutionProvider_DML)>(
                    ::GetProcAddress(
                        onnxruntime,
                        "OrtSessionOptionsAppendExecutionProvider_DML"));
            }

            if (!runtime.createFactory1 || !runtime.createDevice)
            {
                runtime.lastError = "DirectX 12 运行时缺少必需的导出函数。";
                return runtime;
            }

            if (!runtime.appendDml)
            {
                runtime.lastError =
                    "当前 onnxruntime.dll 未导出 DirectML 执行后端，"
                    "请确认部署的是 onnxruntime-directml 版本。";
            }

            return runtime;
        }

        // 创建 DXGI 工厂。注意这里刻意不使用 D3D12CreateDevice 默认的
        // "首选适配器"：笔记本上 0 号通常是核显，显存和算力都远低于独显。
        ComPtr<IDXGIFactory6> createFactory()
        {
            DirectXRuntime& runtime = directXRuntime();

            if (!runtime.createFactory1)
            {
                EnhancementLog::warning(
                    "无法创建 DXGI 工厂：" + runtime.lastError);
                return nullptr;
            }

            ComPtr<IDXGIFactory6> factory;

            const HRESULT hr = runtime.createFactory1(
                __uuidof(IDXGIFactory6),
                reinterpret_cast<void**>(factory.GetAddressOf()));

            if (FAILED(hr))
            {
                EnhancementLog::warning(
                    "创建 DXGI 工厂失败：" + describeHResult(hr));
                return nullptr;
            }

            return factory;
        }

        // 按 IDXGIFactory::EnumAdapters 的原始顺序查找某个 LUID 的序号。
        //
        // ORT 的 device_id（appendDml 的第二个参数）用的正是这套编号，
        // 与 EnumAdapterByGpuPreference 的性能排序是两套不同的序号。
        // 只作为老版本 ORT 的兜底路径使用。
        int findAdapterIndex(const LUID& target)
        {
            ComPtr<IDXGIFactory1> factory;

            HRESULT hr = ::CreateDXGIFactory1(
                __uuidof(IDXGIFactory1),
                reinterpret_cast<void**>(factory.GetAddressOf()));

            if (FAILED(hr) || !factory)
                return -1;

            for (UINT index = 0; index < 64; ++index)
            {
                ComPtr<IDXGIAdapter1> adapter;

                if (factory->EnumAdapters1(index, adapter.GetAddressOf())
                    == DXGI_ERROR_NOT_FOUND)
                {
                    break;
                }

                if (!adapter)
                    break;

                DXGI_ADAPTER_DESC1 desc = {};

                if (FAILED(adapter->GetDesc1(&desc)))
                    continue;

                if (desc.AdapterLuid.HighPart == target.HighPart &&
                    desc.AdapterLuid.LowPart == target.LowPart)
                {
                    return static_cast<int>(index);
                }
            }

            return -1;
        }

        struct AdapterCandidate
        {
            ComPtr<IDXGIAdapter1> adapter;
            GpuDeviceInfo info;
            unsigned long long rank = 0;
            LUID luid = {};

            // 在 IDXGIFactory::EnumAdapters（非性能排序）里的序号。
            // ORT 的 device_id 语义就是这个序号，留作兜底。
            int adapterIndex = -1;
        };

        // 枚举所有能跑 DirectML 的适配器（跳过软件适配器）
        std::vector<AdapterCandidate> collectAdapters()
        {
            std::vector<AdapterCandidate> candidates;

            ComPtr<IDXGIFactory6> factory = createFactory();

            if (!factory)
                return candidates;

            // EnumAdapterByGpuPreference 按"性能偏好"排序时，同一块物理显卡
            // 可能被返回两次（笔记本上 AMD/Intel 核显在部分驱动下会这样），
            // 记录已出现过的 LUID 去重。
            std::vector<LUID> seen;

            for (UINT index = 0;; ++index)
            {
                ComPtr<IDXGIAdapter1> adapter;

                if (factory->EnumAdapterByGpuPreference(
                        index,
                        DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                        __uuidof(IDXGIAdapter1),
                        reinterpret_cast<void**>(adapter.GetAddressOf()))
                    == DXGI_ERROR_NOT_FOUND)
                {
                    break;
                }

                if (!adapter)
                    break;

                DXGI_ADAPTER_DESC1 desc = {};

                if (FAILED(adapter->GetDesc1(&desc)))
                    continue;

                // 软件适配器（WARP）跑 DirectML 没有意义
                if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
                    continue;

                // 同一块物理显卡只保留第一次出现的位置
                const bool duplicated = std::any_of(
                    seen.begin(), seen.end(),
                    [&desc](const LUID& luid)
                    {
                        return luid.HighPart == desc.AdapterLuid.HighPart &&
                            luid.LowPart == desc.AdapterLuid.LowPart;
                    });

                if (duplicated)
                    continue;

                seen.push_back(desc.AdapterLuid);

                // DirectX 12 支持检测
                DirectXRuntime& runtime = directXRuntime();

                if (!runtime.createDevice)
                    continue;

                ComPtr<ID3D12Device> testDevice;

                if (FAILED(runtime.createDevice(
                        adapter.Get(), D3D_FEATURE_LEVEL_11_0,
                        __uuidof(ID3D12Device),
                        reinterpret_cast<void**>(testDevice.GetAddressOf()))))
                {
                    continue;
                }

                AdapterCandidate candidate;
                candidate.adapter = adapter;

                // 注意：这里的 index 是 DXGI 枚举序号，不是 DirectML 的
                // device_id。DirectML 的设备池按它自己的枚举顺序编号，
                // 两者并不等价，所以后面用 LUID 反查（见 resolveDmlIndex）。
                candidate.info.index = static_cast<int>(index);
                candidate.info.description = wideToUtf8(desc.Description);
                candidate.info.dedicatedVideoMemory = desc.DedicatedVideoMemory;
                candidate.info.isSoftware = false;
                candidate.info.isDiscrete =
                    desc.DedicatedVideoMemory >= (256ull * 1024 * 1024);
                candidate.luid = desc.AdapterLuid;

                // 额外记录该适配器在 EnumAdapters 顺序里的位置。
                // ORT 的 device_id 参数用的就是这个序号，
                // 与上面按性能排序的 index 是两个不同的东西。
                candidate.adapterIndex =
                    findAdapterIndex(desc.AdapterLuid);

                candidate.rank =
                    desc.DedicatedVideoMemory +
                    (candidate.info.isDiscrete ? (1ull << 40) : 0ull);

                candidates.push_back(std::move(candidate));
            }

            // 显存大的排前面，独显优先
            std::stable_sort(
                candidates.begin(),
                candidates.end(),
                [](const AdapterCandidate& left, const AdapterCandidate& right)
                {
                    return left.rank > right.rank;
                });

            return candidates;
        }
    }

    class DirectMLBackend::Impl
    {
    public:
        std::unique_ptr<Ort::Session> session;

        std::vector<std::string> inputNames;
        std::vector<std::string> outputNames;

        std::vector<const char*> inputNamePointers;
        std::vector<const char*> outputNamePointers;

        // 选中的那张卡。保留 ComPtr 而不是只留序号，
        // 这样创建会话时可以直接拿它建 IDMLDevice，
        // 不必猜测 DirectML 的 device_id 与 DXGI 序号是否一致。
        ComPtr<IDXGIAdapter1> adapter;

        int dxgiIndex = -1;

        // 在 IDXGIFactory::EnumAdapters 枚举顺序里的位置。
        // 仅供老版本 ORT 的 appendDml(options, device_id) 兜底使用。
        int adapterIndex = -1;

        std::string deviceName = "DirectML GPU";

        int fixedWidth = 0;
        int fixedHeight = 0;

        void clearSessionState()
        {
            session.reset();

            inputNames.clear();
            outputNames.clear();

            inputNamePointers.clear();
            outputNamePointers.clear();
        }
    };

    DirectMLBackend::DirectMLBackend()
        : m_impl(std::make_unique<Impl>())
    {}

    DirectMLBackend::~DirectMLBackend()
    {
        unloadModel();
    }

    std::vector<GpuDeviceInfo> DirectMLBackend::enumerateDevices()
    {
        std::vector<GpuDeviceInfo> result;

        for (const auto& candidate : collectAdapters())
            result.push_back(candidate.info);

        return result;
    }

    bool DirectMLBackend::selectDevice(int deviceIndex, std::string& error)
    {
        error.clear();

        const std::vector<AdapterCandidate> candidates = collectAdapters();

        if (candidates.empty())
        {
            error = "没有找到支持 DirectX 12 的显卡，无法启用 GPU 加速。";
            return false;
        }

        const AdapterCandidate* chosen = nullptr;

        if (deviceIndex < 0)
        {
            // 自动挑选：候选已经按"独显优先、显存优先"排好序
            chosen = &candidates.front();
        }
        else
        {
            // deviceIndex 是"候选列表里的位置"（0 = 排最前的独显），
            // 不是 DXGI 的枚举序号。这样用户看到的列表顺序和
            // --gpu-index 传的值一一对应，不会因为枚举顺序而错位。
            if (deviceIndex >= static_cast<int>(candidates.size()))
            {
                error = "指定的显卡序号超出范围："
                    + std::to_string(deviceIndex) + "（本机共 "
                    + std::to_string(candidates.size()) + " 块可用显卡）";
                return false;
            }

            chosen = &candidates[static_cast<size_t>(deviceIndex)];
        }

        m_impl->adapter = chosen->adapter;
        m_impl->dxgiIndex = chosen->info.index;
        m_impl->adapterIndex = chosen->adapterIndex;
        m_impl->deviceName = chosen->info.description;

        EnhancementLog::info(
            "DirectML 选用显卡 [" + std::to_string(deviceIndex < 0 ? 0 : deviceIndex)
            + "] " + m_impl->deviceName + "，专用显存 " +
            std::to_string(
                chosen->info.dedicatedVideoMemory / (1024ull * 1024ull)) +
            " MB");

        return true;
    }

    void DirectMLBackend::setFixedInputSize(int width, int height)
    {
        m_impl->fixedWidth = std::max(0, width);
        m_impl->fixedHeight = std::max(0, height);
    }

    bool DirectMLBackend::loadModel(
        const std::wstring& modelPath,
        std::string& error)
    {
        error.clear();

        try
        {
            unloadModel();

            if (!m_impl->adapter)
            {
                // 调用方没有显式选卡时自动挑一块性能最好的
                if (!selectDevice(-1, error))
                    return false;
            }

            if (!std::filesystem::exists(modelPath))
            {
                error = "模型文件不存在。";
                return false;
            }

            Ort::SessionOptions options;

            // DirectML 的两个硬性要求（官方文档明写）：
            //   1. 不能使用 memory pattern；
            //   2. 必须是顺序执行模式。
            // 违反任意一条，创建会话时会直接报错。
            options.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
            options.DisableMemPattern();

            options.SetInterOpNumThreads(1);
            options.SetGraphOptimizationLevel(
                GraphOptimizationLevel::ORT_ENABLE_ALL);

            // 动态宽高会给 DirectML 带来严重的性能损失：
            // 每个新 shape 都要重新做一次算子准备。
            // 分块推理时所有 tile 尺寸都相同，因此这里把宽高固定下来。
            if (m_impl->fixedWidth > 0 && m_impl->fixedHeight > 0)
            {
                options.AddFreeDimensionOverrideByName(
                    "height", m_impl->fixedHeight);

                options.AddFreeDimensionOverrideByName(
                    "width", m_impl->fixedWidth);

                EnhancementLog::info(
                    "DirectML 固定输入尺寸 " +
                    std::to_string(m_impl->fixedWidth) + "x" +
                    std::to_string(m_impl->fixedHeight));
            }

            // 用选中的那块卡直接建 D3D12 设备 + DirectML 设备 + 命令队列，
            // 再通过 OrtSessionOptionsAppendExecutionProviderEx_DML 交给 ORT。
            //
            // 为什么不用 appendDml(options, deviceIndex)：
            // 那个接口的 device_id 官方定义是 "IDXGIFactory::EnumAdapters
            // 的枚举序号"，而我们这里是按 EnumAdapterByGpuPreference
            // （性能优先排序）枚举的，两套序号在双显卡笔记本上并不一致。
            // 直接传 IDMLDevice* + 命令队列就从根上消除了这层猜测。
            DirectXRuntime& runtime = directXRuntime();

            if (!runtime.createDevice || !runtime.directml)
            {
                error = runtime.lastError.empty()
                    ? std::string("DirectML 执行后端不可用。")
                    : runtime.lastError;
                return false;
            }

            ComPtr<ID3D12Device> d3d12Device;

            HRESULT hr = runtime.createDevice(
                m_impl->adapter.Get(),
                D3D_FEATURE_LEVEL_11_0,
                __uuidof(ID3D12Device),
                reinterpret_cast<void**>(d3d12Device.GetAddressOf()));

            if (FAILED(hr))
            {
                error = "在当前显卡上创建 D3D12 设备失败："
                    + describeHResult(hr);
                return false;
            }

            using CreateDmlDeviceFn = HRESULT(WINAPI*)(
                ID3D12Device*, DML_CREATE_DEVICE_FLAGS, REFIID, void**);

            auto createDmlDevice = reinterpret_cast<CreateDmlDeviceFn>(
                ::GetProcAddress(runtime.directml, "DMLCreateDevice"));

            if (createDmlDevice == nullptr)
            {
                error = "DirectML.dll 不包含 DMLCreateDevice 导出，版本过旧。";
                return false;
            }

            ComPtr<IDMLDevice> dmlDevice;

            hr = createDmlDevice(
                d3d12Device.Get(),
                DML_CREATE_DEVICE_FLAG_NONE,
                __uuidof(IDMLDevice),
                reinterpret_cast<void**>(dmlDevice.GetAddressOf()));

            if (FAILED(hr))
            {
                error = "创建 DirectML 设备失败："
                    + describeHResult(hr);
                return false;
            }

            // DML 设备与命令队列必须出自同一个 ID3D12Device。
            D3D12_COMMAND_QUEUE_DESC queueDesc = {};
            queueDesc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
            queueDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
            queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
            queueDesc.NodeMask = 0;

            ComPtr<ID3D12CommandQueue> commandQueue;

            hr = d3d12Device->CreateCommandQueue(
                &queueDesc,
                __uuidof(ID3D12CommandQueue),
                reinterpret_cast<void**>(commandQueue.GetAddressOf()));

            if (FAILED(hr))
            {
                error = "创建 D3D12 命令队列失败："
                    + describeHResult(hr);
                return false;
            }

            // 默认走 appendDml(device_id)：ORT 内部会自己建命令队列、
            // 做算子调优，是性能最好的路径（实测 5060 上约 550ms，
            // 而 Ex_DML 自建队列约 810ms，慢 47%）。
            //
            // device_id 的语义是"IDXGIFactory::EnumAdapters 的序号"
            // （见 dml_provider_factory.h 的官方注释），
            // 所以这里必须用 adapterIndex 而不是性能排序后的 index。
            //
            // 只有显式要求"精确绑定到某个 DML 设备"时才用 Ex_DML，
            // 比如将来要把 ORT 接到调用方已有的 D3D12 设备上做零拷贝。
            if (runtime.appendDml && m_impl->adapterIndex >= 0)
            {
                Ort::ThrowOnError(
                    runtime.appendDml(options, m_impl->adapterIndex));

                EnhancementLog::info(
                    "DirectML 选用 device_id=" +
                    std::to_string(m_impl->adapterIndex) + "（EnumAdapters 序号）");
            }
            else
            {
                using AppendDmlExFn = OrtStatus*(ORT_API_CALL*)(
                    _Inout_ OrtSessionOptions*, IDMLDevice*, ID3D12CommandQueue*);

                auto appendDmlEx = reinterpret_cast<AppendDmlExFn>(
                    ::GetProcAddress(
                        ::GetModuleHandleW(L"onnxruntime.dll"),
                        "OrtSessionOptionsAppendExecutionProviderEx_DML"));

                if (appendDmlEx == nullptr)
                {
                    error = "DirectML 执行后端不可用。";
                    return false;
                }

                Ort::ThrowOnError(
                    appendDmlEx(options, dmlDevice.Get(), commandQueue.Get()));

                EnhancementLog::warning(
                    "无法确定 EnumAdapters 序号，改用 Ex_DML 精确绑定设备。");
            }

            m_impl->session = std::make_unique<Ort::Session>(
                OrtSupport::sharedEnvironment(),
                modelPath.c_str(),
                options);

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

            EnhancementLog::info(
                "DirectML 模型已加载，输入数=" + std::to_string(inputCount) +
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
            error = OrtSupport::describeOrtException(
                "加载 DirectML 模型失败", e);

            unloadModel();
            return false;
        }
        catch (const std::exception& e)
        {
            error = std::string("加载 DirectML 模型失败：") + e.what();
            unloadModel();
            return false;
        }
    }

    bool DirectMLBackend::run(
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
                OrtMemTypeDefault);

            Ort::Value inputTensor = Ort::Value::CreateTensor<float>(
                memoryInfo,
                const_cast<float*>(input.data.data()),
                input.data.size(),
                input.shape.data(),
                input.shape.size());

            Ort::RunOptions runOptions;

            auto ortOutputs = m_impl->session->Run(
                runOptions,
                m_impl->inputNamePointers.data(),
                &inputTensor,
                1,
                m_impl->outputNamePointers.data(),
                m_impl->outputNamePointers.size());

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
            error = OrtSupport::describeOrtException("DirectML 推理失败", e);

            outputs.clear();
            return false;
        }
        catch (const std::exception& e)
        {
            error = std::string("DirectML 推理失败：") + e.what();
            outputs.clear();
            return false;
        }
    }

    void DirectMLBackend::unloadModel()
    {
        if (!m_impl)
            return;

        m_impl->clearSessionState();
    }

    bool DirectMLBackend::isModelLoaded() const
    {
        return m_impl && m_impl->session != nullptr;
    }

    std::vector<int64_t> DirectMLBackend::inputShape() const
    {
        if (!isModelLoaded())
            return {};

        return OrtSupport::ioShape(*m_impl->session, true, 0);
    }

    std::vector<int64_t> DirectMLBackend::outputShape(size_t index) const
    {
        if (!isModelLoaded())
            return {};

        return OrtSupport::ioShape(*m_impl->session, false, index);
    }

    std::string DirectMLBackend::backendName() const
    {
        return "ONNX Runtime DirectML";
    }

    std::string DirectMLBackend::deviceName() const
    {
        if (!m_impl)
            return "DirectML GPU";

        return m_impl->deviceName;
    }
}
