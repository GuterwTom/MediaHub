
#pragma once

#include <QWidget>
#include <QString>
#include <QPointer>
#include <QHash>
#include <QColor>
#include <functional>
#include <utility>
#include <vector>
#include "../detector/MediaInfo.h"
#include <QTimer>
#include <wrl.h>
#include <WebView2.h>

class WebViewWidget : public QWidget
{
public:
    explicit WebViewWidget(QWidget* parent = nullptr);
    ~WebViewWidget() override;

    void navigate(const QString& url);
    void goBack();
    void goForward();
    void reload();
    void stop();

    // 当前地址（以 WebView2 实际 Source 为准）。
    QString currentUrl() const { return currentUrl_; }
    bool isReady() const { return initialized_; }

    // 主题：把网页默认背景色设为对应颜色，避免加载瞬间闪白/闪黑。
    void setDarkTheme(bool dark);

    // 让网页自己触发全屏（例如视频播放器的全屏按钮）。
    // WebView2 的 ContainsFullScreenElementChanged 会通知上层。
    void requestFullscreen(bool enter);

    // 上层是否允许网页进入全屏（用于上层做窗口全屏）。
    void setContainsFullScreenElementCallback(
        std::function<void(bool)> callback);

    void setUrlChangedCallback(
        std::function<void(const QString&)> callback);

    // 页面标题变化（用于标签栏显示）。
    void setTitleChangedCallback(
        std::function<void(const QString&)> callback);

    // 网页请求打开新窗口（target=_blank 链接、中键点击、Ctrl+点击、
    // window.open 等）。WebView2 默认什么都不做，所以必须处理，
    // 否则这些操作看起来"点了没反应"。
    // 上层拿到 URL 后应当新开一个标签页，并在新标签里加载它。
    void setNewWindowRequestedCallback(
        std::function<void(const QString&)> callback);

    void setStatusCallback(
        std::function<void(const QString&)> callback);
    void setMediaInfoCallback(
        std::function<void(const MediaInfo&)> callback);

    // 让 WebView2 原生子窗口按当前控件尺寸重新铺满。
    // Qt 布局不会自动推动原生子窗口，父窗口尺寸/可见性变化后必须调用。
    void updateBounds();

    // ----------------------------------------------------------
    // 实时增强用的通用脚本执行入口
    // ----------------------------------------------------------

    // 在页面里执行一段 JS，完成后把结果（JSON 字符串）回调出来。
    // 用于实时取帧实验和性能测量，不参与正常浏览流程。
    // callback 可为空（不关心返回值时）。
    void executeScript(const QString& script,
                       std::function<void(bool ok, const QString& result)> callback);

    // ----------------------------------------------------------
    // 实时取帧通道（WebMessage）
    // ----------------------------------------------------------
    //
    // WebView2 的 WebMessage 是页面和宿主之间最直接的双向通道：
    //   - 页面通过 window.chrome.webview.postMessage(...) 发消息；
    //   - 宿主通过 PostWebMessageAsJson 发给页面。
    //
    // 实时取帧走这条通道，而不是反复 ExecuteScript：
    //   每帧一次 ExecuteScript 的编组开销太大，而且拿不到二进制数据。
    void setWebMessageCallback(std::function<void(const QString& message)> callback);

    // 额外挂一个页面消息监听者，返回 id，用 removeWebMessageListener 摘掉。
    // setWebMessageCallback 只有一个回调位，多个模块同时要用（取帧预览、
    // 画面增强跟手）就会互相踢掉，所以这里支持多个监听者共存。
    int addWebMessageListener(std::function<void(const QString&)> listener);
    void removeWebMessageListener(int id);

    // 页面发来的原始 JSON 文本（不带外层引号）。没有页面消息时什么也不做。
    void postWebMessage(const QString& json);

    // 安装一段"每份新文档都自动执行"的脚本。
    // 返回的 id 用来在需要时按名字移除（这里用脚本首行标识）。
    // installed 输出是否真的安装成功（WebView2 还没初始化时会失败）。
    void addDocumentScript(const QString& script, bool* installed = nullptr);

    // 移除一条按名字匹配的文档脚本。name 取脚本里唯一的字符串即可。
    void removeDocumentScript(const QString& name);

    // 把页面里的首帧检测脚本作为普通页面脚本执行。
    // 与 executeScript 的区别：结果不经过 JSON 转义，直接返回原始对象。
    void runLiveFrameProbe(
        std::function<void(bool ok, const QString& json)> callback);

    // 取某个站点当前的 Cookie，拼成 HTTP 请求头里那种 "a=1; b=2" 形式。
    // 给 mpv 播需要登录态的直链（例如 B 站 DASH）时用：这些 Cookie 里
    // 有的是 HttpOnly，页面 JS 读不到，只能从 WebView2 的 CookieManager 取。
    // 失败或没有 Cookie 时回调空字符串。
    void fetchCookieHeader(const QString& url,
                           std::function<void(const QString& header)> callback);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void initializeWebView();
    // 用给定 Environment 创建控制器；失败时按 0x800700AA 决定是否换目录重试。
    void createController(ICoreWebView2Environment* environment);
    void handleControllerFailure(HRESULT hr);
    void attachWebViewEvents();
    void reportStatus(const QString& message);
    void detectMedia();
    void startMediaDetection();
    void applyBackgroundColor();

    QTimer detectionTimer_;

    std::function<void(const MediaInfo&)> mediaInfoCallback_;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller_;
    Microsoft::WRL::ComPtr<ICoreWebView2> webView_;

    // 事件令牌在一次初始化里只注册一次，析构时逐个移除。
    // 旧实现把 add_NavigationCompleted 写在 NavigationCompleted 回调内部，
    // 每次导航都会重复注册，且令牌被覆盖导致泄漏。
    EventRegistrationToken navigationCompletedToken_{};
    EventRegistrationToken navigationStartingToken_{};
    EventRegistrationToken processFailedToken_{};
    EventRegistrationToken documentTitleChangedToken_{};
    EventRegistrationToken containsFullScreenElementChangedToken_{};
    EventRegistrationToken newWindowRequestedToken_{};
    EventRegistrationToken webMessageReceivedToken_{};

    bool hasNavigationCompletedToken_ = false;
    bool hasNavigationStartingToken_ = false;
    bool hasProcessFailedToken_ = false;
    bool hasDocumentTitleChangedToken_ = false;
    bool hasContainsFullScreenElementChangedToken_ = false;
    bool hasNewWindowRequestedToken_ = false;
    bool hasWebMessageReceivedToken_ = false;

    // 页面消息回调（实时取帧用）。
    std::function<void(const QString&)> webMessageCallback_;

    // 除主回调外的额外监听者：id → 回调。
    QHash<int, std::function<void(const QString&)>> webMessageListeners_;
    int nextWebMessageListenerId_ = 0;
    void ensureWebMessageHandler();

    // 已安装的文档脚本：WebView2 分配的 id。
    // 用脚本首行的标记字符串做键，方便按名字移除。
    std::vector<std::pair<QString, QString>> documentScripts_;

    QString pendingUrl_;
    QString currentUrl_;
    QString pageTitle_;

    bool darkTheme_ = true;

    std::function<void(const QString&)> urlChangedCallback_;
    std::function<void(const QString&)> titleChangedCallback_;
    std::function<void(bool)> containsFullScreenElementCallback_;
    std::function<void(const QString&)> newWindowRequestedCallback_;
    std::function<void(const QString&)> statusCallback_;

    bool initialized_ = false;

    // 控制器创建撞上配置目录被占（0x800700AA）时换过几次目录。
    int controllerRetries_ = 0;
};
