#include "RealtimeEnhancer.h"

#include "../Enhancement/Core/EnhancementLog.h"

#include <QElapsedTimer>
#include <QStringLiteral>

#include <algorithm>
#include <chrono>

namespace MediaHub::Realtime
{
    using MediaHub::Enhancement::ImageEnhancer;

    namespace
    {
        // 等比缩放到高度不超过 maxHeight，并把宽高都取偶数。
        //
        // 为什么一定要偶数：模型内部有 stride-2 的下采样，
        // 奇数尺寸最后会差一个像素，分块拼接时边缘对不齐。
        QImage scaleToHeight(const QImage& source, int maxHeight)
        {
            if (source.isNull() || maxHeight <= 0)
            {
                return source;
            }

            const int sourceHeight = source.height();
            const int targetHeight = std::min(maxHeight, sourceHeight);

            if (targetHeight >= sourceHeight)
            {
                return source;
            }

            int targetWidth = qRound(
                static_cast<double>(source.width()) * targetHeight / sourceHeight);

            if (targetWidth < 2) targetWidth = 2;
            if (targetWidth % 2 != 0) ++targetWidth;

            int evenHeight = (targetHeight % 2 == 0) ? targetHeight : targetHeight - 1;
            if (evenHeight < 2) evenHeight = 2;

            return source.scaled(
                targetWidth,
                evenHeight,
                Qt::KeepAspectRatio,
                Qt::SmoothTransformation);
        }

        // 保证宽高都是偶数（模型 stride-2 的要求）。
        QImage makeEven(const QImage& source)
        {
            if (source.isNull())
            {
                return source;
            }

            if (source.width() % 2 == 0 && source.height() % 2 == 0)
            {
                return source;
            }

            int w = source.width() & ~1;
            int h = source.height() & ~1;

            if (w < 2) w = 2;
            if (h < 2) h = 2;

            return source.scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
    }

    RealtimeEnhancer::RealtimeEnhancer() = default;

    RealtimeEnhancer::~RealtimeEnhancer()
    {
        stop();
    }

    bool RealtimeEnhancer::start(
        const QString& modelPath,
        Enhancement::DevicePreference preference,
        int gpuIndex,
        std::string& error,
        std::string* fallbackReason)
    {
        if (running_.load())
        {
            stop();
        }

        if (modelPath.isEmpty())
        {
            error = "模型路径为空";
            return false;
        }

        {
            std::lock_guard<std::mutex> lock(statsMutex_);
            stats_ = Stats{};
        }

        {
            std::lock_guard<std::mutex> lock(slotMutex_);
            hasPending_ = false;
            pendingFrame_ = QImage();
        }

        // 启动前先验证一次模型能加载，并把模型信息读出来给界面显示。
        // 这次探测用的 enhancer 是局部的，销毁在本线程，
        // 不会和后面工作线程里那个会话冲突。
        {
            ImageEnhancer probe;

            if (gpuIndex >= 0)
            {
                probe.setPreferredGpuIndex(gpuIndex);
            }

            if (!probe.loadModel(modelPath.toStdWString(), error, preference, fallbackReason))
            {
                error = "加载模型失败：" + error;
                return false;
            }

            modelName_ = probe.modelName();
            scale_ = probe.scale() > 0 ? probe.scale() : Enhancement::kImageEnhancementScale;
            backendText_ = QString::fromStdString(
                probe.backendName() + " · " + probe.deviceName());
            probe.unloadModel();
        }

        // 工作线程要用的参数先存好，线程启动后自己加载模型。
        workerModelPath_ = modelPath;
        workerPreference_ = preference;
        workerGpuIndex_ = gpuIndex;

        cancelFlag_ = std::make_shared<std::atomic_bool>(false);
        exiting_.store(false);
        running_.store(true);

        worker_ = std::thread([this]() { workerLoop(); });

        log(QStringLiteral("实时增强已就绪 · %1 · %2").arg(modelName_, backendText_));

        return true;
    }

    void RealtimeEnhancer::stop()
    {
        if (!running_.load())
        {
            return;
        }

        running_.store(false);

        if (cancelFlag_)
        {
            cancelFlag_->store(true);
        }

        if (worker_.joinable())
        {
            worker_.join();
        }

        {
            std::lock_guard<std::mutex> lock(slotMutex_);
            hasPending_ = false;
            pendingFrame_ = QImage();
        }

        log(QStringLiteral("实时增强已停止"));
    }

    void RealtimeEnhancer::submit(const QImage& frame)
    {
        if (!running_.load() || frame.isNull())
        {
            return;
        }

        {
            std::lock_guard<std::mutex> lock(slotMutex_);

            // 槽位里还有没被取走的帧，说明工作线程还在算上一帧。
            // 直接覆盖它 = 丢帧。这是实时模式刻意为之的行为：
            // 宁可掉帧，也不能让队列越积越深把延迟拖到几秒。
            if (hasPending_)
            {
                std::lock_guard<std::mutex> statsLock(statsMutex_);
                ++stats_.dropped;
            }

            pendingFrame_ = frame;
            hasPending_ = true;
        }

        {
            std::lock_guard<std::mutex> lock(statsMutex_);
            ++stats_.submitted;
        }
    }

    void RealtimeEnhancer::setOutputHeight(int height)
    {
        outputHeight_.store(qMax(0, height));
    }

    void RealtimeEnhancer::setMaxInputHeight(int height)
    {
        maxInputHeight_.store(qMax(0, height));
    }

    void RealtimeEnhancer::setTileSize(int tileSize)
    {
        tileSize_.store(qBound(128, tileSize, 1024));
    }

    RealtimeEnhancer::Stats RealtimeEnhancer::stats() const
    {
        std::lock_guard<std::mutex> lock(statsMutex_);
        return stats_;
    }

    QString RealtimeEnhancer::statisticsText() const
    {
        const Stats current = stats();

        return QStringLiteral("收到 %1 帧 / 输出 %2 帧 / 丢弃 %3 帧 / 每帧 %4 ms（约 %5 fps）")
            .arg(current.submitted)
            .arg(current.processed)
            .arg(current.dropped)
            .arg(current.averageMs, 0, 'f', 1)
            .arg(current.effectiveFps(), 0, 'f', 1);
    }

    QImage RealtimeEnhancer::fitInput(const QImage& frame, bool* scaled) const
    {
        if (scaled)
        {
            *scaled = false;
        }

        if (frame.isNull())
        {
            return frame;
        }

        const int limit = maxInputHeight_.load();

        // 不限制输入高度时，只做偶数化。
        if (limit <= 0 || frame.height() <= limit)
        {
            return makeEven(frame);
        }

        const QImage result = scaleToHeight(frame, limit);

        if (scaled)
        {
            *scaled = true;
        }

        return result;
    }

    QImage RealtimeEnhancer::fitOutput(const QImage& frame, bool* scaled) const
    {
        if (scaled)
        {
            *scaled = false;
        }

        if (frame.isNull())
        {
            return frame;
        }

        const int limit = outputHeight_.load();

        // 0 = 不限制，直接返回模型原始 4x 输出。
        if (limit <= 0 || frame.height() <= limit)
        {
            return frame;
        }

        if (scaled)
        {
            *scaled = true;
        }

        return scaleToHeight(frame, limit);
    }

    void RealtimeEnhancer::workerLoop()
    {
        // 模型在这个线程里创建、也在这个线程里销毁。
        //
        // 这一点是有意为之：ONNX Runtime 的会话和 DirectML 的设备
        // 都绑在创建它们的线程/设备上下文上，跨线程释放容易出问题。
        ImageEnhancer enhancer;

        if (workerGpuIndex_ >= 0)
        {
            enhancer.setPreferredGpuIndex(workerGpuIndex_);
        }

        std::string loadError;
        std::string fallbackReason;

        if (!enhancer.loadModel(
                workerModelPath_.toStdWString(),
                loadError,
                workerPreference_,
                &fallbackReason))
        {
            log(QStringLiteral("实时增强：工作线程加载模型失败 —— %1")
                    .arg(QString::fromStdString(loadError)));
            running_.store(false);
            return;
        }

        if (!fallbackReason.empty())
        {
            log(QString::fromStdString(fallbackReason));
        }

        while (!exiting_.load() && running_.load())
        {
            QImage frame;

            {
                std::lock_guard<std::mutex> lock(slotMutex_);

                if (hasPending_)
                {
                    frame = pendingFrame_;
                    pendingFrame_ = QImage();
                    hasPending_ = false;
                }
            }

            if (frame.isNull())
            {
                // 没有新帧就歇一会儿。20 ms 足以跟上 50fps，
                // 又不会让 CPU 空转。
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                continue;
            }

            if (!running_.load())
            {
                break;
            }

            bool inputScaled = false;
            const QImage input = fitInput(
                frame.convertToFormat(QImage::Format_RGB888), &inputScaled);

            if (input.isNull())
            {
                std::lock_guard<std::mutex> lock(statsMutex_);
                ++stats_.failed;
                continue;
            }

            QElapsedTimer timer;
            timer.start();

            QImage enhanced;
            std::string error;

            const int tile = tileSize_.load();

            const bool ok = enhancer.enhance(
                input,
                enhanced,
                error,
                nullptr,                    // 实时模式不要进度回调
                cancelFlag_.get(),
                tile,
                Enhancement::kDefaultOverlap);

            const qint64 elapsedMs = timer.elapsed();

            if (!ok || enhanced.isNull())
            {
                // 取消导致的失败不算错误，直接安静退出循环。
                if (cancelFlag_ && cancelFlag_->load())
                {
                    break;
                }

                {
                    std::lock_guard<std::mutex> lock(statsMutex_);
                    ++stats_.failed;
                }

                log(QStringLiteral("实时增强：本帧失败 —— %1")
                        .arg(QString::fromStdString(error)));

                continue;
            }

            bool outputScaled = false;
            QImage finalImage = fitOutput(enhanced, &outputScaled);

            {
                std::lock_guard<std::mutex> lock(statsMutex_);
                ++stats_.processed;
                stats_.lastMs = static_cast<double>(elapsedMs);

                stats_.averageMs = (stats_.averageMs <= 0.0)
                    ? static_cast<double>(elapsedMs)
                    : stats_.averageMs * 0.8 + static_cast<double>(elapsedMs) * 0.2;
            }

            if (onResult_)
            {
                FrameResult result;
                result.image = finalImage;
                result.sourceWidth = input.width();
                result.sourceHeight = input.height();
                result.enhanceMs = elapsedMs;
                result.scaled = inputScaled || outputScaled;

                onResult_(result);
            }
        }

        enhancer.unloadModel();
    }

    void RealtimeEnhancer::log(const QString& message) const
    {
        if (onLog_)
        {
            onLog_(message);
        }
        else
        {
            MediaHub::Enhancement::EnhancementLog::info(message.toStdString());
        }
    }
}
