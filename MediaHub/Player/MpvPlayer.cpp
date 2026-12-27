
#include "MpvPlayer.h"
#include "Util/AppLog.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QStringList>

#include <string>
#include <vector>

namespace
{
    // ---- libmpv 导出函数签名（与 client.h 一致，只是这里不做编译期依赖）----

    typedef void* mpv_handle;

    struct MpvEvent
    {
        int eventId;                 // mpv_event_id
        int error;                   // 负数表示失败
        unsigned long long replyUserdata;
        void* data;
    };

    enum
    {
        MPV_EVENT_NONE = 0,
        MPV_EVENT_START_FILE = 6,
        MPV_EVENT_END_FILE = 7,
        MPV_EVENT_FILE_LOADED = 8
    };

    typedef mpv_handle* (*FnCreate)();
    typedef int (*FnInitialize)(mpv_handle*);
    typedef int (*FnSetOptionString)(mpv_handle*, const char*, const char*);
    typedef int (*FnSetPropertyString)(mpv_handle*, const char*, const char*);
    typedef char* (*FnGetPropertyString)(mpv_handle*, const char*);
    typedef int (*FnCommand)(mpv_handle*, const char**);
    typedef const char* (*FnErrorString)(int);
    typedef MpvEvent* (*FnWaitEvent)(mpv_handle*, double);
    typedef void (*FnTerminateDestroy)(mpv_handle*);
    typedef void (*FnFree)(void*);
    typedef unsigned long (*FnClientApiVersion)();
    typedef int (*FnRequestLogMessages)(mpv_handle*, const char*);

    // ---- 自定义只读流（mpv_stream_cb_add_ro）----
    typedef long long (*FnStreamRead)(void*, char*, unsigned long long);

    // 字段顺序必须和 client.h 里的 mpv_stream_cb_info 一致：
    // cookie, read_fn, seek_fn, size_fn, close_fn
    struct MpvStreamCbInfo
    {
        void* cookie;
        FnStreamRead readFn;
        void* seekFn;
        void* sizeFn;
        void* closeFn;
    };

    typedef int (*FnStreamOpenRo)(void*, char*, MpvStreamCbInfo*);
    typedef int (*FnStreamCbAddRo)(mpv_handle*, const char*, void*, FnStreamOpenRo);


    // mpv_event_log_message
    struct MpvEventLogMessage
    {
        const char* prefix;
        const char* level;
        const char* text;
        int logLevel;
    };

    enum { MPV_EVENT_LOG_MESSAGE = 2 };

    FnCreate pCreate = nullptr;
    FnInitialize pInitialize = nullptr;
    FnSetOptionString pSetOptionString = nullptr;
    FnSetPropertyString pSetPropertyString = nullptr;
    FnGetPropertyString pGetPropertyString = nullptr;
    // ---- screenshot-raw 用的 node 结构（与 client.h 的 mpv_node 一致）----
    struct MpvNode;

    struct MpvNodeList
    {
        int num;
        MpvNode* values;
        char** keys;
    };

    struct MpvByteArray
    {
        void* data;
        size_t size;
    };

    struct MpvNode
    {
        union
        {
            char* string;
            int flag;
            long long int64;
            double double_;
            MpvNodeList* list;
            MpvByteArray* ba;
        } u;
        int format;   // mpv_format
    };

    enum
    {
        MPV_FORMAT_NONE = 0,
        MPV_FORMAT_STRING = 1,
        MPV_FORMAT_FLAG = 3,
        MPV_FORMAT_INT64 = 4,
        MPV_FORMAT_NODE_MAP = 8,
        MPV_FORMAT_BYTE_ARRAY = 9,
        MPV_FORMAT_NODE_ARRAY = 7
    };

    typedef int (*FnCommandNode)(mpv_handle*, MpvNode*, MpvNode*);
    typedef void (*FnFreeNodeContents)(MpvNode*);

    FnCommandNode pCommandNode = nullptr;
    FnFreeNodeContents pFreeNodeContents = nullptr;

    FnCommand pCommand = nullptr;
    FnErrorString pErrorString = nullptr;
    FnWaitEvent pWaitEvent = nullptr;
    FnTerminateDestroy pTerminateDestroy = nullptr;
    FnFree pFree = nullptr;
    FnClientApiVersion pClientApiVersion = nullptr;
    FnRequestLogMessages pRequestLogMessages = nullptr;
    FnStreamCbAddRo pStreamCbAddRo = nullptr;

    // 同一时刻只支持一路外部流，所以回调信息放文件作用域。
    void* g_streamCookie = nullptr;
    FnStreamRead g_streamRead = nullptr;
    void* g_streamClose = nullptr;

    int streamOpenRo(void* /*userData*/, char* /*uri*/, MpvStreamCbInfo* info)
    {
        if (!info || !g_streamRead)
        {
            return -1;
        }
        info->cookie = g_streamCookie;
        info->readFn = g_streamRead;
        info->seekFn = nullptr;
        info->sizeFn = nullptr;
        info->closeFn = g_streamClose;
        return 0;   // 0 = 成功
    }


    template <typename T>
    bool bind(HMODULE module, const char* name, T& target)
    {
        target = reinterpret_cast<T>(
            reinterpret_cast<void*>(GetProcAddress(module, name)));
        return target != nullptr;
    }

    // 依次尝试：环境变量 → exe 同级 → exe/mpv → 源码树 third_party/mpv。
    QStringList candidatePaths()
    {
        QStringList paths;

        const QString fromEnv = qEnvironmentVariable("MEDIAHUB_MPV_DLL");
        if (!fromEnv.isEmpty())
        {
            paths << fromEnv;
        }

        const QString appDir = QCoreApplication::applicationDirPath();

        paths << appDir + QStringLiteral("/libmpv-2.dll");
        paths << appDir + QStringLiteral("/mpv/libmpv-2.dll");
        paths << appDir + QStringLiteral("/mpv-2.dll");

        // 从 exe 目录往上找仓库根（最多 6 级），
        // 和 FfmpegLocator 的做法保持一致：开发时直接吃 third_party。
        QDir dir(appDir);
        for (int i = 0; i < 6; ++i)
        {
            const QString candidate =
                dir.absolutePath() + QStringLiteral("/third_party/mpv/libmpv-2.dll");
            paths << candidate;
            if (!dir.cdUp())
            {
                break;
            }
        }

        return paths;
    }
}

MpvPlayer::MpvPlayer(LogFn log)
    : log_(std::move(log))
{
}

MpvPlayer::~MpvPlayer()
{
    stop();
}

void MpvPlayer::log(const QString& text)
{
    // 统一日志（%TEMP%\mediahub.log，tag=[mpv]）：mpv 相关问题经常直接把
    // 进程带走，崩溃后只能靠这份日志看最后一步走到哪。
    AppLog::write("mpv", text);

    if (log_)
    {
        log_(text);
    }
}

bool MpvPlayer::ensureLoaded()
{
    if (module_)
    {
        return true;
    }

    const QStringList candidates = candidatePaths();
    HMODULE module = nullptr;
    for (const QString& path : candidates)
    {
        if (!QFileInfo::exists(path))
        {
            continue;
        }

        module = LoadLibraryExW(
            reinterpret_cast<LPCWSTR>(path.utf16()),
            nullptr,
            LOAD_WITH_ALTERED_SEARCH_PATH);
        if (module)
        {
            libraryPath_ = path;
            break;
        }
    }

    if (!module)
    {
        lastError_ = QStringLiteral("找不到 libmpv-2.dll。请把它放到程序目录或 "
                                    "third_party/mpv/ 下。");
        log(lastError_);
        return false;
    }

    module_ = module;

    bool ok = true;
    ok = bind(module, "mpv_create", pCreate) && ok;
    ok = bind(module, "mpv_initialize", pInitialize) && ok;
    ok = bind(module, "mpv_set_option_string", pSetOptionString) && ok;
    ok = bind(module, "mpv_set_property_string", pSetPropertyString) && ok;
    ok = bind(module, "mpv_get_property_string", pGetPropertyString) && ok;
    ok = bind(module, "mpv_command", pCommand) && ok;
    // 冻结帧要用：抓当前显示帧不依赖窗口捕获，直接从 vo 拿像素。
    // 老版本 dll 没有这个符号也不影响主流程，只是失去冻结帧。
    bind(module, "mpv_command_node", pCommandNode);
    bind(module, "mpv_free_node_contents", pFreeNodeContents);
    ok = bind(module, "mpv_error_string", pErrorString) && ok;
    ok = bind(module, "mpv_wait_event", pWaitEvent) && ok;
    ok = bind(module, "mpv_terminate_destroy", pTerminateDestroy) && ok;
    ok = bind(module, "mpv_free", pFree) && ok;
    ok = bind(module, "mpv_client_api_version", pClientApiVersion) && ok;
    bind(module, "mpv_request_log_messages", pRequestLogMessages);
    // 自定义流：老一点儿的 libmpv 没有这个符号，绑定失败就当成功能不可用
    bind(module, "mpv_stream_cb_add_ro", pStreamCbAddRo);

    if (!ok)
    {
        lastError_ = QStringLiteral("libmpv-2.dll 导出的函数不完整，无法使用。");
        log(lastError_);
        FreeLibrary(module_);
        module_ = nullptr;
        return false;
    }

    if (pClientApiVersion)
    {
        const unsigned long version = pClientApiVersion();
        log(QStringLiteral("已加载 libmpv：%1（client API %2.%3）")
                .arg(libraryPath_)
                .arg(version >> 16)
                .arg(version & 0xFFFF));
    }

    return true;
}

bool MpvPlayer::start(WId hostWindow, const QString& vo)
{
    if (mpv_)
    {
        return true;
    }

    if (!ensureLoaded())
    {
        return false;
    }

    mpv_handle* handle = pCreate();
    if (!handle)
    {
        lastError_ = QStringLiteral("mpv_create 失败。");
        log(lastError_);
        return false;
    }

    auto setOption = [handle](const char* name, const QString& value)
    {
        pSetOptionString(handle, name, value.toUtf8().constData());
    };

    // 不读用户的全局 mpv.conf，行为完全由这里决定。
    setOption("config", QStringLiteral("no"));
    setOption("terminal", QStringLiteral("no"));
    setOption("msg-level", QStringLiteral("all=warn"));
    setOption("idle", QStringLiteral("yes"));
    // 播完停在最后一帧，而不是黑屏退出。
    setOption("keep-open", QStringLiteral("yes"));
    setOption("osc", QStringLiteral("no"));
    setOption("input-default-bindings", QStringLiteral("no"));
    setOption("input-vo-keyboard", QStringLiteral("no"));
    setOption("cursor-autohide", QStringLiteral("no"));
    setOption("hwdec", QStringLiteral("auto-safe"));
    setOption("background-color", QStringLiteral("#000000"));
    setOption("audio-client-name", QStringLiteral("MediaHub"));

    // ---- 字幕 ----
    // fuzzy：同目录下同名（或前缀同名）的 .srt/.ass/.vtt 自动挂上，
    // 这是本地看片最常见的用法；字幕样式交给 mpv 默认（白字黑边，缩放到窗口）。
    setOption("sub-auto", QStringLiteral("fuzzy"));
    setOption("sub-file-paths", QStringLiteral("subs;sub;subtitles"));
    // 外挂字幕常见 GBK 编码，auto 会按 BOM/统计判断，不会整篇乱码。
    setOption("sub-codepage", QStringLiteral("auto"));
    setOption("sub-font-size", QStringLiteral("46"));
    setOption("sub-border-size", QStringLiteral("3"));
    setOption("sub-shadow-offset", QStringLiteral("0"));
    // 底栏是浮在画面上的，字幕贴到 100 会被它压住，往上提一点。
    setOption("sub-pos", QStringLiteral("88"));

    // ---- 画质底座（libplacebo / vo=gpu-next）----
    // 这些和「增强档位」无关，是"默认就该开对"的一组：
    //   interpolation + display-resample：24/30fps 内容在 240Hz 屏上按屏幕刷新
    //     节拍重采样，平移镜头不再一顿一顿（GPU 代价几乎为零）。
    //   sigmoid-upscaling：放大时按 sigmoid 曲线映射亮度，避免高光过曝、
    //     中间调发灰（默认是 clip，观感偏"糊亮"）。
    //   linear-downscaling：在线性光下缩小，1080p 源塞进 1080p 窗口时
    //     细发丝/文字边缘不会发灰糊成一片。
    //   scale-antiring：缩放器振铃抑制，压掉高对比边缘的白边光晕。
    //   dither-depth=auto + temporal-dither：8bit 屏上把量化台阶打散，
    //     暗部渐变不出同心圆色带。
    //   deband-grain：去色带后补一点细颗粒，避免肤色/天空变成"塑料平涂"。
    setOption("video-sync", QStringLiteral("display-resample"));
    setOption("interpolation", QStringLiteral("yes"));
    setOption("tscale", QStringLiteral("oversample"));
    setOption("sigmoid-upscaling", QStringLiteral("yes"));
    setOption("linear-downscaling", QStringLiteral("yes"));
    setOption("scale-antiring", QStringLiteral("0.7"));
    setOption("dither-depth", QStringLiteral("auto"));
    setOption("temporal-dither", QStringLiteral("yes"));
    setOption("deband-grain", QStringLiteral("8"));

    // ---- 网络播放：尽量"装成正常浏览器 + 抗抖动" ----
    // UA 在 play() 里按片源再补一次（带 Referer 的站点才需要），这里给默认值。
    setOption("user-agent", QStringLiteral(
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
        "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"));
    // B 站直链是长连接分片，连接被中途回收时 mpv 默认只重连同一条地址，
    // 稍等一下往往还能接上；超时太短会让本来能恢复的连接直接判死。
    setOption("network-timeout", QStringLiteral("30"));
    // 多缓冲：CDN 抖动 5–10 秒以内不要立刻卡画面。
    setOption("cache", QStringLiteral("yes"));
    setOption("cache-secs", QStringLiteral("30"));
    setOption("demuxer-readahead-secs", QStringLiteral("30"));
    setOption("demuxer-max-bytes", QStringLiteral("256MiB"));
    setOption("demuxer-max-back-bytes", QStringLiteral("64MiB"));
    // 让 ffmpeg 的 http 层也自己重试，而不是一次 IO error 就交给上层。
    setOption("stream-lavf-o", QStringLiteral(
        "reconnect=1,reconnect_on_network_error=1,"
        "reconnect_delay_max=5,timeout=20"));

    // 嵌入模式下的 VO：gpu-next 最吃画质（libplacebo），但个别驱动上
    // 它建不出嵌入窗口，上层会用 gpu / direct3d 依次重试。
    if (!vo.isEmpty())
    {
        setOption("vo", vo);
        setOption("gpu-api", QStringLiteral("d3d11"));
        setOption("gpu-context", QStringLiteral("d3d11"));
    }

    // 嵌入：把 Qt 控件的 HWND 交给 mpv，mpv 在里面自己开子窗口渲染。
    setOption("wid", QString::number(static_cast<qulonglong>(hostWindow)));

    const int hr = pInitialize(handle);
    if (hr < 0)
    {
        lastError_ = QStringLiteral("mpv_initialize 失败：%1")
                         .arg(QString::fromUtf8(pErrorString(hr)));
        log(lastError_);
        pTerminateDestroy(handle);
        return false;
    }

    mpv_ = handle;
    fileLoaded_ = false;

    if (pRequestLogMessages)
    {
        pRequestLogMessages(static_cast<mpv_handle*>(mpv_), "warn");
    }

    log(QStringLiteral("mpv 实例已就绪（嵌入窗口 0x%1%2）")
            .arg(static_cast<qulonglong>(hostWindow), 0, 16)
            .arg(vo.isEmpty() ? QString() : QStringLiteral("，vo=") + vo));
    return true;
}

void MpvPlayer::requestLogMessages(const QString& level)
{
    if (mpv_ && pRequestLogMessages)
    {
        pRequestLogMessages(static_cast<mpv_handle*>(mpv_), level.toUtf8().constData());
    }
}

void MpvPlayer::stop()
{
    if (mpv_)
    {
        pTerminateDestroy(static_cast<mpv_handle*>(mpv_));
        mpv_ = nullptr;
        fileLoaded_ = false;
        pendingAudioUrl_.clear();
    }

    if (module_)
    {
        // 先停实例再卸库；这里保留已加载状态会更安全，
        // 但 DLL 是自持的，FreeLibrary 后 mpv 线程已完全退出，没有悬挂。
        FreeLibrary(module_);
        module_ = nullptr;
    }
}

bool MpvPlayer::command(const QStringList& args)
{
    if (!mpv_ || args.isEmpty())
    {
        return false;
    }

    std::vector<QByteArray> storage;
    storage.reserve(args.size());
    for (const QString& arg : args)
    {
        storage.push_back(arg.toUtf8());
    }

    std::vector<const char*> argv;
    argv.reserve(storage.size() + 1);
    for (const QByteArray& bytes : storage)
    {
        argv.push_back(bytes.constData());
    }
    argv.push_back(nullptr);

    const int hr = pCommand(static_cast<mpv_handle*>(mpv_), argv.data());
    if (hr < 0)
    {
        log(QStringLiteral("mpv 命令失败（%1）：%2")
                .arg(QString::fromUtf8(pErrorString(hr)), args.join(' ')));
        return false;
    }
    return true;
}

void MpvPlayer::setPropertyString(const QString& name, const QString& value)
{
    if (!mpv_)
    {
        return;
    }

    const int hr = pSetPropertyString(
        static_cast<mpv_handle*>(mpv_),
        name.toUtf8().constData(),
        value.toUtf8().constData());
    if (hr < 0)
    {
        log(QStringLiteral("设置属性 %1 失败：%2")
                .arg(name, QString::fromUtf8(pErrorString(hr))));
    }
}

// 抓 mpv 当前正在送显的那一帧（screenshot-raw）。
// 为什么不用窗口捕获：全屏/缩放切换正好发生在"vo 子窗口要销毁重建"的时刻，
// 从窗口上抓只会拿到黑块或旧尺寸；从 vo 拿最后送显的帧才和用户眼里的画面一致。
QImage MpvPlayer::screenshotRaw()
{
    if (!mpv_ || !pCommandNode || !pFreeNodeContents)
    {
        return QImage();
    }

    MpvNode item;
    item.format = MPV_FORMAT_STRING;
    item.u.string = const_cast<char*>("screenshot-raw");

    MpvNodeList list;
    list.num = 1;
    list.values = &item;
    list.keys = nullptr;

    MpvNode args;
    args.format = MPV_FORMAT_NODE_ARRAY;
    args.u.list = &list;

    MpvNode result;
    ZeroMemory(&result, sizeof(result));
    const int hr = pCommandNode(static_cast<mpv_handle*>(mpv_), &args, &result);
    if (hr < 0 || result.format != MPV_FORMAT_NODE_MAP || !result.u.list)
    {
        return QImage();
    }

    int w = 0;
    int h = 0;
    int stride = 0;
    QString format;
    const MpvByteArray* data = nullptr;
    for (int i = 0; i < result.u.list->num; ++i)
    {
        char* key = result.u.list->keys ? result.u.list->keys[i] : nullptr;
        if (!key)
        {
            continue;
        }
        const MpvNode& v = result.u.list->values[i];
        const QString k = QString::fromUtf8(key);
        if (k == QLatin1String("w") && v.format == MPV_FORMAT_INT64)
        {
            w = int(v.u.int64);
        }
        else if (k == QLatin1String("h") && v.format == MPV_FORMAT_INT64)
        {
            h = int(v.u.int64);
        }
        else if (k == QLatin1String("stride") && v.format == MPV_FORMAT_INT64)
        {
            stride = int(v.u.int64);
        }
        else if (k == QLatin1String("format") && v.format == MPV_FORMAT_STRING && v.u.string)
        {
            format = QString::fromUtf8(v.u.string);
        }
        else if (k == QLatin1String("data") && v.format == MPV_FORMAT_BYTE_ARRAY && v.u.ba)
        {
            data = v.u.ba;
        }
    }

    QImage image;
    if (w > 0 && h > 0 && stride > 0 && data && data->data
        && data->size >= size_t(stride) * size_t(h))
    {
        QImage::Format fmt = QImage::Format_Invalid;
        if (format == QLatin1String("rgb24"))
        {
            fmt = QImage::Format_RGB888;
        }
        else if (format == QLatin1String("bgr0"))
        {
            // B,G,R,X 的内存序正好等于 0xAARRGGBB（小端），可以直接当 RGB32 用
            fmt = QImage::Format_RGB32;
        }
        else if (format == QLatin1String("bgra"))
        {
            fmt = QImage::Format_ARGB32;
        }
        else if (format == QLatin1String("rgb0"))
        {
            fmt = QImage::Format_RGBX8888;
        }
        if (fmt != QImage::Format_Invalid)
        {
            image = QImage(static_cast<uchar*>(data->data), w, h, stride, fmt).copy();
        }
    }

    pFreeNodeContents(&result);
    return image;
}

QString MpvPlayer::getString(const QString& name) const
{
    if (!mpv_)
    {
        return QString();
    }

    char* value = pGetPropertyString(
        static_cast<mpv_handle*>(mpv_), name.toUtf8().constData());
    if (!value)
    {
        return QString();
    }

    const QString result = QString::fromUtf8(value);
    pFree(value);
    return result;
}

double MpvPlayer::getDouble(const QString& name, double fallback) const
{
    const QString text = getString(name);
    if (text.isEmpty())
    {
        return fallback;
    }

    bool ok = false;
    const double value = text.toDouble(&ok);
    return ok ? value : fallback;
}

bool MpvPlayer::getFlag(const QString& name) const
{
    const QString text = getString(name);
    return text == QStringLiteral("yes") || text == QStringLiteral("true");
}

void MpvPlayer::play(const QString& url,
                     const QString& referer,
                     const QString& audioUrl,
                     const QString& cookie)
{
    if (!mpv_ || url.isEmpty())
    {
        return;
    }

    // 先清掉上一次的请求头，避免跨站串味。
    // change-list 的 clr 操作也要带一个 value 参数（空字符串），
    // 只给 3 个参数会被 mpv 判成 invalid parameter。
    command({ QStringLiteral("change-list"),
              QStringLiteral("http-header-fields"),
              QStringLiteral("clr"),
              QString() });

    if (!referer.isEmpty())
    {
        command({ QStringLiteral("change-list"),
                  QStringLiteral("http-header-fields"),
                  QStringLiteral("append"),
                  QStringLiteral("Referer: ") + referer });
        command({ QStringLiteral("change-list"),
                  QStringLiteral("http-header-fields"),
                  QStringLiteral("append"),
                  QStringLiteral("User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
                                 "AppleWebKit/537.36 (KHTML, like Gecko) "
                                 "Chrome/131.0.0.0 Safari/537.36") });

        // 只带 Referer 的请求在部分 CDN 节点上会被当成"非正常页面请求"，
        // 把浏览器常发的几个头补齐，行为更接近真实页面播放。
        command({ QStringLiteral("change-list"),
                  QStringLiteral("http-header-fields"),
                  QStringLiteral("append"),
                  QStringLiteral("Accept: */*") });
        command({ QStringLiteral("change-list"),
                  QStringLiteral("http-header-fields"),
                  QStringLiteral("append"),
                  QStringLiteral("Accept-Language: zh-CN,zh;q=0.9,en;q=0.8") });
        command({ QStringLiteral("change-list"),
                  QStringLiteral("http-header-fields"),
                  QStringLiteral("append"),
                  QStringLiteral("Origin: ") + referer });
    }

    if (!cookie.isEmpty())
    {
        command({ QStringLiteral("change-list"),
                  QStringLiteral("http-header-fields"),
                  QStringLiteral("append"),
                  QStringLiteral("Cookie: ") + cookie });
        log(QStringLiteral("已带 Cookie（%1 项）")
                .arg(cookie.count(QLatin1Char(';')) + 1));
    }

    // B 站的 DASH 音轨是独立一条地址。
    // 注意：audio-file 不是运行时可写的属性（会报 property not found），
    // 它只能作为「文件级选项」在 loadfile 时一起传进去——
    // 但那个参数是逗号分隔的选项列表，而 B 站签名 URL 里带 `orderid=0,3`，
    // 逗号会把列表截断，loadfile 直接失败（症状：一直"正在加载…"）。
    // 所以这里只记下来，等 FILE_LOADED 之后用 audio-add 单独挂。
    pendingAudioUrl_ = audioUrl;
    if (!audioUrl.isEmpty())
    {
        log(QStringLiteral("外挂音轨（会在文件加载后挂载）：%1").arg(audioUrl.left(120)));
    }

    fileLoaded_ = false;
    command({ QStringLiteral("loadfile"), url, QStringLiteral("replace") });
    log(QStringLiteral("开始加载：%1").arg(url));
}

void MpvPlayer::togglePause()
{
    setPaused(!isPaused());
}

void MpvPlayer::setPaused(bool paused)
{
    if (!mpv_)
    {
        return;
    }

    setPropertyString(QStringLiteral("pause"),
                      paused ? QStringLiteral("yes") : QStringLiteral("no"));
}

bool MpvPlayer::isPaused() const
{
    return getFlag(QStringLiteral("pause"));
}

void MpvPlayer::stopPlayback()
{
    command({ QStringLiteral("stop") });
    fileLoaded_ = false;
}

void MpvPlayer::setVolume(int volume)
{
    const int clamped = qBound(0, volume, 100);
    setPropertyString(QStringLiteral("volume"), QString::number(clamped));
}

void MpvPlayer::seekAbsolute(double seconds)
{
    command({ QStringLiteral("seek"),
              QString::number(qMax(0.0, seconds), 'f', 3),
              QStringLiteral("absolute") });
}

void MpvPlayer::applyShaderChain(const QStringList& absolutePaths)
{
    // 每次先清空再逐条 append：mpv 的列表选项接受空列表表示"关掉"。
    command({ QStringLiteral("change-list"),
              QStringLiteral("glsl-shaders"),
              QStringLiteral("clr"),
              QString() });

    for (const QString& path : absolutePaths)
    {
        command({ QStringLiteral("change-list"),
                  QStringLiteral("glsl-shaders"),
                  QStringLiteral("append"),
                  QDir::toNativeSeparators(path) });
    }
}

bool MpvPlayer::addReadStreamProtocol(const QString& scheme, void* cookie,
                                      StreamReadFn readFn, StreamCloseFn closeFn)
{
    if (!mpv_)
    {
        lastError_ = QStringLiteral("mpv 实例还没起来");
        return false;
    }
    if (!pStreamCbAddRo)
    {
        lastError_ = QStringLiteral("这个 libmpv 没有 mpv_stream_cb_add_ro（不支持自定义流）");
        return false;
    }

    g_streamCookie = cookie;
    g_streamRead = readFn;
    g_streamClose = reinterpret_cast<void*>(closeFn);

    const int rc = pStreamCbAddRo(static_cast<mpv_handle*>(mpv_),
                                  scheme.toUtf8().constData(),
                                  nullptr,
                                  &streamOpenRo);
    if (rc < 0)
    {
        lastError_ = QStringLiteral("注册流协议 %1 失败：%2")
                         .arg(scheme, pErrorString ? QString::fromUtf8(pErrorString(rc)) : QString::number(rc));
        return false;
    }

    log(QStringLiteral("已注册自定义流协议：%1://").arg(scheme));
    return true;
}

void MpvPlayer::playRawStream(const QString& url, int width, int height, double fps,
                              const QString& audioFile)
{
    if (!mpv_)
    {
        return;
    }

    pendingAudioUrl_ = audioFile;
    fileLoaded_ = false;

    // demuxer=rawvideo 用的是 mpv 自带的裸流解复用器，它的参数是
    // demuxer-rawvideo-w/h/fps/mp-format，不是 lavf 的私有选项。
    // （早先按 lavf 传 video_size/pixel_format 完全不生效，mpv 一直按
    //  默认 1280x720@25 解，画面自然对不上。）
    setPropertyString(QStringLiteral("demuxer"), QStringLiteral("rawvideo"));
    setPropertyString(QStringLiteral("demuxer-rawvideo-w"), QString::number(width));
    setPropertyString(QStringLiteral("demuxer-rawvideo-h"), QString::number(height));
    setPropertyString(QStringLiteral("demuxer-rawvideo-fps"), QString::number(fps, 'f', 3));
    setPropertyString(QStringLiteral("demuxer-rawvideo-mp-format"), QStringLiteral("rgb24"));

    command({ QStringLiteral("loadfile"), url, QStringLiteral("replace") });
    log(QStringLiteral("开始加载外部流：%1（%2x%3 @ %4fps）")
            .arg(url)
            .arg(width)
            .arg(height)
            .arg(fps, 0, 'f', 2));
}

void MpvPlayer::poll()
{
    if (!mpv_)
    {
        return;
    }

    for (;;)
    {
        MpvEvent* event = pWaitEvent(static_cast<mpv_handle*>(mpv_), 0.0);
        if (!event || event->eventId == MPV_EVENT_NONE)
        {
            break;
        }

        if (event->eventId != MPV_EVENT_LOG_MESSAGE)
        {
            // 事件量很小（只在开始/结束/暂停时来），全记下来方便崩溃后定位。
            log(QStringLiteral("event %1（error %2）")
                    .arg(event->eventId)
                    .arg(event->error));
        }

        if (event->error < 0)
        {
            log(QStringLiteral("mpv 事件 %1 出错：%2")
                    .arg(event->eventId)
                    .arg(QString::fromUtf8(pErrorString(event->error))));
        }

        if (event->eventId == MPV_EVENT_LOG_MESSAGE && event->data)
        {
            const MpvEventLogMessage* message =
                static_cast<const MpvEventLogMessage*>(event->data);
            if (message->text)
            {
                QString text = QString::fromUtf8(message->text).trimmed();
                if (!text.isEmpty())
                {
                    log(QStringLiteral("[mpv] %1").arg(text));
                }
            }
        }

        if (event->eventId == MPV_EVENT_FILE_LOADED)
        {
            fileLoaded_ = true;
            log(QStringLiteral("文件已加载"));

            // 音轨等文件真正加载完再挂：audio-add 是单参数命令，
            // URL 里的逗号、&、= 都不会被当成选项列表分隔符。
            if (!pendingAudioUrl_.isEmpty())
            {
                const QString audio = pendingAudioUrl_;
                pendingAudioUrl_.clear();
                const bool ok = command({ QStringLiteral("audio-add"),
                                          audio,
                                          QStringLiteral("select") });
                log(ok ? QStringLiteral("已挂载外挂音轨")
                       : QStringLiteral("这个源没有音频轨，按无声继续播放"));
            }
        }
        else if (event->eventId == MPV_EVENT_END_FILE)
        {
            fileLoaded_ = false;
        }
        else if (event->eventId == MPV_EVENT_START_FILE)
        {
            fileLoaded_ = false;
        }
    }
}
