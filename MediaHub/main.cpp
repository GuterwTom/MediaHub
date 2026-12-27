
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QList>
#include <QMessageBox>
#include <QTextStream>
#include <QTime>
#include <QTimer>

#include <objbase.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include "Mainwindow.h"
#include "Pages/MpvPlayerWindow.h"
#include "Util/AppLog.h"

namespace
{
    // 上次被强杀的 MediaHub 会留下一批 msedgewebview2.exe 子进程，
    // 它们还占着同一个 User Data 目录。这时候新实例去建 WebView2，
    // 实测会撞 0xC0000374（堆损坏）直接退出。启动前等它们退干净。
    int countOrphanWebViews()
    {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE)
        {
            return 0;
        }

        QList<DWORD> parents;
        PROCESSENTRY32W entry = {};
        entry.dwSize = sizeof(entry);

        if (Process32FirstW(snap, &entry))
        {
            do
            {
                if (_wcsicmp(entry.szExeFile, L"msedgewebview2.exe") == 0)
                {
                    parents.append(entry.th32ParentProcessID);
                }
            }
            while (Process32NextW(snap, &entry));
        }

        CloseHandle(snap);

        int orphans = 0;

        for (DWORD parent : parents)
        {
            HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, parent);

            if (handle == nullptr)
            {
                ++orphans;   // 父进程已经没了
                continue;
            }

            CloseHandle(handle);
        }

        return orphans;
    }

    void waitForOrphanWebViews()
    {
        for (int i = 0; i < 12 && countOrphanWebViews() > 0; ++i)
        {
            Sleep(200);
        }
    }
}

// 自动测试入口（只在排查问题时用，不影响正常启动）：
//   set MEDIAHUB_MPV_AUTOTEST=<视频路径或 URL>
// 启动后直接开高画质窗口播这个片源，每 2 秒把统计栏写进
// %TEMP%\mediahub_autotest.log，15 秒后自动退出。
static void runMpvAutoTest(const QString& source)
{
    auto* window = new MpvPlayerWindow;
    window->resize(1280, 720);

    // 取证时经常需要 1:1 或放大显示，否则截图会被缩放到窗口尺寸，
    // shader 的效果全部被缩放糊掉（这就是"开了增强也看不出来"的常见原因）。
    const QString sizeText = qEnvironmentVariable("MEDIAHUB_MPV_AUTOTEST_SIZE");
    if (!sizeText.isEmpty())
    {
        const QStringList parts = sizeText.split(QLatin1Char('x'));
        if (parts.size() == 2)
        {
            window->resize(parts.at(0).toInt(), parts.at(1).toInt());
        }
    }

    // 自动测试时把窗口钉在主屏一个固定位置：否则 Qt 会把它摆到副屏（负坐标）上，
    // 自动化点按钮算出来的屏幕坐标就全歪了，取证截图也截不到。
    const QString posText = qEnvironmentVariable("MEDIAHUB_MPV_AUTOTEST_POS");
    if (!posText.isEmpty())
    {
        const QStringList pos = posText.split(QLatin1Char(','));
        if (pos.size() == 2)
        {
            window->move(pos.at(0).toInt(), pos.at(1).toInt());
        }
    }

    window->show();

    // MEDIAHUB_MPV_AUTOTEST_AUDIO：另挂一条音轨，复现 B 站 DASH「音视频分离」。
    // B 站签名 URL 里带 `orderid=0,3` 这类逗号，早先把它塞进 loadfile 的选项列表
    // 会把列表截断、整个文件都加载不了，这个开关就是用来回归这个坑的。
    const QString autoTestAudio = qEnvironmentVariable("MEDIAHUB_MPV_AUTOTEST_AUDIO");
    // MEDIAHUB_MPV_AUTOTEST_CANDIDATES：视频换源候选（用 '|' 拼），
    // 用来回归「主地址加载不上 → 7 秒后自动换下一条」。
    const QString autoTestCandidates = qEnvironmentVariable("MEDIAHUB_MPV_AUTOTEST_CANDIDATES");
    // MEDIAHUB_MPV_AUTOTEST_REFERER：在线源要带的 Referer（回归防盗链/403）。
    const QString autoTestReferer = qEnvironmentVariable("MEDIAHUB_MPV_AUTOTEST_REFERER");
    QTimer::singleShot(700, window, [window, source, autoTestAudio, autoTestCandidates, autoTestReferer]()
    {
        window->playSource(source, autoTestReferer, QString(), autoTestAudio, QString(),
                           autoTestCandidates);
    });

    // MEDIAHUB_MPV_AUTOTEST_LIVESUB=1：开窗后自动打开实时字幕（取证/回归用）
    if (qEnvironmentVariableIsSet("MEDIAHUB_MPV_AUTOTEST_LIVESUB"))
    {
        QTimer::singleShot(2200, window, [window]() { window->toggleLiveSubtitle(); });
    }

    const int shaderPreset = qEnvironmentVariableIntValue("MEDIAHUB_MPV_AUTOTEST_SHADER");
    if (shaderPreset > 0)
    {
        QTimer::singleShot(1600, window, [window, shaderPreset]() {
            window->setShaderPreset(shaderPreset);
        });
    }

    // MEDIAHUB_MPV_AUTOTEST_TARGET：输出目标高度（0=自动，1440=2K，2160=4K，-1=原尺寸）
    if (qEnvironmentVariableIsSet("MEDIAHUB_MPV_AUTOTEST_TARGET"))
    {
        const int target = qEnvironmentVariableIntValue("MEDIAHUB_MPV_AUTOTEST_TARGET");
        QTimer::singleShot(1900, window, [window, target]() {
            window->setTargetHeight(target);
        });
    }

    // MEDIAHUB_MPV_AUTOTEST_TRT：等 mpv 把文件加载完之后切到 TensorRT 超分，
    // 用来自动验证「外部进程放大 + mpv 自定义流」这条路能不能跑起来。
    if (qEnvironmentVariableIsSet("MEDIAHUB_MPV_AUTOTEST_TRT"))
    {
        const int delay = qEnvironmentVariableIntValue("MEDIAHUB_MPV_AUTOTEST_TRT_DELAY");
        QTimer::singleShot(delay > 0 ? delay : 2500, window, [window]() {
            window->setTrtUpscale(true);
        });

        // 超分模式下的取证截图：MEDIAHUB_MPV_AUTOTEST_TRT_SHOT=<png 路径>
        const QString trtShot = qEnvironmentVariable("MEDIAHUB_MPV_AUTOTEST_TRT_SHOT");
        if (!trtShot.isEmpty())
        {
            QTimer::singleShot(11000, window, [window, trtShot]() {
                window->saveFrameTo(trtShot);
            });
        }
    }

    // MEDIAHUB_MPV_AUTOTEST_DENOISE：打开「降噪 + CAS 锐化」，给低码率源取证用。
    if (qEnvironmentVariableIsSet("MEDIAHUB_MPV_AUTOTEST_DENOISE"))
    {
        QTimer::singleShot(2500, window, [window]() { window->setDenoise(true); });
    }

    // MEDIAHUB_MPV_AUTOTEST_FRAME="<毫秒>:<png 路径>"：到点存一帧，做前后对比。
    const QString frameShot = qEnvironmentVariable("MEDIAHUB_MPV_AUTOTEST_FRAME");
    if (!frameShot.isEmpty())
    {
        // 只按第一个冒号切开：Windows 路径本身带 "C:\"
        const int sep = frameShot.indexOf(QLatin1Char(':'));
        if (sep > 0)
        {
            const int delay = frameShot.left(sep).toInt();
            const QString path = frameShot.mid(sep + 1);
            QTimer::singleShot(delay > 0 ? delay : 6000, window, [window, path]() {
                window->saveFrameTo(path);
            });
        }
    }

    // MEDIAHUB_MPV_UI_SHOT="<毫秒>:<png>"：把高画质窗口的 Qt 界面（底栏那排按钮）抓成图。
    // 视频区是 mpv 的原生窗口，抓出来是黑的；按钮是 Qt 控件，看得见样式。
    {
        const QString uiShot = qEnvironmentVariable("MEDIAHUB_MPV_UI_SHOT");
        const int sep = uiShot.indexOf(QLatin1Char(':'));
        if (!uiShot.isEmpty() && sep > 0)
        {
            const int delay = uiShot.left(sep).toInt();
            const QString path = uiShot.mid(sep + 1);
            QTimer::singleShot(delay > 0 ? delay : 6000, window, [window, path]() {
                window->grabChromeForTest(path);
            });
        }
    }

    // 复现"连点按钮"用：MEDIAHUB_MPV_AUTOTEST_SEQ="4000:stop,5000:play,6000:stop"
    const QString sequence = qEnvironmentVariable("MEDIAHUB_MPV_AUTOTEST_SEQ");
    for (const QString& step : sequence.split(QLatin1Char(','), Qt::SkipEmptyParts))
    {
        const QStringList parts = step.split(QLatin1Char(':'));
        if (parts.size() != 2)
        {
            continue;
        }

        const int delay = parts.at(0).toInt();
        const QString action = parts.at(1).trimmed();

        QTimer::singleShot(delay, window, [window, action]() {
            if (action == QStringLiteral("stop"))
            {
                window->stopPlayback();
            }
            else if (action == QStringLiteral("play"))
            {
                window->togglePlayPause();
            }
            else if (action.startsWith(QStringLiteral("shader")))
            {
                window->setShaderPreset(action.mid(6).toInt());
            }
            else if (action.startsWith(QStringLiteral("seek")))
            {
                window->seekToSeconds(action.mid(4).toDouble());
            }
            else if (action == QStringLiteral("audio"))
            {
                window->cycleAudioTrack();
            }
            else if (action.startsWith(QStringLiteral("speed")))
            {
                window->setPlaybackSpeed(action.mid(5).toDouble());
            }
        });
    }

    auto* dumpTimer = new QTimer(window);
    dumpTimer->setInterval(2000);
    QObject::connect(
        dumpTimer,
        &QTimer::timeout,
        window,
        [window]()
        {
            QFile file(QDir::temp().filePath(QStringLiteral("mediahub_autotest.log")));
            if (file.open(QIODevice::WriteOnly | QIODevice::Append))
            {
                QTextStream stream(&file);
                // 顶栏常驻信息条（源分辨率 / fps / 生效档位 / 丢帧）先落一行，
                // 验收"尺寸守卫与自动降档是否按预期生效"直接看这一行。
                stream << "INFO [" << window->infoSnapshot() << "]\n"
                       << window->statisticsSnapshot() << "\n";
            }
        });
    dumpTimer->start();

    // 自测截图：不用依赖桌面截屏权限，直接让窗口自己画一张。
    // mpv 的视频是原生子窗口，抓不到画面（会是黑的），但顶栏/底栏/浮层的
    // 位置和尺寸都能看清，正好用来验收布局。
    // 时间点要早于"3 秒自动收起控制条"，否则抓到的是一片黑。
    QTimer::singleShot(2000, window, [window]()
    {
        window->grab().save(
            QDir::temp().filePath(QStringLiteral("mediahub_player_shot.png")));
    });

    // 默认 15 秒后自动退出；点按钮这类交互测试要更久，用 SECS 拉长。
    int autoSecs = 15;
    if (qEnvironmentVariableIsSet("MEDIAHUB_MPV_AUTOTEST_SECS"))
    {
        autoSecs = qMax(3, qEnvironmentVariableIntValue("MEDIAHUB_MPV_AUTOTEST_SECS"));
    }
    QTimer::singleShot(autoSecs * 1000, qApp, &QApplication::quit);

    // 画质增强 A/B 取证：MEDIAHUB_MPV_AUTOTEST_SHOTS=<目录>
    // 暂停在同一帧上，依次切 关闭 / 真人实拍 / Anime4K S,M,VL，
    // 每档用 mpv 自己的 screenshot 存一张 PNG（离屏渲染，Qt 抓不到的子窗口也能取到）。
    const QString shotDir = qEnvironmentVariable("MEDIAHUB_MPV_AUTOTEST_SHOTS");

    if (!shotDir.isEmpty())
    {
        QDir().mkpath(shotDir);

        struct ShotStep
        {
            int delay;
            int preset;
            QString name;
        };

        // 前面的截图延时给渲染链重建留时间（换 shader 会重编译管线）。
        const ShotStep steps[] = {
            { 1600, 0, QStringLiteral("preset0_off.png") },
            { 3000, 1, QStringLiteral("preset1_live.png") },
            { 4400, 2, QStringLiteral("preset2_anime_s.png") },
            { 5800, 3, QStringLiteral("preset3_anime_m.png") },
            { 7200, 4, QStringLiteral("preset4_anime_vl.png") },
            { 8600, 5, QStringLiteral("preset5_upscale_m.png") },
        };

        // 先跳到固定位置再暂停，保证每档截的是同一帧。
        QTimer::singleShot(1000, window, [window]()
        {
            window->seekToSeconds(6.0);
        });

        QTimer::singleShot(1200, window, [window]()
        {
            window->togglePlayPause();   // 暂停
        });

        for (const ShotStep& step : steps)
        {
            QTimer::singleShot(step.delay, window, [window, step, shotDir]()
            {
                window->setShaderPreset(step.preset);
                window->saveFrameTo(QDir(shotDir).filePath(step.name));
            });
        }

        QTimer::singleShot(9600, qApp, &QApplication::quit);
    }
}

int main(int argc, char* argv[])
{
    // 初始化 COM STA
    HRESULT comResult = CoInitializeEx(
        nullptr,
        COINIT_APARTMENTTHREADED
    );

    if (FAILED(comResult))
    {
        MessageBoxW(
            nullptr,
            L"COM 初始化失败，无法启动 WebView2。",
            L"MediaHub",
            MB_OK | MB_ICONERROR
        );

        return -1;
    }

    QApplication app(argc, argv);

    // GUI 程序没有控制台，qDebug/qWarning 默认全部丢掉。
    // 统一落一份 %TEMP%\mediahub.log（tag=[ui]），和 [mpv] / [trt] 同一个文件，
    // 排查时不用再对三份日志的时间戳。
    AppLog::resetIfRequested();
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& msg)
    {
        AppLog::write("ui", msg);
    });

    QApplication::setApplicationName("MediaHub");
    QApplication::setApplicationVersion("1.0.0");
    QApplication::setOrganizationName("MediaHub");

    // 应用图标：编进 exe 的资源（resources.qrc），
    // 任务栏、Alt+Tab、各窗口标题栏都走这一张，不需要外部文件。
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/mediahub.png")));

    // 让任务栏用 exe 自己的图标分组（否则可能显示成 python/宿主图标）。
    SetCurrentProcessExplicitAppUserModelID(L"MediaHub.VideoLiveCenter.1");

    const QString autoTestSource = qEnvironmentVariable("MEDIAHUB_MPV_AUTOTEST");

    if (!autoTestSource.isEmpty())
    {
        QFile::remove(QDir::temp().filePath(QStringLiteral("mediahub_autotest.log")));
        runMpvAutoTest(autoTestSource);
    }
    else
    {
        // 先等上一轮被强杀留下的 WebView2 子进程退干净，否则建环境时会崩。
        waitForOrphanWebViews();

        // 注意：必须活得比 app.exec() 长，所以放堆上（局部变量会在块结束时析构）。
        auto* window = new MainWindow;
        window->show();

        // MEDIAHUB_START_PAGE=<0..8>：启动后直接停在某一页（首页=0，AI 视频=2）。
        // 只是省一次手点，方便截图和排查。
        if (qEnvironmentVariableIsSet("MEDIAHUB_START_PAGE"))
        {
            const int page = qEnvironmentVariableIntValue("MEDIAHUB_START_PAGE");
            QTimer::singleShot(900, window, [window, page]() { window->showNavPage(page); });
        }

        // MEDIAHUB_SETTINGS_SCROLL=1：设置页打开后直接滚到快捷键表格。
        if (qEnvironmentVariableIsSet("MEDIAHUB_SETTINGS_SCROLL"))
        {
            QTimer::singleShot(1500, window, [window]() { window->scrollSettingsToShortcuts(); });
        }

        // MEDIAHUB_SETTINGS_EDIT=<动作 id>：直接打开该动作的改键对话框（截图 / 手测用）。
        const QString editId = qEnvironmentVariable("MEDIAHUB_SETTINGS_EDIT");
        if (!editId.isEmpty())
        {
            QTimer::singleShot(1600, window, [window, editId]()
            {
                window->openSettingsShortcutEditor(editId);
            });
        }

        // MEDIAHUB_UI_SIZE=1024x600：把主窗口设成这个尺寸。
        // 走 Qt 自己的 resize，和用户拖边框同一条路径，布局才会真的重排
        // （Win32 MoveWindow 绕过来以后实测 Qt 控件不重绘，取证会看到假象）。
        const QString uiSize = qEnvironmentVariable("MEDIAHUB_UI_SIZE");
        if (!uiSize.isEmpty())
        {
            const QStringList wh = uiSize.split(QLatin1Char('x'));
            if (wh.size() == 2)
            {
                QTimer::singleShot(1500, window, [window, wh]()
                {
                    window->resize(wh[0].toInt(), wh[1].toInt());
                });
            }
        }

        // MEDIAHUB_UI_SHOT=<png>：把主窗口按 Qt 自己画的样子抓一张 PNG 然后退出。
        // 给"下方空间不够时只显示按钮行"这类布局改动取证用：
        // WebView2 是原生层，grab() 抓不到它（会是空白），但下方面板是 Qt 控件，能看到。
        // MEDIAHUB_UI_SHOT_MS=<ms> 可改抓图时刻（默认 3200ms）——
        // 要抓"画面增强已开"的按钮态，得等 6 秒后那次自动开启，传 9000 才行。
        const QString uiShot = qEnvironmentVariable("MEDIAHUB_UI_SHOT");
        if (!uiShot.isEmpty())
        {
            const int shotMs = qEnvironmentVariableIntValue("MEDIAHUB_UI_SHOT_MS");
            QTimer::singleShot(shotMs > 0 ? shotMs : 3200, window, [window, uiShot]()
            {
                const bool ok = window->grab().save(uiShot);
                qInfo().noquote() << "[UI-TEST] 窗口截图" << (ok ? "已保存" : "保存失败")
                                  << uiShot << "尺寸" << window->size();
                window->close();
            });
        }

        // MEDIAHUB_LIVE_URL=<url>：打开这个页面，等一会儿自动开启「画面增强」。
        // 用来验证「抓窗口 → shader 增强 → 盖回原位」这条链路，
        // 不需要手动点按钮（自动化截图时点不到 Qt 之外的 z 序）。
        const QString liveUrl = qEnvironmentVariable("MEDIAHUB_LIVE_URL");
        if (!liveUrl.isEmpty())
        {
            QTimer::singleShot(500, window, [window, liveUrl]()
            {
                window->openUrlForTest(liveUrl);
            });

            QTimer::singleShot(6000, window, [window]()
            {
                window->startLiveEnhanceForTest();
            });

            // MEDIAHUB_LIVE_DUMP=<png>：把增强区域抓一帧存图，核对裁剪对不对。
            const QString dumpPath = qEnvironmentVariable("MEDIAHUB_LIVE_DUMP");
            if (!dumpPath.isEmpty())
            {
                QTimer::singleShot(9000, window, [window, dumpPath]()
                {
                    window->dumpLiveFrameForTest(dumpPath);
                });
            }

            // MEDIAHUB_LIVE_OFF=1：11 秒后再点一次按钮，验证关闭路径不崩。
            if (qEnvironmentVariableIsSet("MEDIAHUB_LIVE_OFF"))
            {
                QTimer::singleShot(11000, window, [window]()
                {
                    window->startLiveEnhanceForTest();
                });
            }

            // MEDIAHUB_LIVE_STRESS=1：开增强后依次全屏 / 还原 / 缩小窗口。
            // 回归"全屏和缩小时黑屏卡顿"：以前窗口尺寸一变就立刻重建会话，
            // 全屏动画那 200~300ms 里会连着重启十几次。现在要求矩形稳住 90ms 才重启，
            // 每段动作应该只看到 1 次 [LIVE] resync。
            if (qEnvironmentVariableIsSet("MEDIAHUB_LIVE_STRESS"))
            {
                QTimer::singleShot(11000, window, [window]()
                {
                    qInfo().noquote() << "[LIVE-TEST] 动作=进入全屏";
                    window->setWindowState(window->windowState() | Qt::WindowFullScreen);
                });
                QTimer::singleShot(15000, window, [window]()
                {
                    qInfo().noquote() << "[LIVE-TEST] 动作=退出全屏";
                    window->setWindowState(window->windowState() & ~Qt::WindowFullScreen);
                });
                QTimer::singleShot(19000, window, [window]()
                {
                    qInfo().noquote() << "[LIVE-TEST] 动作=缩到 1000x700";
                    window->resize(1000, 700);
                });
                QTimer::singleShot(23000, window, [window]()
                {
                    qInfo().noquote() << "[LIVE-TEST] 动作=收工";
                    window->close();
                });
            }
        }

        // MEDIAHUB_MPV_AUDIO_TEST=<网页地址>：验证「开高画质静音网页 → 关高画质恢复网页声音」。
        // 页面里要有能自动播放的 <video>（本地 html + 本地 mp4 即可）。
        const QString audioTestUrl = qEnvironmentVariable("MEDIAHUB_MPV_AUDIO_TEST");
        if (!audioTestUrl.isEmpty())
        {
            QTimer::singleShot(1200, window, [window, audioTestUrl]()
            {
                window->testMpvAudioRestore(audioTestUrl);
            });
            QTimer::singleShot(10500, window, [window]()
            {
                qInfo().noquote() << "[AUDIO-TEST] 收工";
                window->close();
            });
        }
    }

    int result = app.exec();

    // 释放 COM
    CoUninitialize();

    return result;
}
