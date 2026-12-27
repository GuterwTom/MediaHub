
#include "WindowCapture.h"

#include <QDebug>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QThread>

#include <atomic>
#include <mutex>
#include <vector>

#include <d3d11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

namespace wgc = winrt::Windows::Graphics::Capture;
namespace wgdx = winrt::Windows::Graphics::DirectX;

struct WindowCapture::Impl
{
    wgc::GraphicsCaptureItem item{ nullptr };
    wgc::Direct3D11CaptureFramePool pool{ nullptr };
    wgc::GraphicsCaptureSession session{ nullptr };

    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> context;
    winrt::com_ptr<ID3D11Texture2D> staging;

    QRect crop;
    FrameFn onFrame;

    // 裁剪区会被主线程改（setCrop），帧回调在系统线程池上读，得加锁。
    std::mutex cropMtx;
    HWND window = nullptr;
    int borderX = 0;
    int borderY = 0;

    std::atomic<bool> running{ false };
    std::atomic<int> frames{ 0 };
    QSize sourceSize;

    QString error;
    std::mutex mtx;
    std::vector<uint8_t> rgb;
};

WindowCapture::WindowCapture() : impl_(new Impl)
{
}

WindowCapture::~WindowCapture()
{
    stop();
    delete impl_;
}

bool WindowCapture::start(HWND window, QRect cropDevice, FrameFn onFrame, QString* error)
{
    stop();

    auto fail = [this, error](const QString& text)
    {
        impl_->error = text;
        if (error)
        {
            *error = text;
        }
        qDebug().noquote() << "[WGC]" << text;
        return false;
    };

    if (!window)
    {
        return fail(QStringLiteral("没有可捕获的窗口"));
    }

    if (!wgc::GraphicsCaptureSession::IsSupported())
    {
        return fail(QStringLiteral("系统不支持 Windows.Graphics.Capture（需要 Win10 1903+，"
                                  "且要在「设置 → 隐私 → 屏幕录制」里允许）"));
    }

    if (cropDevice.width() < 16 || cropDevice.height() < 16)
    {
        return fail(QStringLiteral("捕获区域太小：%1x%2")
                        .arg(cropDevice.width())
                        .arg(cropDevice.height()));
    }

    try
    {
        // 1) D3D11 设备（WGC 的帧只能落到 D3D11 纹理上）
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
        D3D_FEATURE_LEVEL got{};
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                       levels, 2, D3D11_SDK_VERSION,
                                       impl_->device.put(), &got, impl_->context.put());
        if (FAILED(hr))
        {
            return fail(QStringLiteral("D3D11CreateDevice 失败：0x%1")
                            .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0')));
        }

        winrt::com_ptr<IDXGIDevice> dxgiDevice = impl_->device.as<IDXGIDevice>();
        winrt::com_ptr<IInspectable> inspectable;
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgiDevice.get(),
                                                                 inspectable.put()));
        auto rtDevice = inspectable.as<wgdx::Direct3D11::IDirect3DDevice>();

        // 2) 窗口 → 捕获项
        auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem,
                                                     IGraphicsCaptureItemInterop>();
        winrt::check_hresult(interop->CreateForWindow(
            window,
            winrt::guid_of<wgc::GraphicsCaptureItem>(),
            winrt::put_abi(impl_->item)));

        // WGC 给的是「窗口内容」尺寸，比 GetWindowRect 少了一圈不可见的
        // 缩放边框（本机实测左右各 8px、上下各 8px）。调用方是按窗口矩形
        // 给的裁剪坐标，这里先减掉这圈边框，否则画面会整体错位。
        const auto itemSize = impl_->item.Size();

        RECT windowRect{};
        GetWindowRect(window, &windowRect);
        const int borderX = ((windowRect.right - windowRect.left) - itemSize.Width) / 2;
        const int borderY = ((windowRect.bottom - windowRect.top) - itemSize.Height) / 2;

        impl_->crop = QRect(cropDevice.x() - borderX,
                            cropDevice.y() - borderY,
                            cropDevice.width() & ~1,
                            cropDevice.height() & ~1);
        impl_->window = window;
        impl_->borderX = borderX;
        impl_->borderY = borderY;
        impl_->onFrame = std::move(onFrame);
        impl_->frames = 0;

        // 3) 帧池 + 会话（FreeThreaded：FrameArrived 在系统线程池上回调，
        //    不占用 Qt 主线程，抓帧再慢也不会卡界面）
        impl_->pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
            rtDevice, wgdx::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, itemSize);
        impl_->session = impl_->pool.CreateCaptureSession(impl_->item);

        try
        {
            impl_->session.IsCursorCaptureEnabled(false);
        }
        catch (...)
        {
        }
        try
        {
            // Win11 才有；Win10 调会抛，忽略即可。
            impl_->session.IsBorderRequired(false);
        }
        catch (...)
        {
        }

        Impl* d = impl_;
        impl_->pool.FrameArrived([d](const wgc::Direct3D11CaptureFramePool& sender, auto&&)
        {
            static std::atomic<int> arrived{ 0 };
            const int seen = arrived.fetch_add(1);
            if (seen < 3)
            {
                qDebug().noquote() << "[WGC] FrameArrived #" << seen << "running=" << d->running;
            }

            try
            {
                if (!d->running)
                {
                    return;
                }

            auto frame = sender.TryGetNextFrame();
            if (!frame)
            {
                return;
            }

            const auto content = frame.ContentSize();
            if (content.Width <= 0 || content.Height <= 0)
            {
                return;
            }

            std::lock_guard<std::mutex> lock(d->mtx);

            if (!d->staging || d->sourceSize.width() != content.Width ||
                d->sourceSize.height() != content.Height)
            {
                d->staging = nullptr;

                D3D11_TEXTURE2D_DESC desc{};
                desc.Width = static_cast<UINT>(content.Width);
                desc.Height = static_cast<UINT>(content.Height);
                desc.MipLevels = 1;
                desc.ArraySize = 1;
                desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                desc.SampleDesc.Count = 1;
                desc.Usage = D3D11_USAGE_STAGING;
                desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                if (FAILED(d->device->CreateTexture2D(&desc, nullptr, d->staging.put())))
                {
                    if (seen < 3)
                    {
                        qWarning().noquote() << "[WGC] 建 staging 纹理失败";
                    }
                    return;
                }
                d->sourceSize = QSize(content.Width, content.Height);
            }

            // 帧的表面 → 纹理
            auto surface = frame.Surface();
            auto access = surface.as<::Windows::Graphics::DirectX::Direct3D11::
                                         IDirect3DDxgiInterfaceAccess>();
            winrt::com_ptr<ID3D11Texture2D> texture;
            if (FAILED(access->GetInterface(IID_PPV_ARGS(texture.put()))))
            {
                if (seen < 3)
                {
                    qWarning().noquote() << "[WGC] 从 surface 取 D3D11 纹理失败";
                }
                return;
            }

            d->context->CopyResource(d->staging.get(), texture.get());

            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(d->context->Map(d->staging.get(), 0, D3D11_MAP_READ, 0, &mapped)))
            {
                if (seen < 3)
                {
                    qWarning().noquote() << "[WGC] Map staging 失败";
                }
                return;
            }

            // 裁剪（按窗口内容坐标裁）
            const QRect cropNow = [d]()
            {
                std::lock_guard<std::mutex> lock(d->cropMtx);
                return d->crop;
            }();
            QRect area = cropNow.intersected(QRect(0, 0, content.Width, content.Height));
            if (area.width() < 2 || area.height() < 2)
            {
                if (seen < 3)
                {
                    qWarning().noquote() << "[WGC] 裁剪区为空 crop=" << cropNow
                                         << "content=" << content.Width << content.Height;
                }
                d->context->Unmap(d->staging.get(), 0);
                return;
            }

            const int outW = area.width() & ~1;
            const int outH = area.height() & ~1;
            d->rgb.resize(static_cast<size_t>(outW) * outH * 3);

            const auto* base = static_cast<const uint8_t*>(mapped.pData);
            for (int y = 0; y < outH; ++y)
            {
                const uint8_t* srcRow = base +
                    static_cast<size_t>(area.y() + y) * mapped.RowPitch +
                    static_cast<size_t>(area.x()) * 4;
                uint8_t* dstRow = d->rgb.data() + static_cast<size_t>(y) * outW * 3;
                for (int x = 0; x < outW; ++x)
                {
                    dstRow[x * 3 + 0] = srcRow[x * 4 + 2];
                    dstRow[x * 3 + 1] = srcRow[x * 4 + 1];
                    dstRow[x * 3 + 2] = srcRow[x * 4 + 0];
                }
            }

            d->context->Unmap(d->staging.get(), 0);
            d->frames.fetch_add(1);

            if (d->onFrame)
            {
                d->onFrame(d->rgb.data(), outW, outH);
            }
            }
            catch (const winrt::hresult_error& e)
            {
                qWarning().noquote() << "[WGC] 抓帧出错：0x"
                                     << QString::number(static_cast<quint32>(e.code()), 16);
            }
            catch (...)
            {
                qWarning().noquote() << "[WGC] 抓帧出错（未知异常）";
            }
        });

        impl_->running = true;
        impl_->session.StartCapture();

        qDebug().noquote() << "[WGC] 开始捕获，窗口内容" << itemSize.Width << "x"
                           << itemSize.Height << "，裁剪" << impl_->crop;
        return true;
    }
    catch (const winrt::hresult_error& e)
    {
        return fail(QStringLiteral("Windows.Graphics.Capture 启动失败：0x%1 %2")
                        .arg(static_cast<quint32>(e.code()), 8, 16, QLatin1Char('0'))
                        .arg(QString::fromWCharArray(e.message().c_str())));
    }
    catch (...)
    {
        return fail(QStringLiteral("Windows.Graphics.Capture 启动失败（未知异常）"));
    }
}

bool WindowCapture::setCrop(QRect cropDevice)
{
    if (!impl_ || !impl_->running)
    {
        return false;
    }
    if (cropDevice.width() < 16 || cropDevice.height() < 16)
    {
        return false;
    }

    std::lock_guard<std::mutex> lock(impl_->cropMtx);
    // 尺寸必须和当前帧一致：帧尺寸是 start() 时定死的（rawvideo 管道），
    // 变了只能重启，由调用方去判断。
    if ((cropDevice.width() & ~1) != (impl_->crop.width() & ~1)
        || (cropDevice.height() & ~1) != (impl_->crop.height() & ~1))
    {
        return false;
    }

    impl_->crop = QRect(cropDevice.x() - impl_->borderX,
                        cropDevice.y() - impl_->borderY,
                        cropDevice.width() & ~1,
                        cropDevice.height() & ~1);
    return true;
}

void WindowCapture::stop()
{
    if (!impl_)
    {
        return;
    }

    impl_->running = false;

    if (impl_->session)
    {
        try
        {
            impl_->session.Close();
        }
        catch (...)
        {
        }
        impl_->session = nullptr;
    }

    if (impl_->pool)
    {
        try
        {
            impl_->pool.Close();
        }
        catch (...)
        {
        }
        impl_->pool = nullptr;
    }

    impl_->item = nullptr;
    impl_->onFrame = nullptr;
    {
        std::lock_guard<std::mutex> lock(impl_->mtx);
        impl_->staging = nullptr;
    }
}

bool WindowCapture::isRunning() const
{
    return impl_ && impl_->running;
}

int WindowCapture::frameCount() const
{
    return impl_ ? impl_->frames.load() : 0;
}

QSize WindowCapture::sourceSize() const
{
    return impl_ ? impl_->sourceSize : QSize();
}

QString WindowCapture::lastError() const
{
    return impl_ ? impl_->error : QString();
}

double WindowCapture::probeArrivalFps(HWND window, QRect cropDevice, int durationMs)
{
    if (durationMs < 100)
    {
        durationMs = 100;
    }

    WindowCapture capture;
    std::atomic<int> frames{ 0 };

    const bool started = capture.start(window, cropDevice,
        [&frames](const uint8_t*, int, int)
        {
            frames.fetch_add(1, std::memory_order_relaxed);
        },
        nullptr);

    if (!started)
    {
        return 0.0;
    }

    // 帧回调在系统线程池上，这里只要等够时间。
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < durationMs)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(5);
    }

    capture.stop();

    const double fps = frames.load() * 1000.0 / durationMs;
    qDebug().noquote() << "[WGC] 出帧率采样：" << fps << "fps（" << durationMs
                       << "ms 内 " << frames.load() << " 帧）";
    return fps;
}

bool WindowCapture::grabToPng(HWND window, QRect cropDevice, const QString& path, QString* error){
    WindowCapture capture;
    QImage image;

    const bool started = capture.start(window, cropDevice,
        [&image](const uint8_t* rgb, int width, int height)
        {
            if (!image.isNull() || !rgb)
            {
                return;
            }
            image = QImage(rgb, width, height, width * 3,
                           QImage::Format_RGB888).copy();
        },
        error);

    if (!started)
    {
        return false;
    }

    QElapsedTimer timer;
    timer.start();
    while (image.isNull() && timer.elapsed() < 3000)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(20);
    }

    capture.stop();

    if (image.isNull())
    {
        if (error)
        {
            *error = QStringLiteral("3 秒内没抓到帧");
        }
        return false;
    }

    return image.save(path);
}
