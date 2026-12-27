
#pragma once

#include <QMainWindow>
#include <QPixmap>
#include <QPointer>
#include <QStringList>
#include <QVector>
#include <functional>

class QLineEdit;
class QStackedWidget;
class QPushButton;
class QLabel;
class QTimer;
class QVBoxLayout;
class QSplitter;
class QWidget;
class QImage;
class WebViewWidget;
class ImageEnhancePage;
class VideoEnhancePage;
class RealtimeEnhancePage;
class HistoryPage;
class FavoritePage;
class VideoCenterPage;
class SettingsPage;
class TabBarStrip;
class MpvPlayerWindow;
class LiveEnhanceOverlay;

class MainWindow : public QMainWindow
{
public:
    // 导航项
    enum NavIndex
    {
        NavHome = 0,
        NavImageEnhance = 1,
        NavVideoEnhance = 2,
        NavRealtimeEnhance = 3,
        NavLive = 4,
        NavVideo = 5,
        NavFavorite = 6,
        NavHistory = 7,
        NavSettings = 8,
        NavCount = 9
    };

    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    // 进入/退出网页视频全屏（由 WebView2 的
    // ContainsFullScreenElementChanged 或用户按 F11 触发）。
    // 全屏时隐藏侧栏、地址栏、标签栏、标题和状态栏，只留网页；
    // 退出时恢复原来的窗口几何和所有控件。
    void setVideoFullscreen(bool fullscreen);
    bool isVideoFullscreen() const { return videoFullscreen; }

    // 按枚举值切到某一页（NavHome/NavVideoEnhance…）。
    // 给启动参数 MEDIAHUB_START_PAGE 和以后的"深链"用。
    void showNavPage(int index);

    // 自动化测试用：直接打开网页就地增强（等于点一次「✦ 画面增强」）。
    void startLiveEnhanceForTest();
    // 自动化测试用：在当前标签打开一个地址（不走地址栏输入）。
    void openUrlForTest(const QString& url);
    // 自动化测试用：验证「开高画质静音网页 → 关高画质恢复网页声音」整条链路。
    void testMpvAudioRestore(const QString& pageUrl);

    // 调试用：把当前「画面增强」抓到的区域存成 PNG（确认裁剪对不对）。
    bool dumpLiveFrameForTest(const QString& path);

    // 调试用：把高画质窗口的 Qt 界面（底栏那排按钮）抓成 PNG。
    void grabMpvChromeForTest(const QString& path);

    // 调试用：设置页滚到快捷键表格（截图取证用）。
    void scrollSettingsToShortcuts();

    // 调试用：设置页打开某个动作的改键对话框。
    void openSettingsShortcutEditor(const QString& id);

protected:
    // 允许把图片直接拖到窗口任意位置。
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

    // WebView2 是原生子窗口，焦点在它里面时按钮/快捷键事件根本不会
    // 传到 Qt 的 keyPressEvent。所以在应用级装一个事件过滤器兜住
    // F11 / Ctrl+T / Ctrl+W / Esc 这些"全局"快捷键。
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void setupUI();
    void setupConnections();
    void switchPage(int index);
    void navigateToUrl();
    void toggleTheme();
    void applyTheme();

    // 处理全局快捷键（按 ShortcutRegistry 里配置的键匹配），
    // 返回 true 表示已消费。
    bool handleGlobalShortcut(QKeyEvent* event);

    // 在当前标签页上跑一次实时取帧实验，结果弹窗显示。
    // 开发期工具，用于确定实时增强的技术路线。
    void runLiveFrameProbeOnCurrentTab();    void runVideoDiagnosticOnCurrentTab();
    void runSyncGrabTestOnCurrentTab();

    // 「高画质播放」：把当前标签页正在播的视频直链交给内嵌 libmpv，
    // 由 mpv 走硬解 + libplacebo + Anime4K shader 播放。
    // 拿不到直链（blob:/空）时如实提示，不影响网页里继续用 WebView2 播。
    void openMpvForCurrentVideo();
    // B 站专用：先解析 playurl 拿真实 DASH 地址，再连 Cookie 一起交给 mpv。
    void openMpvForBilibili(WebViewWidget* view, const QString& pageUrl);
    // B 站直播：页面里是 MSE，改走 getRoomPlayInfo 拿 http-flv 直链交给 mpv。
    void openMpvForBilibiliLive(WebViewWidget* view, const QString& pageUrl);
    void ensureMpvWindow();
    // 关掉高画质后，把网页播放器的声音还回去（开的时候被 pause + muted 了）。
    void restoreWebPlayerAudio();

    // 「✦ 画面增强」：抓不到直链的站点（YouTube/抖音/DRM 站）走窗口捕获
    // + shader 增强，把结果盖回网页视频原位。再点一次关掉。
    void toggleLiveEnhance();
    void stopLiveEnhance();
    // 工具栏和首页下方面板各有一个「画面增强」按钮，状态必须一致。
    void refreshLiveEnhanceButtons();
    // 增强层的显示方式：0=原位 1:1，1=放大 1.5 倍，2=铺满网页区域（伪全屏）。
    // 切换时只改目标矩形，mpv 自己会按新尺寸重画（放大由 shader 完成）。
    void setLiveDisplayMode(int mode, bool persist);
    int liveDisplayMode = 0;
    QRect liveTargetDip() const;
    void showLiveDisplayMenu(const QPoint& globalPos);
    void syncSettingsLiveDisplayMode();
    // ---- 多标签 ----
    struct BrowserTab
    {
        WebViewWidget* view = nullptr;
        QString title;
        QString url;
    };

    WebViewWidget* createTab(const QString& url = QString(), int insertIndex = -1);
    void closeTab(int index);
    void activateTab(int index);
    void wireTabCallbacks(WebViewWidget* view, int index);
    WebViewWidget* currentBrowser() const;
    void refreshTabBar();
    void updateTabTitle(int index, const QString& title);
    int indexOfBrowser(const WebViewWidget* view) const;

    bool darkTheme = true;

    QLineEdit* addressBar = nullptr;
    QStackedWidget* pages = nullptr;
    QStackedWidget* tabStack = nullptr;
    QWidget* homePage = nullptr;
    QVBoxLayout* homeLayout = nullptr;
    TabBarStrip* tabBar = nullptr;

    // 网页区 / 下方面板区之间的可拖动分隔条
    QSplitter* browserSplitter = nullptr;
    QWidget* browserLowerPanel = nullptr;
    QWidget* lowerTipsBox = nullptr;   // 四条使用说明：面板矮的时候整块藏起来，只留按钮行
    void updateLowerPanelLayout(bool allowShrink);  // 按可用高度决定"按钮 + 说明"还是"只显示按钮"

    QPushButton* themeButton = nullptr;
    QPushButton* backButton = nullptr;
    QPushButton* forwardButton = nullptr;
    QPushButton* refreshButton = nullptr;
    QPushButton* goButton = nullptr;
    QPushButton* loginButton = nullptr;
    QPushButton* mpvButton = nullptr;
    MpvPlayerWindow* mpvWindow = nullptr;
    // 高画质接管的是哪个标签页的哪个地址：关掉时只恢复它，别去动用户后来新开/新切的页面。
    QPointer<WebViewWidget> mpvOriginView;
    QString mpvOriginUrl;

    // 网页就地增强（窗口捕获 + 内嵌 mpv）
    QPushButton* liveEnhanceButton = nullptr;
    QPushButton* lowerLiveButton = nullptr;
    LiveEnhanceOverlay* liveOverlay = nullptr;
    QTimer* liveStatusTimer = nullptr;
    QTimer* liveSyncTimer = nullptr;
    QRect liveCrop;      // 最近一次「画面增强」用的裁剪区（相对窗口的物理像素）
    QRect liveDip;       // 视频在网页控件里的位置（逻辑像素）
    QSize liveViewport; // 最近的页面视口尺寸（CSS px），换算要看它
    QSize liveMainSize;  // 起增强时的主窗口尺寸：窗口一改，WGC 的捕获项尺寸就过期
    double liveFps = 30.0;
    bool liveRectBusy = false;
    bool liveVideoGone = false;   // 视频滚出可视区：覆盖层先收起来，回来再跟
    QRect livePendingRect;        // 上一次量到的视频矩形，连续两次一致才落地
qint64 livePendingMs = 0;     // 这个矩形第一次出现的时刻：要求它稳住 90ms 才重启（全屏动画期间不许重建）
int liveRestarts = 0;         // 这个会话为对齐重启过几次（全屏/拉伸的黑屏卡顿看这个数）
    int liveSyncTicks = 0;
    quint64 liveGen = 0;   // 每起/停一次增强都 +1，异步回调靠它认领自己的那一轮
    QPointer<WebViewWidget> liveView;

    // 页面主动推视频矩形用的通道：文档脚本只装一次，监听器跟着增强开关。
    QPointer<WebViewWidget> liveGeomView;
    QPointer<WebViewWidget> liveGeomListenerView;
    int liveGeomListenerId = 0;
    int liveGeomMessages = 0;   // 页面主动推过来多少次（滚动跟手的证据）
    int liveMaxDelta = 0;       // 这 2 秒里覆盖层离目标最远多少逻辑px（越小越跟手）
int liveRectFailures = 0;   // 连续几次量不到视频矩形（跨域 iframe / 受保护内容），够数就提示一次

    // 页面里视频的位置会变（滚动、切网页全屏、站点自己换布局）。
    // 只在起增强时算一次的话，覆盖层就会和视频错位，所以之后要按页面
    // 重新回报的矩形去改裁剪区；尺寸真变了才重启会话。
    void resyncLiveEnhanceGeometry(bool restartCapture);
    void syncLiveOverlayPosition();
    void applyLiveVideoRect(const QJsonObject& obj, bool forceRestart);
    void onLiveGeometryMessage(const QString& message);
    void ensureLiveGeometryHook(WebViewWidget* view);
    QRect liveCropForDip(const QRect& dip) const;

    // 冻结帧：重启增强会话那 200~300ms 把上一帧增强画面贴在屏幕上，
    // 用户看到的是"画面顿一下"，而不是"闪回网页原画"。
    void showLiveFreezeFrame(const QImage& frame);
    void hideLiveFreezeFrame();
    QLabel* liveFreeze = nullptr;
    QTimer* liveFreezeTimer = nullptr;
    QPixmap liveFreezePixmap;   // 原图留着，覆盖层尺寸变了要重新缩放
    static QString videoRectScript();
    static QString liveGeometryScript();

    QPushButton* navButtons[NavCount] = {};

    QLabel* pageTitle = nullptr;
    QLabel* pageDescription = nullptr;

    QLabel* typeStatus = nullptr;
    QLabel* loginStatus = nullptr;
    QLabel* playbackStatus = nullptr;

    ImageEnhancePage* imageEnhancePage = nullptr;
    VideoEnhancePage* videoEnhancePage = nullptr;
    RealtimeEnhancePage* realtimeEnhancePage = nullptr;
    HistoryPage* historyPage = nullptr;
    FavoritePage* favoritePage = nullptr;
    VideoCenterPage* videoCenterPage = nullptr;
    SettingsPage* settingsPage = nullptr;

    QVector<BrowserTab> browserTabs;
    int currentTabIndex = -1;

    // ---- 视频全屏 ----
    // 进入前的窗口几何和控件可见性，退出时原样恢复。
    bool videoFullscreen = false;
    QByteArray savedWindowGeometry;
    bool savedSidebarVisible = true;
    QWidget* sidebarWidget = nullptr;
    QWidget* toolbarWidget = nullptr;
    bool savedToolbarVisible = true;
};
