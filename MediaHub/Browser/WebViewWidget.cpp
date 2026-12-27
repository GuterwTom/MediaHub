
#include "WebViewWidget.h"
#include "BrowserEnvironment.h"

#include <QApplication>
#include <QDir>
#include <QResizeEvent>
#include <QShowEvent>
#include <QStandardPaths>
#include <QDebug>
#include <QDateTime>
#include <QFile>
#include <QTextStream>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QTimer>
#include <memory>
#include "../detector/MediaDetector.h"

#include <windows.h>
#include <objbase.h>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace
{
    QString formatHresult(HRESULT hr)
    {
        return QStringLiteral("0x%1")
            .arg(static_cast<unsigned long>(hr), 8, 16, QLatin1Char('0'));
    }

    // 把 CoreWebView2 的进程失败类型翻译成人话。
    QString describeProcessFailedKind(COREWEBVIEW2_PROCESS_FAILED_KIND kind)
    {
        switch (kind)
        {
        case COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED:
            return QStringLiteral("浏览器进程异常退出");
        case COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED:
            return QStringLiteral("页面渲染进程异常退出");
        case COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_UNRESPONSIVE:
            return QStringLiteral("页面渲染进程无响应");
        case COREWEBVIEW2_PROCESS_FAILED_KIND_FRAME_RENDER_PROCESS_EXITED:
            return QStringLiteral("页面框架进程异常退出");
        case COREWEBVIEW2_PROCESS_FAILED_KIND_UTILITY_PROCESS_EXITED:
            return QStringLiteral("工具进程异常退出");
        case COREWEBVIEW2_PROCESS_FAILED_KIND_SANDBOX_HELPER_PROCESS_EXITED:
            return QStringLiteral("沙箱辅助进程异常退出");
        case COREWEBVIEW2_PROCESS_FAILED_KIND_GPU_PROCESS_EXITED:
            return QStringLiteral("GPU 进程异常退出");
        case COREWEBVIEW2_PROCESS_FAILED_KIND_PPAPI_PLUGIN_PROCESS_EXITED:
            return QStringLiteral("插件进程异常退出");
        case COREWEBVIEW2_PROCESS_FAILED_KIND_PPAPI_BROKER_PROCESS_EXITED:
            return QStringLiteral("插件代理进程异常退出");
        case COREWEBVIEW2_PROCESS_FAILED_KIND_UNKNOWN_PROCESS_EXITED:
            return QStringLiteral("未知进程异常退出");
        default:
            return QStringLiteral("进程异常（类型 %1）")
                .arg(static_cast<int>(kind));
        }
    }
}

WebViewWidget::WebViewWidget(QWidget* parent)
    : QWidget(parent)
{
    // WebView2 需要一个原生窗口作为父 HWND。
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_DontCreateNativeAncestors);

    setMinimumSize(400, 300);

    detectionTimer_.setInterval(3000);
    connect(
        &detectionTimer_,
        &QTimer::timeout,
        this,
        &WebViewWidget::detectMedia);

    initializeWebView();
}

WebViewWidget::~WebViewWidget()
{
    detectionTimer_.stop();

    if (webView_)
    {
        if (hasNavigationCompletedToken_)
        {
            webView_->remove_NavigationCompleted(navigationCompletedToken_);
            hasNavigationCompletedToken_ = false;
        }
        if (hasNavigationStartingToken_)
        {
            webView_->remove_NavigationStarting(navigationStartingToken_);
            hasNavigationStartingToken_ = false;
        }
        if (hasProcessFailedToken_)
        {
            webView_->remove_ProcessFailed(processFailedToken_);
            hasProcessFailedToken_ = false;
        }
        if (hasDocumentTitleChangedToken_)
        {
            webView_->remove_DocumentTitleChanged(documentTitleChangedToken_);
            hasDocumentTitleChangedToken_ = false;
        }
        if (hasContainsFullScreenElementChangedToken_)
        {
            webView_->remove_ContainsFullScreenElementChanged(
                containsFullScreenElementChangedToken_);
            hasContainsFullScreenElementChangedToken_ = false;
        }
        if (hasNewWindowRequestedToken_)
        {
            webView_->remove_NewWindowRequested(newWindowRequestedToken_);
            hasNewWindowRequestedToken_ = false;
        }
        if (hasWebMessageReceivedToken_)
        {
            webView_->remove_WebMessageReceived(webMessageReceivedToken_);
            hasWebMessageReceivedToken_ = false;
        }

        // 卸载所有文档脚本，避免页面残留监听。
        for (const auto& entry : documentScripts_)
        {
            const std::wstring id = entry.second.toStdWString();
            webView_->RemoveScriptToExecuteOnDocumentCreated(id.c_str());
        }
        documentScripts_.clear();
    }

    if (controller_)
    {
        controller_->Close();
        controller_.Reset();
    }

    webView_.Reset();
    // environment_ 由 BrowserEnvironment 单例持有，这里不 Reset。
}

// --------------------------------------------------------------
// 初始化
// --------------------------------------------------------------

void WebViewWidget::initializeWebView()
{
    QPointer<WebViewWidget> guard(this);

    BrowserEnvironment::instance().acquire(
        [guard](HRESULT hr,
                ICoreWebView2Environment* environment,
                const QString& errorMessage) -> void
        {
            if (!guard)
            {
                return;
            }

            if (FAILED(hr) || environment == nullptr)
            {
                guard->reportStatus(errorMessage.isEmpty()
                    ? QStringLiteral("WebView2 环境初始化失败。")
                    : errorMessage);
                return;
            }

            guard->createController(environment);
        });
}

void WebViewWidget::createController(ICoreWebView2Environment* environment)
{
    if (!environment)
    {
        reportStatus(QStringLiteral("WebView2 环境未就绪。"));
        return;
    }

    // 排障开关：MEDIAHUB_WEBVIEW_FORCE_BUSY=1 时第一次创建直接按"目录被占"
    // 处理，用来验证换目录重试这条链路（真机上很难稳定制造 ERROR_BUSY：
    // 只有另一个 MediaHub 以不同权限级别（提权）运行时才会撞上）。
    if (controllerRetries_ == 0 &&
        qEnvironmentVariableIsSet("MEDIAHUB_WEBVIEW_FORCE_BUSY"))
    {
        reportStatus(QStringLiteral("（排障开关）模拟配置目录被占用。"));
        handleControllerFailure(static_cast<HRESULT>(0x800700AAL));
        return;
    }

    QPointer<WebViewWidget> guard(this);

    // 捕获一份 Environment 引用：异步回调期间 BrowserEnvironment 可能
    // 因为换目录把旧的 Environment 释放掉，裸指针会悬空。
    ComPtr<ICoreWebView2Environment> env(environment);

    HWND parentWindow = reinterpret_cast<HWND>(winId());

    HRESULT createResult = env->CreateCoreWebView2Controller(
        parentWindow,
        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [guard, env](HRESULT controllerResult,
                         ICoreWebView2Controller* controller) -> HRESULT
            {
                if (!guard)
                {
                    if (controller)
                    {
                        controller->Close();
                    }
                    return S_OK;
                }

                if (FAILED(controllerResult) || controller == nullptr)
                {
                    guard->handleControllerFailure(controllerResult);
                    return S_OK;
                }

                guard->controller_ = controller;

                HRESULT getResult = guard->controller_->get_CoreWebView2(
                    guard->webView_.GetAddressOf());

                if (FAILED(getResult) || !guard->webView_)
                {
                    guard->reportStatus(
                        QStringLiteral("无法获取 WebView2 浏览器对象。"));
                    return S_OK;
                }

                guard->controller_->put_IsVisible(TRUE);
                guard->applyBackgroundColor();
                guard->updateBounds();

                // 关掉 WebView2 自带的「状态栏」：鼠标停在链接上时它会在
                // 页面里弹一个白底小气泡显示目标网址（B 站直播视频区那层
                // 透明链接就挂着 https://www.bilibili.com），既挡画面又和
                // 深色界面不搭。
                {
                    Microsoft::WRL::ComPtr<ICoreWebView2Settings> settings;
                    if (SUCCEEDED(guard->webView_->get_Settings(&settings)) && settings)
                    {
                        settings->put_IsStatusBarEnabled(FALSE);
                    }
                }

                // 事件只在这里注册一次，之后所有导航复用同一个处理器。
                guard->attachWebViewEvents();

                guard->initialized_ = true;
                guard->reportStatus(
                    QStringLiteral("WebView2 浏览器初始化成功。"));

                // 有 pendingUrl 就导航过去；没有就停在 about:blank，
                // 由上层决定这个标签该显示什么（例如新建的空白标签）。
                // 旧实现这里硬编码了 bing，导致新建标签总会跳去首页。
                if (!guard->pendingUrl_.isEmpty())
                {
                    guard->navigate(guard->pendingUrl_);
                }
                else
                {
                    guard->webView_->Navigate(L"about:blank");
                }

                return S_OK;
            }).Get());

    if (FAILED(createResult))
    {
        handleControllerFailure(createResult);
    }
}

void WebViewWidget::handleControllerFailure(HRESULT hr)
{
    // 0x800700AA = ERROR_BUSY。
    //
    // 这个错误只在"真正拉起浏览器进程"这一步出现：
    // CreateCoreWebView2Environment 本身不锁目录，所以 Environment 建得好好的，
    // 一到 CreateCoreWebView2Controller 就 busy —— 说明目录被另一个
    // MediaHub（或上次没退干净的 WebView2 进程组）占着。
    // 光靠 Environment 层的重试救不回来，必须丢掉旧 Environment、换目录重建。
    constexpr HRESULT kHrProfileBusy = static_cast<HRESULT>(0x800700AAL);

    if (hr == kHrProfileBusy && controllerRetries_ < 2)
    {
        ++controllerRetries_;

        reportStatus(
            QStringLiteral("浏览器配置目录被占用，换目录重试（第 %1 次）。")
                .arg(controllerRetries_));

        QPointer<WebViewWidget> guard(this);

        BrowserEnvironment::instance().reacquireWithNewFolder(
            [guard](HRESULT result,
                    ICoreWebView2Environment* environment,
                    const QString& errorMessage) -> void
            {
                if (!guard)
                {
                    return;
                }

                if (FAILED(result) || environment == nullptr)
                {
                    guard->reportStatus(errorMessage.isEmpty()
                        ? QStringLiteral("WebView2 环境初始化失败。")
                        : errorMessage);
                    return;
                }

                guard->createController(environment);
            });

        return;
    }

    reportStatus(
        QStringLiteral("WebView2 控制器创建失败（%1）。")
            .arg(formatHresult(hr)));
}

void WebViewWidget::attachWebViewEvents()
{
    if (!webView_)
    {
        return;
    }

    QPointer<WebViewWidget> guard(this);

    // 导航开始：停掉上一次的媒体检测轮询，避免上一页的定时器继续跑。
    if (!hasNavigationStartingToken_)
    {
        HRESULT hr = webView_->add_NavigationStarting(
            Callback<ICoreWebView2NavigationStartingEventHandler>(
                [guard](ICoreWebView2* /*sender*/,
                        ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT
                {
                    if (!guard || !args)
                    {
                        return S_OK;
                    }

                    guard->detectionTimer_.stop();

                    LPWSTR uri = nullptr;
                    if (SUCCEEDED(args->get_Uri(&uri)) && uri)
                    {
                        const QString url = QString::fromWCharArray(uri);
                        CoTaskMemFree(uri);

                        guard->currentUrl_ = url;
                        if (guard->urlChangedCallback_)
                        {
                            guard->urlChangedCallback_(url);
                        }
                    }

                    return S_OK;
                }).Get(),
            &navigationStartingToken_);

        hasNavigationStartingToken_ = SUCCEEDED(hr);
    }

    // 网页请求打开新窗口：target=_blank、中键点击、Ctrl+点击、window.open。
    //
    // WebView2 默认对这类操作什么都不做，表现就是"点了没反应"。
    // 这里把 URL 抛给上层由上层新开标签页，并在本页面里把这次
    // 新窗口请求标记为"已由宿主处理"，避免 WebView2 再弹自己的窗口。
    if (!hasNewWindowRequestedToken_)
    {
        HRESULT hr = webView_->add_NewWindowRequested(
            Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                [guard](ICoreWebView2* /*sender*/,
                        ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT
                {
                    if (!guard || !args)
                    {
                        return S_OK;
                    }

                    LPWSTR uri = nullptr;
                    if (FAILED(args->get_Uri(&uri)) || !uri)
                    {
                        return S_OK;
                    }

                    const QString url = QString::fromWCharArray(uri);
                    CoTaskMemFree(uri);

                    // 告诉 WebView2 这个新窗口请求已经由宿主接管。
                    args->put_Handled(TRUE);

                    if (guard->newWindowRequestedCallback_)
                    {
                        guard->newWindowRequestedCallback_(url);
                    }

                    return S_OK;
                }).Get(),
            &newWindowRequestedToken_);

        hasNewWindowRequestedToken_ = SUCCEEDED(hr);
    }

    // 导航完成。
    if (!hasNavigationCompletedToken_)
    {
        HRESULT hr = webView_->add_NavigationCompleted(
            Callback<ICoreWebView2NavigationCompletedEventHandler>(
                [guard](ICoreWebView2* sender,
                        ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT
                {
                    if (!guard || !args)
                    {
                        return S_OK;
                    }

                    BOOL isSuccess = FALSE;
                    args->get_IsSuccess(&isSuccess);

                    if (!isSuccess)
                    {
                        COREWEBVIEW2_WEB_ERROR_STATUS status =
                            COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;

                        if (SUCCEEDED(args->get_WebErrorStatus(&status)))
                        {
                            guard->reportStatus(
                                QStringLiteral("网页加载失败（WebErrorStatus=%1）。")
                                    .arg(static_cast<int>(status)));
                        }
                        else
                        {
                            guard->reportStatus(QStringLiteral("网页加载失败。"));
                        }

                        guard->detectionTimer_.stop();
                        return S_OK;
                    }

                    guard->reportStatus(QStringLiteral("网页加载完成"));

                    if (sender)
                    {
                        LPWSTR source = nullptr;
                        if (SUCCEEDED(sender->get_Source(&source)) && source)
                        {
                            const QString url = QString::fromWCharArray(source);
                            CoTaskMemFree(source);

                            guard->currentUrl_ = url;
                            if (guard->urlChangedCallback_)
                            {
                                guard->urlChangedCallback_(url);
                            }
                        }
                    }

                    guard->startMediaDetection();
                    return S_OK;
                }).Get(),
            &navigationCompletedToken_);

        hasNavigationCompletedToken_ = SUCCEEDED(hr);
    }

    // 进程失败：至少要让用户看到发生了什么，而不是白屏。
    if (!hasProcessFailedToken_)
    {
        HRESULT hr = webView_->add_ProcessFailed(
            Callback<ICoreWebView2ProcessFailedEventHandler>(
                [guard](ICoreWebView2* /*sender*/,
                        ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT
                {
                    if (!guard || !args)
                    {
                        return S_OK;
                    }

                    COREWEBVIEW2_PROCESS_FAILED_KIND kind =
                        COREWEBVIEW2_PROCESS_FAILED_KIND_UNKNOWN_PROCESS_EXITED;

                    args->get_ProcessFailedKind(&kind);

                    guard->detectionTimer_.stop();
                    guard->reportStatus(
                        QStringLiteral("网页进程异常：%1。可按刷新重试。")
                            .arg(describeProcessFailedKind(kind)));

                    // 渲染进程挂了通常只能刷新恢复。
                    if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED &&
                        guard->webView_)
                    {
                        guard->webView_->Reload();
                    }

                    return S_OK;
                }).Get(),
            &processFailedToken_);

        hasProcessFailedToken_ = SUCCEEDED(hr);
    }

    // 网页内元素进入/退出全屏（视频播放器的全屏按钮会触发这里）。
    // WebView2 只负责通知，真正的窗口全屏由上层 MainWindow 处理。
    if (!hasContainsFullScreenElementChangedToken_)
    {
        HRESULT hr = webView_->add_ContainsFullScreenElementChanged(
            Callback<ICoreWebView2ContainsFullScreenElementChangedEventHandler>(
                [guard](ICoreWebView2* sender,
                        IUnknown* /*args*/) -> HRESULT
                {
                    if (!guard || !sender)
                    {
                        return S_OK;
                    }

                    BOOL contains = FALSE;
                    sender->get_ContainsFullScreenElement(&contains);

                    if (guard->containsFullScreenElementCallback_)
                    {
                        guard->containsFullScreenElementCallback_(contains != FALSE);
                    }

                    return S_OK;
                }).Get(),
            &containsFullScreenElementChangedToken_);

        hasContainsFullScreenElementChangedToken_ = SUCCEEDED(hr);
    }

    // 页面标题变化：给上层（标签栏）用。
    if (!hasDocumentTitleChangedToken_)
    {
        HRESULT hr = webView_->add_DocumentTitleChanged(
            Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
                [guard](ICoreWebView2* sender,
                        IUnknown* /*args*/) -> HRESULT
                {
                    if (!guard || !sender)
                    {
                        return S_OK;
                    }

                    LPWSTR title = nullptr;
                    if (SUCCEEDED(sender->get_DocumentTitle(&title)) && title)
                    {
                        guard->pageTitle_ = QString::fromWCharArray(title);
                        CoTaskMemFree(title);

                        if (guard->titleChangedCallback_)
                        {
                            guard->titleChangedCallback_(guard->pageTitle_);
                        }
                    }

                    return S_OK;
                }).Get(),
            &documentTitleChangedToken_);

        hasDocumentTitleChangedToken_ = SUCCEEDED(hr);
    }
}

// --------------------------------------------------------------
// 媒体检测
// --------------------------------------------------------------

void WebViewWidget::detectMedia()
{
    if (!webView_ || !initialized_)
    {
        return;
    }

    const QString script = MediaDetector::detectionScript();

    QPointer<WebViewWidget> weakThis(this);

    webView_->ExecuteScript(
        reinterpret_cast<LPCWSTR>(script.utf16()),
        Microsoft::WRL::Callback<
        ICoreWebView2ExecuteScriptCompletedHandler>(
            [weakThis](
                HRESULT errorCode,
                LPCWSTR resultObjectAsJson) -> HRESULT
            {
                if (!weakThis)
                {
                    return S_OK;
                }

                if (FAILED(errorCode) || !resultObjectAsJson)
                {
                    MediaInfo info;
                    info.status = QStringLiteral("网页检测执行失败");
                    info.reason = QStringLiteral("WebView2 ExecuteScript 失败");

                    if (weakThis->mediaInfoCallback_)
                    {
                        weakThis->mediaInfoCallback_(info);
                    }

                    return S_OK;
                }

                const QString result = QString::fromWCharArray(resultObjectAsJson);
                MediaInfo info = MediaDetector::parseResult(result);

                if (weakThis->mediaInfoCallback_)
                {
                    weakThis->mediaInfoCallback_(info);
                }

                return S_OK;
            }).Get());
}

void WebViewWidget::startMediaDetection()
{
    detectionTimer_.start(3000);
    detectMedia();
}

void WebViewWidget::setMediaInfoCallback(
    std::function<void(const MediaInfo&)> callback)
{
    mediaInfoCallback_ = std::move(callback);
}

// --------------------------------------------------------------
// 导航
// --------------------------------------------------------------

void WebViewWidget::navigate(const QString& url)
{
    pendingUrl_ = url;

    if (!initialized_ || !webView_)
    {
        return;
    }

    webView_->Navigate(reinterpret_cast<LPCWSTR>(url.utf16()));
}

void WebViewWidget::goBack()
{
    if (!webView_)
    {
        return;
    }

    BOOL canGoBack = FALSE;
    webView_->get_CanGoBack(&canGoBack);

    if (canGoBack)
    {
        webView_->GoBack();
    }
}

void WebViewWidget::goForward()
{
    if (!webView_)
    {
        return;
    }

    BOOL canGoForward = FALSE;
    webView_->get_CanGoForward(&canGoForward);

    if (canGoForward)
    {
        webView_->GoForward();
    }
}

void WebViewWidget::reload()
{
    if (webView_)
    {
        webView_->Reload();
    }
}

void WebViewWidget::stop()
{
    if (webView_)
    {
        webView_->Stop();
    }
}

// --------------------------------------------------------------
// 主题与布局
// --------------------------------------------------------------

void WebViewWidget::setDarkTheme(bool dark)
{
    if (darkTheme_ == dark)
    {
        return;
    }

    darkTheme_ = dark;
    applyBackgroundColor();
}

void WebViewWidget::applyBackgroundColor()
{
    if (!controller_)
    {
        return;
    }

    // WebView2 的背景色走 COREWEBVIEW2_COLOR（ARGB），
    // 不跟随 Qt 的 QSS，必须单独设置，否则切换主题时网页区会留一块旧底色。
    COREWEBVIEW2_COLOR color{};

    if (darkTheme_)
    {
        // 与 ThemeManager 深色主题的 #17191f 对齐。
        color.A = 255;
        color.R = 0x17;
        color.G = 0x19;
        color.B = 0x1f;
    }
    else
    {
        // 与浅色主题的 #f4f5f8 对齐。
        color.A = 255;
        color.R = 0xf4;
        color.G = 0xf5;
        color.B = 0xf8;
    }

    ComPtr<ICoreWebView2Controller2> controller2;
    if (SUCCEEDED(controller_.As(&controller2)) && controller2)
    {
        controller2->put_DefaultBackgroundColor(color);
    }
}

void WebViewWidget::updateBounds()
{
    if (!controller_)
    {
        return;
    }

    // put_Bounds 的单位是物理像素（DIP 换算由 WebView2 内部按自己的
    // DPI 感知状态处理）。Qt 的 width()/height() 是逻辑像素，在 125% /
    // 150% 缩放屏幕上两者差 1.0015 倍以上；不换算的话原生子窗口只会画
    // 出左上角一小块，其余区域保持黑/白底。
    //
    // devicePixelRatioF() 在窗口跨不同 DPI 的显示器时会变化，所以每次
    // 都实时取，不要缓存。
    const qreal dpr = devicePixelRatioF();
    const int pixelWidth = qMax(0, qRound(static_cast<qreal>(width()) * dpr));
    const int pixelHeight = qMax(0, qRound(static_cast<qreal>(height()) * dpr));

    RECT bounds{};
    bounds.left = 0;
    bounds.top = 0;
    bounds.right = bounds.left + pixelWidth;
    bounds.bottom = bounds.top + pixelHeight;

    controller_->put_Bounds(bounds);

    // 祖先控件被隐藏（例如切到别的页面）时 isVisible() 也会是 false，
    // 这时把 WebView2 一起隐藏，避免它盖在别的页面上。
    controller_->put_IsVisible(isVisible() ? TRUE : FALSE);
}

void WebViewWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateBounds();
}

void WebViewWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    updateBounds();

    if (controller_)
    {
        controller_->put_IsVisible(TRUE);
    }
}

void WebViewWidget::setUrlChangedCallback(
    std::function<void(const QString&)> callback)
{
    urlChangedCallback_ = std::move(callback);
}

void WebViewWidget::setTitleChangedCallback(
    std::function<void(const QString&)> callback)
{
    titleChangedCallback_ = std::move(callback);
}

void WebViewWidget::setNewWindowRequestedCallback(
    std::function<void(const QString&)> callback)
{
    newWindowRequestedCallback_ = std::move(callback);
}

void WebViewWidget::setContainsFullScreenElementCallback(
    std::function<void(bool)> callback)
{
    containsFullScreenElementCallback_ = std::move(callback);
}

void WebViewWidget::requestFullscreen(bool enter)
{
    if (!webView_)
    {
        return;
    }

    // WebView2 没有"强制退出网页全屏"的公开 API，
    // 但把窗口尺寸恢复后，网页侧的 fullscreen element 会保持；
    // 这里主动调用一次 document.exitFullscreen() 兜底。
    if (!enter)
    {
        webView_->ExecuteScript(
            L"document.fullscreenElement && document.exitFullscreen();",
            nullptr);
    }
}

void WebViewWidget::setStatusCallback(
    std::function<void(const QString&)> callback)
{
    statusCallback_ = std::move(callback);
}

// --------------------------------------------------------------
// 通用脚本执行
// --------------------------------------------------------------

void WebViewWidget::executeScript(
    const QString& script,
    std::function<void(bool ok, const QString& result)> callback)
{
    if (!webView_)
    {
        if (callback)
        {
            callback(false, QStringLiteral("WebView2 尚未初始化"));
        }
        return;
    }

    // 脚本按 UTF-16 交给 WebView2。
    // 注意：这里拷贝一份，因为回调可能在 ExecuteScript 返回之后才触发，
    // 而 QString 的临时对象会在作用域结束时析构。
    const std::wstring wideScript(script.toStdWString());

    webView_->ExecuteScript(
        wideScript.c_str(),
        Microsoft::WRL::Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [callback](HRESULT errorCode, LPCWSTR resultAsJson) -> HRESULT
            {
                if (FAILED(errorCode) || !resultAsJson)
                {
                    if (callback)
                    {
                        callback(false, QStringLiteral("脚本执行失败"));
                    }
                    return S_OK;
                }

                if (callback)
                {
                    callback(true, QString::fromWCharArray(resultAsJson));
                }

                return S_OK;
            }).Get());
}

// --------------------------------------------------------------
// 实时取帧通道（WebMessage + 文档脚本）
// --------------------------------------------------------------

void WebViewWidget::setWebMessageCallback(
    std::function<void(const QString& message)> callback)
{
    webMessageCallback_ = std::move(callback);
    ensureWebMessageHandler();
}

int WebViewWidget::addWebMessageListener(
    std::function<void(const QString&)> listener)
{
    if (!listener)
    {
        return 0;
    }

    ensureWebMessageHandler();
    const int id = ++nextWebMessageListenerId_;
    webMessageListeners_.insert(id, std::move(listener));
    return id;
}

void WebViewWidget::removeWebMessageListener(int id)
{
    if (id > 0)
    {
        webMessageListeners_.remove(id);
    }
}

void WebViewWidget::ensureWebMessageHandler()
{
    if (!webView_ || hasWebMessageReceivedToken_)
    {
        return;
    }

    // 页面发来的消息要在主线程处理吗？
    // WebView2 的回调默认跑在创建控件所在的 UI 线程，
    // 而我们的定时器和 Qt 界面都在这个线程上，所以直接分发即可。
    HRESULT hr = webView_->add_WebMessageReceived(
        Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this](ICoreWebView2* /*sender*/,
                   ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT
            {
                if (!args)
                {
                    return S_OK;
                }

                // TryGetWebMessageAsString 只对「字符串」消息有效；
                // 页面侧统一 postMessage(JSON.stringify(obj))，
                // 发的是字符串，所以这条路正好。
                LPWSTR text = nullptr;
                if (FAILED(args->TryGetWebMessageAsString(&text)) || !text)
                {
                    return S_OK;
                }

                const QString message = QString::fromWCharArray(text);
                CoTaskMemFree(text);

                if (webMessageCallback_)
                {
                    webMessageCallback_(message);
                }

                // 多个模块可以同时收页面消息：先拷一份再分发，
                // 免得监听器在回调里把自己摘掉导致遍历失效。
                if (!webMessageListeners_.isEmpty())
                {
                    const auto listeners = webMessageListeners_;
                    for (const auto& listener : listeners)
                    {
                        if (listener)
                        {
                            listener(message);
                        }
                    }
                }

                return S_OK;
            }).Get(),
        &webMessageReceivedToken_);

    hasWebMessageReceivedToken_ = SUCCEEDED(hr);
}

void WebViewWidget::postWebMessage(const QString& json)
{
    if (!webView_)
    {
        return;
    }

    // 页面侧收到的是字符串，所以宿主这边要把 JSON 再包成 JSON 字符串：
    // PostWebMessageAsJson 会把参数直接当作 JSON 值解析，
    // 要发字符串就必须是 "\"grab\"" 而不是 grab。
    std::wstring payload = json.toStdWString();

    const bool needsQuoting =
        !json.startsWith(QLatin1Char('{')) && !json.startsWith(QLatin1Char('[')) &&
        !json.startsWith(QLatin1Char('"'));

    if (needsQuoting)
    {
        QString escaped = json;
        escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
        escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
        payload = (QStringLiteral("\"") + escaped + QStringLiteral("\"")).toStdWString();
    }

    webView_->PostWebMessageAsJson(payload.c_str());
}

void WebViewWidget::addDocumentScript(const QString& script, bool* installed)
{
    if (installed)
    {
        *installed = false;
    }

    if (!webView_)
    {
        // 还没初始化是正常情况（标签页刚建好，WebView2 异步创建中），
        // 上层会在 NavigationCompleted 之后再装一次。这里不打日志刷屏。
        return;
    }

    // 用脚本首行的标记做键，方便 removeDocumentScript 按名字移除。
    // 约定：脚本必须以 "// mh-script: <名字>" 开头。
    QString name;
    const int lineEnd = script.indexOf(QLatin1Char('\n'));
    const QString firstLine = script.left(lineEnd < 0 ? script.size() : lineEnd);
    const QString marker = QStringLiteral("mh-script:");

    if (firstLine.contains(marker))
    {
        name = firstLine.mid(firstLine.indexOf(marker) + marker.size()).trimmed();
    }

    const std::wstring code(script.toStdWString());

    HRESULT hr = webView_->AddScriptToExecuteOnDocumentCreated(
        code.c_str(),
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            [this, name](HRESULT errorCode, LPCWSTR id) -> HRESULT
            {
                if (FAILED(errorCode) || !id)
                {
                    reportStatus(QStringLiteral("文档脚本安装失败（%1）")
                        .arg(formatHresult(errorCode)));
                    return S_OK;
                }

                if (!name.isEmpty())
                {
                    documentScripts_.emplace_back(name, QString::fromWCharArray(id));
                }

                return S_OK;
            }).Get());

    if (SUCCEEDED(hr) && installed)
    {
        *installed = true;
    }
}

void WebViewWidget::removeDocumentScript(const QString& name)
{
    if (!webView_)
    {
        return;
    }

    for (auto it = documentScripts_.begin(); it != documentScripts_.end(); ++it)
    {
        if (it->first == name)
        {
            const std::wstring id = it->second.toStdWString();
            webView_->RemoveScriptToExecuteOnDocumentCreated(id.c_str());
            documentScripts_.erase(it);
            return;
        }
    }
}

void WebViewWidget::fetchCookieHeader(
    const QString& url,
    std::function<void(const QString& header)> callback)
{
    Microsoft::WRL::ComPtr<ICoreWebView2_2> webView2;
    Microsoft::WRL::ComPtr<ICoreWebView2CookieManager> cookieManager;

    if (!webView_ ||
        FAILED(webView_.As(&webView2)) ||
        FAILED(webView2->get_CookieManager(&cookieManager)) ||
        !cookieManager)
    {
        if (callback)
        {
            callback(QString());
        }
        return;
    }

    const std::wstring target = url.toStdWString();

    // GetCookies 是异步的：结果在回调里拼，拼完再交回上层。
    const HRESULT hr = cookieManager->GetCookies(
        target.c_str(),
        Microsoft::WRL::Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [callback](HRESULT result, ICoreWebView2CookieList* list) -> HRESULT
            {
                QString header;

                if (SUCCEEDED(result) && list)
                {
                    UINT count = 0;
                    list->get_Count(&count);

                    for (UINT i = 0; i < count; ++i)
                    {
                        Microsoft::WRL::ComPtr<ICoreWebView2Cookie> cookie;
                        if (FAILED(list->GetValueAtIndex(i, &cookie)) || !cookie)
                        {
                            continue;
                        }

                        LPWSTR name = nullptr;
                        if (FAILED(cookie->get_Name(&name)) || !name)
                        {
                            continue;
                        }

                        LPWSTR value = nullptr;
                        const bool hasValue = SUCCEEDED(cookie->get_Value(&value));

                        if (!header.isEmpty())
                        {
                            header += QStringLiteral("; ");
                        }
                        header += QString::fromWCharArray(name);
                        header += QLatin1Char('=');
                        if (hasValue && value)
                        {
                            header += QString::fromWCharArray(value);
                        }

                        CoTaskMemFree(name);
                        if (value)
                        {
                            CoTaskMemFree(value);
                        }
                    }
                }

                if (callback)
                {
                    callback(header);
                }
                return S_OK;
            }).Get());

    if (FAILED(hr) && callback)
    {
        callback(QString());
    }
}

void WebViewWidget::runLiveFrameProbe(
    std::function<void(bool ok, const QString& json)> callback)
{
    // LiveFrameProbe.js 返回的是一个 Promise，WebView2 的 ExecuteScript
    // 不会等它，所以用「全局变量 + 轮询」的方式取回结果。
    const QString probeScript = MediaDetector::liveFrameProbeScript();

    const QString startScript = QStringLiteral(R"JS(
(() => {
    window.__mhProbeState = 'running';
    window.__mhProbeResult = null;
    window.__mhProbeError = null;
    try {
        const p = (
)JS") + probeScript + QStringLiteral(R"JS(
        );
        Promise.resolve(p).then(
            r => { window.__mhProbeResult = r; window.__mhProbeState = 'done'; },
            e => { window.__mhProbeError = String(e); window.__mhProbeState = 'error'; }
        );
        return 'started';
    } catch (e) {
        window.__mhProbeError = String(e);
        window.__mhProbeState = 'threw';
        return 'threw';
    }
})()
)JS");

    executeScript(
        startScript,
        [weakThis = QPointer<WebViewWidget>(this), callback](
            bool startOk, const QString&)
        {
            if (!weakThis)
            {
                return;
            }

            if (!startOk)
            {
                if (callback) callback(false, QStringLiteral("注入取帧脚本失败"));
                return;
            }

            auto attempts = std::make_shared<int>(0);
            auto timer = std::make_shared<QTimer>();
            auto poll = std::make_shared<std::function<void()>>();

            *poll = [weakThis, callback, attempts, timer, poll]()
            {
                if (!weakThis)
                {
                    timer->stop();
                    return;
                }

                // 50 × 300ms = 15 秒
                if (++(*attempts) > 50)
                {
                    timer->stop();
                    if (callback) callback(false, QStringLiteral("取帧实验超时"));
                    return;
                }

                weakThis->executeScript(
                    QStringLiteral(
                        "({s: window.__mhProbeState, "
                        "r: window.__mhProbeResult, "
                        "e: window.__mhProbeError})"),
                    [weakThis, callback, timer](bool ok, const QString& raw)
                    {
                        if (!weakThis) { timer->stop(); return; }
                        if (!ok || raw.isEmpty()) return;

                        // WebView2 的 ExecuteScript 返回的是「脚本返回值的 JSON 序列化」。
                        // 脚本返回对象时，字符串本身就是对象文本；
                        // 但有些情况下会再包一层字符串字面量，两种都兼容。
                        QString text = raw;

                        QJsonParseError parseError{};
                        QJsonDocument doc =
                            QJsonDocument::fromJson(text.toUtf8(), &parseError);

                        if (parseError.error != QJsonParseError::NoError)
                        {
                            return;
                        }

                        // 外层是字符串：取出字符串内容再解析一次。
                        if (doc.isNull())
                        {
                            return;
                        }

                        // QJsonDocument 只能承载对象或数组。
                        // 如果返回值实际是字符串字面量（形如 "\"{\\"s\\":...\"\""），
                        // fromJson 会失败，这时去掉外层引号再解析一次。
                        if (!doc.isObject())
                        {
                            QString inner = text.trimmed();
                            if (inner.startsWith(QLatin1Char('"')) &&
                                inner.endsWith(QLatin1Char('"')))
                            {
                                inner = inner.mid(1, inner.size() - 2);
                                // 反转义 \" 和 \\（脚本里几乎只会出现这两种）。
                                inner.replace(QStringLiteral("\\\""), QStringLiteral("\""));
                                inner.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
                                doc = QJsonDocument::fromJson(inner.toUtf8());
                            }
                        }

                        if (!doc.isObject()) return;

                        const QJsonObject obj = doc.object();
                        const QString state =
                            obj.value(QStringLiteral("s")).toString();

                        if (state == QLatin1String("done"))
                        {
                            timer->stop();
                            if (callback)
                            {
                                callback(true, QString::fromUtf8(
                                    QJsonDocument(obj.value(QStringLiteral("r")).toObject())
                                        .toJson(QJsonDocument::Compact)));
                            }
                        }
                        else if (state == QLatin1String("error") ||
                                 state == QLatin1String("threw"))
                        {
                            timer->stop();
                            if (callback)
                            {
                                callback(false, obj.value(QStringLiteral("e")).toString());
                            }
                        }
                    });
            };

            timer->setInterval(300);
            QObject::connect(timer.get(), &QTimer::timeout, [poll]() { (*poll)(); });
            timer->start();
        });
}

void WebViewWidget::reportStatus(const QString& message)
{
    // 既打调试输出，也落一份文件：Windows 上 GUI 进程没有控制台，
    // qDebug 在用户机器上等于消失，出问题时只能靠这份日志。
    // 路径：%TEMP%\mediahub_web.log
    static const QString logPath =
        QDir::tempPath() + QStringLiteral("/mediahub_web.log");

    QFile logFile(logPath);
    if (logFile.open(QIODevice::Append | QIODevice::Text))
    {
        QTextStream stream(&logFile);
        stream << QDateTime::currentDateTime().toString(Qt::ISODate)
               << " [" << reinterpret_cast<quintptr>(this) << "] "
               << message << "\n";
    }

    qDebug() << "[WebView2]" << message;

    if (statusCallback_)
    {
        statusCallback_(message);
    }
}
