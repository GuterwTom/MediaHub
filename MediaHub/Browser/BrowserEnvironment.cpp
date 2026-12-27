#include "BrowserEnvironment.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QStandardPaths>

#include <utility>
#include <string>

#include <objbase.h>
#include <windows.h>
#include "WebView2.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace
{
    QString formatHresult(HRESULT hr)
    {
        return QStringLiteral("0x%1")
            .arg(static_cast<unsigned long>(hr), 8, 16, QLatin1Char('0'));
    }

    // 0x800700AA = ERROR_BUSY：配置目录正被另一个 WebView2 进程组占着。
    // 典型来源：上一次 MediaHub 没退干净（包括提权启动、任务管理器也杀不掉的那种），
    // 或者同时开了两个版本的 exe。换一个目录就能绕开。
    constexpr HRESULT kHrProfileBusy = static_cast<HRESULT>(0x800700AAL);

    QString fallbackFolder()
    {
        QString base = QStandardPaths::writableLocation(
            QStandardPaths::AppLocalDataLocation);
        if (base.isEmpty())
        {
            base = QDir::tempPath() + QStringLiteral("/MediaHub");
        }

        return base + QStringLiteral("/WebView2-busy-%1-%2")
                          .arg(GetCurrentProcessId())
                          .arg(QDateTime::currentMSecsSinceEpoch());
    }
}

BrowserEnvironment& BrowserEnvironment::instance()
{
    // 函数内 static：第一次调用时构造，进程退出时析构。
    // 这里不持有 COM 对象之外的重资源，析构顺序问题可忽略。
    static BrowserEnvironment environment;
    return environment;
}

QString BrowserEnvironment::userDataFolder()
{
    // 同一个 userDataFolder 同时只能被一个 WebView2 进程组占用。
    // 第二个实例直接撞上去的表现是网页区全黑，甚至把宿主进程一起带崩
    // （0xc0000374 堆损坏）。所以这里用命名互斥量判断是否已有实例在用，
    // 有的话给本进程单独开一份带 PID 的配置目录，互不干扰。
    static const QString folder = []()
    {
        QString base = QStandardPaths::writableLocation(
            QStandardPaths::AppLocalDataLocation);

        // AppLocalDataLocation 在极少数情况下可能为空（例如没有设置
        // 应用名或环境异常）。退化到临时目录，而不是让路径变成 "/WebView2"。
        if (base.isEmpty())
        {
            base = QDir::tempPath() + QStringLiteral("/MediaHub");
        }

        // 显式覆盖（排障、或想把配置放到别的盘）。
        const QString override = qEnvironmentVariable("MEDIAHUB_WEBVIEW_DIR");
        if (!override.trimmed().isEmpty())
        {
            return override.trimmed();
        }

        // 句柄故意不关：进程活着就一直占着这个互斥量。
        HANDLE mutex = CreateMutexW(nullptr, TRUE,
                                    L"Local\\MediaHub.WebViewProfile.v1");
        const bool primaryTaken =
            (mutex != nullptr) && (GetLastError() == ERROR_ALREADY_EXISTS);

        if (primaryTaken)
        {
            return base + QStringLiteral("/WebView2-%1")
                              .arg(GetCurrentProcessId());
        }

        return base + QStringLiteral("/WebView2");
    }();

    return folder;
}

bool BrowserEnvironment::isReady() const
{
    return ready_;
}

void BrowserEnvironment::acquire(AcquireCallback callback)
{
    if (!callback)
    {
        return;
    }

    // 已完成：直接把结果交给调用方（同步回调）。
    if (ready_ || failed_)
    {
        callback(
            result_,
            ready_ ? environment_.Get() : nullptr,
            error_);
        return;
    }

    // 排队，等初始化完成统一回调。
    waiting_.push_back(std::move(callback));

    if (!started_)
    {
        startInitialization();
    }
}

void BrowserEnvironment::startInitialization()
{
    started_ = true;

    if (activeFolder_.isEmpty())
    {
        activeFolder_ = userDataFolder();
    }

    const QString folder = activeFolder_;
    QDir().mkpath(folder);

    auto handler =
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this](HRESULT result, ICoreWebView2Environment* environment) -> HRESULT
            {
                if (SUCCEEDED(result) && environment != nullptr)
                {
                    finish(S_OK, environment, QString());
                    return S_OK;
                }

                // 目录被占：自动换一个带 PID + 时间戳的目录再试，最多两次。
                // 用户看到的就不再是"浏览器创建失败"，而是照样能用（登录态另存一份）。
                if (result == kHrProfileBusy && fallbackAttempts_ < 2)
                {
                    retryWithFallbackFolder();
                    return S_OK;
                }

                const QString extra = (result == kHrProfileBusy)
                    ? QStringLiteral("配置目录正被另一个 MediaHub / WebView2 进程占用"
                                     "（先关掉所有 MediaHub 实例，"
                                     "或在任务管理器里结束残留进程）。")
                    : QStringLiteral("请确认已安装 Microsoft Edge WebView2 Runtime。");

                finish(
                    result,
                    nullptr,
                    QStringLiteral("WebView2 环境初始化失败（%1）。%2")
                        .arg(formatHresult(result), extra));

                return S_OK;
            });

    // 注意：传自定义 ICoreWebView2EnvironmentOptions 似乎会让 WebView2
    // 初始化异常（导航不工作），这里先恢复成不传 options。
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr,
        reinterpret_cast<LPCWSTR>(folder.utf16()),
        nullptr,
        handler.Get());

    if (FAILED(hr))
    {
        // 同步就失败（大多是参数/路径问题），同样按 busy 处理一次。
        if (hr == kHrProfileBusy && fallbackAttempts_ < 2)
        {
            retryWithFallbackFolder();
            return;
        }

        finish(
            hr,
            nullptr,
            QStringLiteral("无法启动 WebView2 环境创建（%1）。").arg(formatHresult(hr)));
    }
}

void BrowserEnvironment::reacquireWithNewFolder(AcquireCallback callback)
{
    // 已经换过两次就别再折腾了，把失败原因交回调用方。
    if (fallbackAttempts_ >= 2)
    {
        if (callback)
        {
            callback(
                FAILED(result_) ? result_ : kHrProfileBusy,
                nullptr,
                QStringLiteral("WebView2 配置目录被占用（0x800700aa），"
                               "换过两次目录仍然失败。"
                               "请先关掉所有 MediaHub 实例"
                               "（或在任务管理器里结束残留进程）再试。"));
        }
        return;
    }

    ++fallbackAttempts_;

    const QString previous = activeFolder_;
    activeFolder_ = fallbackFolder();

    qWarning("[MediaHub/Web] 控制器创建失败，配置目录被占用：%s，改用 %s",
             qUtf8Printable(previous),
             qUtf8Printable(activeFolder_));

    // 丢掉旧 Environment：它绑在旧目录上，继续用只会一直返回 busy。
    environment_.Reset();
    ready_ = false;
    failed_ = false;
    result_ = S_OK;
    error_.clear();
    waiting_.clear();
    started_ = false;

    if (callback)
    {
        waiting_.push_back(std::move(callback));
    }

    startInitialization();
}

void BrowserEnvironment::retryWithFallbackFolder()
{
    ++fallbackAttempts_;

    const QString previous = activeFolder_;
    activeFolder_ = fallbackFolder();

    qWarning("[MediaHub/Web] 配置目录被占用：%s，改用 %s",
             qUtf8Printable(previous),
             qUtf8Printable(activeFolder_));

    // 复用同一个 startInitialization()，activeFolder_ 已经换好，会直接用新目录。
    startInitialization();
}

void BrowserEnvironment::finish(
    HRESULT hr,
    ICoreWebView2Environment* environment,
    const QString& error)
{
    if (SUCCEEDED(hr) && environment != nullptr)
    {
        environment_ = environment;
        ready_ = true;
        failed_ = false;
        result_ = S_OK;
        error_.clear();
    }
    else
    {
        environment_.Reset();
        ready_ = false;
        failed_ = true;
        result_ = FAILED(hr) ? hr : E_FAIL;
        error_ = error.isEmpty()
            ? QStringLiteral("WebView2 环境初始化失败。")
            : error;
    }

    // 先把队列搬走再回调：回调里可能再次 acquire()（例如重试），
    // 此时应该拿到最终状态而不是被重复入队。
    std::vector<AcquireCallback> pending;
    pending.swap(waiting_);

    for (AcquireCallback& callback : pending)
    {
        if (!callback)
        {
            continue;
        }

        callback(
            result_,
            ready_ ? environment_.Get() : nullptr,
            error_);
    }
}
