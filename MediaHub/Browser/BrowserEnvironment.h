#pragma once

#include <QString>
#include <functional>
#include <vector>
#include <wrl.h>
#include <WebView2.h>

// --------------------------------------------------------------
// BrowserEnvironment
//
// 进程级的 WebView2 Environment 单例。
//
// 为什么必须共享：
//   同一个 userDataFolder 在同一时刻只能有一个 Environment 进程组。
//   如果每个 WebViewWidget 各调一次
//   CreateCoreWebView2EnvironmentWithOptions（旧实现就是这样），
//   第一个标签能起来，第二个必然失败。
//
// 用法：
//   BrowserEnvironment::instance().acquire(
//       [](HRESULT hr, ICoreWebView2Environment* env, const QString& error)
//       {
//           // 回调在主线程（Qt GUI 线程）执行
//       });
//
// 回调可能被同步调用（Environment 已经就绪时），也可能异步调用。
// 两种情况下调用方都必须能正确接管。
// --------------------------------------------------------------

class BrowserEnvironment
{
public:
    using AcquireCallback = std::function<void(
        HRESULT hr,
        ICoreWebView2Environment* environment,
        const QString& errorMessage)>;

    static BrowserEnvironment& instance();

    // 取得共享 Environment。首次调用触发创建，其余调用排队等待同一个结果。
    // 失败时 errorMessage 非空，environment 为 nullptr。
    void acquire(AcquireCallback callback);

    // 是否已经有可用的 Environment。
    bool isReady() const;

    // 当前 Environment 建得好、但真正拉起浏览器进程时发现配置目录被别的
    // 进程组占着（CreateCoreWebView2Controller 返回 0x800700AA）时用这个：
    // 丢掉旧 Environment，换一个带 PID + 时间戳的新目录重新初始化，
    // 然后把新的 Environment 回调给调用方。最多换两次，之后老老实实报错。
    void reacquireWithNewFolder(AcquireCallback callback);

    // 获取缓存目录（<AppLocalData>/WebView2）。
    static QString userDataFolder();

private:
    BrowserEnvironment() = default;
    ~BrowserEnvironment() = default;

    BrowserEnvironment(const BrowserEnvironment&) = delete;
    BrowserEnvironment& operator=(const BrowserEnvironment&) = delete;

    void startInitialization();
    void finish(HRESULT hr, ICoreWebView2Environment* environment, const QString& error);

    // 配置目录被别的进程占着时（0x800700AA / ERROR_BUSY），换一个带时间戳的
    // 目录再试一次，别让用户只看到"浏览器创建失败"。
    void retryWithFallbackFolder();

    // 用 ComPtr 持有，避免裸指针生命周期问题。
    Microsoft::WRL::ComPtr<ICoreWebView2Environment> environment_;

    // 等待队列：Environment 还没就绪时所有请求都在这里排队。
    std::vector<AcquireCallback> waiting_;

    bool started_ = false;
    bool ready_ = false;
    bool failed_ = false;
    HRESULT result_ = S_OK;
    QString error_;

    // 当前正在用的配置目录，以及已经换过几次目录。
    QString activeFolder_;
    int fallbackAttempts_ = 0;
};
