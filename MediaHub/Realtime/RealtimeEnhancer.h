#pragma once

#include "../Enhancement/Core/EnhancementEngine.h"
#include "../Enhancement/Image/ImageEnhancer.h"

#include <QImage>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace MediaHub::Realtime
{
    // ============================================================
    // RealtimeEnhancer：实时视频帧的 AI 增强
    // ============================================================
    //
    // 和离线增强（OfflineVideoEnhancer）的区别，见交接说明书 8.3：
    //   离线优先"质量和完整性"——逐帧处理，一帧都不能丢；
    //   实时优先"帧率、延迟和资源占用"——宁可丢帧，也不能越积越慢。
    //
    // 所以这里的核心是"带丢弃的流水线"：
    //
    //   FrameGrabber ──submit()──> [待处理槽位，只存最新一帧]
    //                                   │
    //                                   │ 工作线程取走
    //                                   ▼
    //                           ImageEnhancer::enhance()
    //                                   │
    //                                   │ onResult
    //                                   ▼
    //                                 界面显示
    //
    // 关键设计：待处理槽位只有一个。
    // 如果工作线程还在算上一帧，新来的帧会直接覆盖它——这就是"丢帧"。
    // 不这么做的话，当推理比取帧慢时（4x 超分基本必然如此），
    // 队列会无限增长，延迟从几百毫秒一路涨到几秒，最后看起来像卡死。
    //
    // 另外两个容易被忽略的点：
    //   - 输入先缩放到"可处理尺寸"。1280x720 直接 4x 要 700+ ms/帧，
    //     先把输入降到 480p 再 4x，出来的是 1920x1080，耗时降到约 1/4。
    //   - 取消标志用 shared_ptr，因为工作线程可能还在跑，
    //     而 RealtimeEnhancer 已经析构——不能直接指向成员变量。
    class RealtimeEnhancer
    {
    public:
        // 一帧增强完成（在工作线程里回调，界面必须自己转到主线程）。
        struct FrameResult
        {
            QImage image;              // 增强后的帧
            int sourceWidth = 0;       // 送进模型的输入宽
            int sourceHeight = 0;
            long long enhanceMs = 0;   // 本帧推理耗时
            bool scaled = false;       // 输出是否经过了缩回原尺寸
        };

        using ResultCallback = std::function<void(const FrameResult& result)>;
        using LogCallback = std::function<void(const QString& message)>;

        RealtimeEnhancer();
        ~RealtimeEnhancer();

        RealtimeEnhancer(const RealtimeEnhancer&) = delete;
        RealtimeEnhancer& operator=(const RealtimeEnhancer&) = delete;

        // 加载模型并启动工作线程。
        //   preference   推理设备偏好（Gpu 失败会自动回退 CPU）
        //   gpuIndex     指定显卡序号，-1 = 自动
        bool start(
            const QString& modelPath,
            Enhancement::DevicePreference preference,
            int gpuIndex,
            std::string& error,
            std::string* fallbackReason = nullptr
        );

        // 停止工作线程并等它退出。会等当前这一帧算完（不强制中断）。
        void stop();

        bool isRunning() const { return running_.load(); }

        // 提交一帧。如果工作线程还在算，上一帧会被覆盖丢弃。
        void submit(const QImage& frame);

        void setResultCallback(ResultCallback callback) { onResult_ = std::move(callback); }
        void setLogCallback(LogCallback callback) { onLog_ = std::move(callback); }

        // ---------------- 参数 ----------------

        // 输出高度上限（0 = 不对结果做缩放，直接用模型 4x 输出）。
        void setOutputHeight(int height);
        int outputHeight() const { return outputHeight_.load(); }

        // 送进模型前把输入限制到的最大高度（0 = 不限制，用原始分辨率）。
        // 这是实时模式最重要的性能开关：
        //   720p 输入 4x → 700 ms/帧；先降到 360p 再 4x → 约 150 ms/帧。
        void setMaxInputHeight(int height);
        int maxInputHeight() const { return maxInputHeight_.load(); }

        void setTileSize(int tileSize);
        int tileSize() const { return tileSize_.load(); }

        // ---------------- 统计 ----------------

        struct Stats
        {
            long long submitted = 0;   // 收到的帧
            long long processed = 0;   // 真正算完的帧
            long long dropped = 0;     // 因来不及而被覆盖丢弃的帧
            long long failed = 0;      // 推理失败的帧
            double lastMs = 0.0;       // 最近一帧耗时
            double averageMs = 0.0;    // 指数平均耗时

            double effectiveFps() const
            {
                return averageMs > 0.0 ? 1000.0 / averageMs : 0.0;
            }
        };

        Stats stats() const;

        QString statisticsText() const;

        QString modelName() const { return modelName_; }
        QString backendText() const { return backendText_; }
        int scale() const { return scale_; }

    private:
        void workerLoop();

        // 把输入缩放到 maxInputHeight 以内（等比）。
        QImage fitInput(const QImage& frame, bool* scaled) const;

        // 把 4x 结果缩到 outputHeight（等比）。
        QImage fitOutput(const QImage& frame, bool* scaled) const;

        void log(const QString& message) const;

        // ---- 工作线程 ----
        std::thread worker_;
        std::atomic_bool running_{ false };
        std::atomic_bool exiting_{ false };

        // 工作线程自己加载模型要用的参数（start() 里填好）。
        QString workerModelPath_;
        Enhancement::DevicePreference workerPreference_ = Enhancement::DevicePreference::Auto;
        int workerGpuIndex_ = -1;

        // 待处理槽位：只存最新一帧。
        mutable std::mutex slotMutex_;
        QImage pendingFrame_;
        bool hasPending_ = false;

        // 取消标志用 shared_ptr：工作线程可能比对象活得久一点。
        std::shared_ptr<std::atomic_bool> cancelFlag_;

        std::atomic<int> outputHeight_{ 1440 };
        std::atomic<int> maxInputHeight_{ 0 };
        std::atomic<int> tileSize_{ Enhancement::kDefaultTileSize };

        ResultCallback onResult_;
        LogCallback onLog_;

        mutable std::mutex statsMutex_;
        Stats stats_;

        QString modelName_ = QStringLiteral("Real-ESRGAN");
        QString backendText_;
        int scale_ = Enhancement::kImageEnhancementScale;
    };
}
