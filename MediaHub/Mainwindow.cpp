
#include <windows.h>

#include "Mainwindow.h"
#include "ThemeManager.h"
#include "Browser/WebViewWidget.h"
#include "Browser/TabBarStrip.h"
#include "Browser/BilibiliPlayurl.h"
#include "Browser/BilibiliLive.h"
#include "Pages/ImageEnhancePage.h"
#include "Pages/VideoEnhancePage.h"
#include "Pages/RealtimeEnhancePage.h"
#include "Pages/HistoryPage.h"
#include "Pages/FavoritePage.h"
#include "Pages/VideoCenterPage.h"
#include "Pages/SettingsPage.h"
#include "Pages/MpvPlayerWindow.h"
#include "Realtime/LiveEnhanceOverlay.h"
#include "Realtime/ViewportMap.h"
#include "Realtime/WindowCapture.h"
#include "Storage/AppSettings.h"
#include "Storage/FavoriteStore.h"
#include "Storage/HistoryStore.h"
#include "Storage/PlaylistStore.h"
#include "Storage/ShortcutRegistry.h"
#include "detector/MediaInfo.h"
#include <QApplication>
#include <QWidget>
#include <QFrame>
#include <QLabel>
#include <QIcon>
#include <QSize>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QPushButton>
#include <QLineEdit>
#include <QStackedWidget>
#include <QSplitter>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QStatusBar>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QTimer>
#include <QFontMetrics>
#include <QMenu>
#include <QActionGroup>
#include <QPointer>
#include <QMimeData>
#include <QMessageBox>
#include <QUrl>
#include <QKeyEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QJsonObject>
#include <QJsonValue>
#include <QStringList>
#include <QScreen>
#include <QWindow>
#include <QGuiApplication>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    resize(1280, 800);

    // 主题从设置里读：上次选的是浅色，这次启动就不该闪一下深色。
    darkTheme = AppSettings::instance().darkTheme();
    liveDisplayMode = AppSettings::instance().liveDisplayMode();

    // 最小尺寸不能太大，否则小屏笔记本上反而"缩不动"。
    // 只要能放下侧边栏 + 地址栏即可。
    setMinimumSize(720, 480);
    // 让窗口可以自由拖边框缩放，也可以最大化；
    // 全屏由 F11 / 网页全屏单独接管（见 setVideoFullscreen）。
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setWindowTitle("MediaHub");

    // 装应用级事件过滤器，让 F11 / Ctrl+T / Ctrl+W / Esc
    // 在焦点落进 WebView2（原生子窗口）时也能生效。
    qApp->installEventFilter(this);

    // 主窗口自己接收拖放，把图片交给 AI 增强页。
    setAcceptDrops(true);

    setupUI();
    setupConnections();

    qApp->setStyleSheet(
        ThemeManager::getStyleSheet(darkTheme)
    );

    // 样式应用之后再刷一次：两颗开关按钮的宽度是按字体量的，QSS 的 padding
    // 和字号都要等样式落地才算得准，早算出来的宽度会把「画面增强（已开）」截成省略号。
    refreshLiveEnhanceButtons();

    // 原生标题栏跟着主题走，不然深色界面顶上会是一条白条。
    ThemeManager::applyDarkTitleBar(this, darkTheme);

    // 启动时把当前主题同步给 WebView2 原生子窗口。
    for (const BrowserTab& tab : browserTabs)
    {
        if (tab.view)
        {
            tab.view->setDarkTheme(darkTheme);
        }
    }

    if (tabBar)
    {
        tabBar->setDarkTheme(darkTheme);
    }
}

void MainWindow::setupUI()
{
    QWidget* central = new QWidget(this);
    setCentralWidget(central);

    auto* mainLayout = new QHBoxLayout(central);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // 左侧导航栏
    QFrame* sidebar = new QFrame;
    sidebar->setObjectName("Sidebar");
    sidebar->setFixedWidth(210);

    // 视频全屏时需要整体隐藏左栏
    sidebarWidget = sidebar;

    auto* sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(15, 22, 15, 15);
    sideLayout->setSpacing(8);

    // 品牌区：应用图标 + 标题
    auto* brandRow = new QHBoxLayout;
    brandRow->setContentsMargins(0, 0, 0, 0);
    brandRow->setSpacing(10);

    QLabel* brandIcon = new QLabel;
    brandIcon->setObjectName("BrandIcon");
    brandIcon->setFixedSize(40, 40);
    brandIcon->setScaledContents(false);
    {
        QPixmap brand = QIcon(QStringLiteral(":/icons/mediahub.png")).pixmap(QSize(40, 40));
        brandIcon->setPixmap(brand);
    }
    brandRow->addWidget(brandIcon, 0, Qt::AlignVCenter);

    auto* brandText = new QVBoxLayout;
    brandText->setContentsMargins(0, 0, 0, 0);
    brandText->setSpacing(2);

    QLabel* logo = new QLabel("MediaHub");
    logo->setObjectName("Logo");
    brandText->addWidget(logo);

    QLabel* subtitle = new QLabel("VIDEO & LIVE CENTER");
    subtitle->setObjectName("Muted");
    brandText->addWidget(subtitle);

    brandRow->addLayout(brandText, 1);
    sideLayout->addLayout(brandRow);

    sideLayout->addSpacing(25);

    // 顺序必须与 MainWindow::NavIndex 一致
    const QString names[NavCount] = {
        "⌂  首页",
        "✦  AI 图片",
        "🎬  AI 视频",
        "◈  AI 超分预览",
        "◉  直播",
        "▶  视频",
        "★  收藏",
        "◷  历史记录",
        "⚙  设置"
    };

    for (int i = 0; i < NavCount; ++i)
    {
        navButtons[i] = new QPushButton(names[i]);
        navButtons[i]->setCheckable(true);
        navButtons[i]->setMinimumHeight(43);
        sideLayout->addWidget(navButtons[i]);
    }

    navButtons[NavHome]->setChecked(true);

    sideLayout->addStretch();

    QLabel* version = new QLabel("MediaHub  v1.0.0");
    version->setObjectName("Muted");
    sideLayout->addWidget(version);

    mainLayout->addWidget(sidebar);

    // 右侧主体
    QWidget* rightPanel = new QWidget;
    auto* rightLayout = new QVBoxLayout(rightPanel);

    rightLayout->setContentsMargins(22, 18, 22, 12);
    rightLayout->setSpacing(15);

    // 顶部浏览器工具栏
    auto* toolbar = new QHBoxLayout;
    toolbar->setSpacing(8);

    backButton = new QPushButton("←");
    forwardButton = new QPushButton("→");
    refreshButton = new QPushButton("↻");

    backButton->setFixedWidth(42);
    forwardButton->setFixedWidth(42);
    refreshButton->setFixedWidth(42);

    addressBar = new QLineEdit;
    addressBar->setPlaceholderText(
        "输入网站网址，例如 https://www.bilibili.com"
    );
    addressBar->setClearButtonEnabled(true);

    goButton = new QPushButton("访问");
    goButton->setObjectName("PrimaryButton");
    goButton->setFixedWidth(70);

    loginButton = new QPushButton("登录");
    themeButton = new QPushButton("☀ / ☾");

    // 把当前网页里正在播的视频交给内嵌 libmpv（高画质通道）。
    mpvButton = new QPushButton("⛶ 高画质");
    mpvButton->setToolTip(
        QStringLiteral("用内置的 libmpv 播放当前网页里的视频：硬件解码 + libplacebo 渲染\n"
                       "+ Anime4K shader，画质和延迟都优于网页 canvas 逐帧增强。\n"
                       "网页用 blob: 流（MSE）时不支持。"));
    // 开关型：开着是绿底白字并带「（已开）」，和播放器里那颗「画面增强（已开）」一致。
    mpvButton->setObjectName("SwitchButton");
    mpvButton->setCheckable(true);

    // 抓不到直链的站点（YouTube/抖音/DRM 站）走这条路：
    // 抓窗口画面 → Anime4K shader 增强 → 盖回原位。
    liveEnhanceButton = new QPushButton("✦ 画面增强");
    liveEnhanceButton->setToolTip(
        QStringLiteral("着色器增强（Anime4K + libplacebo），最省性能、能实时：\n"
                       "抓播放窗口的画面增强后盖回去，声音仍由网页播放，鼠标事件穿透。\n"
                       "右键这个按钮可以切「原位 / 放大 1.5 倍 / 铺满网页区域」。\n\n"
                       "想要模型级的真超分（更慢）：先看「AI 超分预览」页的效果，"
                       "满意就导出后用「AI 视频」离线处理。"));
    liveEnhanceButton->setObjectName("SwitchButton");
    liveEnhanceButton->setCheckable(true);
    liveEnhanceButton->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(liveEnhanceButton, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& pos)
            {
                showLiveDisplayMenu(liveEnhanceButton->mapToGlobal(pos));
            });

    toolbar->addWidget(backButton);
    toolbar->addWidget(forwardButton);
    toolbar->addWidget(refreshButton);
    toolbar->addWidget(addressBar, 1);
    toolbar->addWidget(goButton);
    toolbar->addWidget(mpvButton);
    toolbar->addWidget(liveEnhanceButton);
    toolbar->addWidget(loginButton);
    toolbar->addWidget(themeButton);

    // 地址栏那一整行包成一个 widget，视频全屏时整体隐藏
    auto* toolbarHost = new QWidget;
    toolbarHost->setObjectName("Toolbar");
    toolbarHost->setLayout(toolbar);
    toolbarWidget = toolbarHost;

    rightLayout->addWidget(toolbarHost);

    // 两颗开关按钮先按"关"刷一遍：让它们等宽，不出现一颗宽一颗窄。
    refreshLiveEnhanceButtons();

    // 页面标题
    pageTitle = new QLabel("首页");
    pageTitle->setObjectName("PageTitle");

    pageDescription = new QLabel(
        "使用 MediaHub 浏览你喜欢的网站、视频和直播。"
    );
    pageDescription->setObjectName("Muted");

    rightLayout->addWidget(pageTitle);
    rightLayout->addWidget(pageDescription);

    // 页面容器
    pages = new QStackedWidget;

    // ---- 第 0 页：首页（多标签 WebView2 浏览器）----
    homePage = new QWidget;
    homeLayout = new QVBoxLayout(homePage);
    homeLayout->setContentsMargins(0, 0, 0, 0);
    homeLayout->setSpacing(8);

    // 顶部标签栏
    tabBar = new TabBarStrip;
    homeLayout->addWidget(tabBar, 0);

    // 浏览器内容区：每个标签一个 WebViewWidget。
    //
    // 用 QSplitter 包一层，这样播放区域和下方的留白之间可以拖动。
    // （用户要求：视频区域要能拖动调整大小）
    browserSplitter = new QSplitter(Qt::Vertical, homePage);
    browserSplitter->setObjectName("BrowserSplitter");
    browserSplitter->setChildrenCollapsible(false);
    // 手柄要有足够高度才方便拖动，太细很难点中
    browserSplitter->setHandleWidth(10);
    browserSplitter->setOpaqueResize(false);

    tabStack = new QStackedWidget;
    tabStack->setMinimumHeight(200);
    browserSplitter->addWidget(tabStack);

    // 下半部分：可以先留空，后续用来承载播放列表/字幕/
    // 实时增强控制面板等；拖动分隔条即可改变网页区域的可见高度。
    browserLowerPanel = new QWidget;
    browserLowerPanel->setObjectName("BrowserLowerPanel");
    // QSplitter 判断子控件能否收起，看的是 minimumSizeHint()；
    // 里面的布局会撑出一个最小高度，所以显式设 0 并忽略垂直策略。
    browserLowerPanel->setMinimumHeight(0);
    browserLowerPanel->setSizePolicy(
        QSizePolicy::Preferred, QSizePolicy::Ignored);

    auto* lowerLayout = new QVBoxLayout(browserLowerPanel);
    lowerLayout->setContentsMargins(14, 10, 14, 10);
    lowerLayout->setSpacing(6);

    auto* lowerTitle = new QLabel("使用说明");
    lowerTitle->setObjectName("Muted");
    lowerTitle->setStyleSheet(QStringLiteral("font-weight: bold;"));

    auto* lowerButtons = new QHBoxLayout;
    lowerButtons->setSpacing(8);

    auto* usageLive = new QPushButton("✦ 画面增强");
    usageLive->setObjectName("GhostButton");
    usageLive->setCheckable(true);
    usageLive->setToolTip(QStringLiteral("抓网页播放窗口的画面，用 Anime4K 增强后盖回去。\n"
                                         "适合 YouTube / 抖音 / 爱奇艺这类拿不到直链的站。"));
    lowerLiveButton = usageLive;
    lowerButtons->addWidget(usageLive);

    auto* usageMpv = new QPushButton("⛶ 高画质");
    usageMpv->setObjectName("GhostButton");
    usageMpv->setToolTip(QStringLiteral("把当前网页视频交给内嵌 mpv：硬件解码 + Anime4K，\n"
                                        "B 站视频和直播都能用。"));
    lowerButtons->addWidget(usageMpv);

    auto* usageSettings = new QPushButton("设置");
    usageSettings->setObjectName("GhostButton");
    lowerButtons->addWidget(usageSettings);

    auto* lowerHeader = new QHBoxLayout;
    lowerHeader->addWidget(lowerTitle);
    lowerHeader->addStretch();
    lowerHeader->addLayout(lowerButtons);
    lowerLayout->addLayout(lowerHeader);

    // 四条最常用的说明：按"网页里怎么播 → 拿不到直链怎么办 → 能拿直链怎么办 → 想要真超分"排。
    // 全部塞进一个容器：窗口矮的时候整块藏掉，只留上面那排按钮，
    // 不能让它把网页区挤成一条缝（1024x576 这类小窗口实测文字换行能吃掉 200px）。
    lowerTipsBox = new QWidget(browserLowerPanel);
    auto* tipsLayout = new QVBoxLayout(lowerTipsBox);
    tipsLayout->setContentsMargins(0, 0, 0, 0);
    tipsLayout->setSpacing(6);

    const QStringList tips{
        QStringLiteral("① 播网页视频：直接点网页里的播放器；F11 或双击画面进全屏，Esc 退出。"),
        QStringLiteral("② 拿不到直链（YouTube / 抖音 / 爱奇艺等）：点「✦ 画面增强」抓窗口增强；"
                       "右键这个按钮可切「原位 1:1 / 放大 1.5 倍 / 铺满网页区域」。"),
        QStringLiteral("③ 能给直链（B 站视频、B 站直播等）：点「⛶ 高画质」交给 mpv 播，"
                       "硬解 + Anime4K；直播的进度条会锁成 LIVE（直播流不能拖）。"),
        QStringLiteral("④ 想要模型级的真超分：先去「AI 超分预览」看效果，满意就导出后用「AI 视频」离线处理。")
    };

    for (const QString& tip : tips)
    {
        auto* label = new QLabel(tip);
        label->setObjectName("Muted");
        label->setWordWrap(true);
        tipsLayout->addWidget(label);
    }

    lowerLayout->addWidget(lowerTipsBox);

    lowerLayout->addStretch();

    connect(usageLive, &QPushButton::clicked, this, [this]() { toggleLiveEnhance(); });
    connect(usageMpv, &QPushButton::clicked, this, [this]() { openMpvForCurrentVideo(); });
    connect(usageSettings, &QPushButton::clicked, this, [this]() { switchPage(NavSettings); });

    browserSplitter->addWidget(browserLowerPanel);

    // 初始状态：网页区域占多数，下方面板留一条可见的高度，
    // 这样用户一眼能看出"这里可以拖动"。
    // 用户可以往上拖把面板拉大，也可以往下拖把它完全收起。
    browserSplitter->setStretchFactor(0, 1);
    browserSplitter->setStretchFactor(1, 0);
    browserSplitter->setSizes({ 900, 150 });

    // 窗口一建好就按真实高度定一次（150 只是给"看得见分隔条"的初值，
    // 576 高的小窗口里它会把网页区挤成一条缝）。
    QTimer::singleShot(0, this, [this]() { updateLowerPanelLayout(true); });

    // WebView2 是原生子窗口，Qt 布局改变尺寸时它不会自动跟随。
    // 拖动分隔条的过程中和结束后都必须让它重新铺满，否则网页会
    // 保持旧尺寸被裁掉一块（表现为底部露出一截空白）。
    connect(browserSplitter, &QSplitter::splitterMoved, this,
            [this](int /*pos*/, int /*index*/)
            {
                // 用户手动拖：只按新的高度决定说明要不要藏，别反过来改他拖出来的尺寸。
                updateLowerPanelLayout(false);

                if (WebViewWidget* view = currentBrowser())
                {
                    view->updateBounds();
                }

                // 松手后的布局还要再走一轮，补一次确保尺寸已经稳定。
                QPointer<WebViewWidget> guard(currentBrowser());
                QTimer::singleShot(0, this, [guard]()
                {
                    if (guard)
                    {
                        guard->updateBounds();
                    }
                });
            });

    homeLayout->addWidget(browserSplitter, 1);

    pages->addWidget(homePage);

    // ---- 第 1 页：AI 图片增强 ----
    imageEnhancePage = new ImageEnhancePage;
    pages->addWidget(imageEnhancePage);

    // ---- 第 2 页：AI 视频增强（离线）----
    videoEnhancePage = new VideoEnhancePage;
    pages->addWidget(videoEnhancePage);

    // ---- 第 3 页：AI 超分预览（实验，只看效果，不覆盖播放画面）----
    realtimeEnhancePage = new RealtimeEnhancePage;
    realtimeEnhancePage->setViewProvider([this]() { return currentBrowser(); });
    pages->addWidget(realtimeEnhancePage);

    // ---- 第 4 页：直播（平台入口；完整直播中心还没做）----
    {
        QFrame* content = new QFrame;
        content->setObjectName("ContentPanel");

        auto* layout = new QVBoxLayout(content);
        layout->setContentsMargins(25, 25, 25, 25);
        layout->setSpacing(12);

        QLabel* title = new QLabel(QStringLiteral("直播"));
        title->setObjectName("PageTitle");

        QLabel* description = new QLabel(QStringLiteral(
            "点下面的平台直接在「首页」打开直播间；直播画面拿到直链时可以用"
            "「⛶ 高画质」交给 mpv，拿不到时用「✦ 画面增强」抓窗口增强。\n"
            "关注列表、开播提醒、弹幕和录制这些「直播中心」功能还没做，"
            "这页只放常用入口。"));
        description->setObjectName("Muted");
        description->setWordWrap(true);

        layout->addWidget(title);
        layout->addWidget(description);
        layout->addSpacing(8);

        struct LiveEntry
        {
            const char* name;
            const char* url;
            const char* note;
        };

        const LiveEntry entries[] = {
            { "B 站直播", "https://live.bilibili.com/", "已适配：能解析 http-flv 直链交给 mpv" },
            { "抖音直播", "https://live.douyin.com/", "只能窗口捕获增强；登录网页版才有推荐流" },
            { "斗鱼", "https://www.douyu.com/directory/all", "只能窗口捕获增强" },
            { "虎牙", "https://www.huya.com/l", "只能窗口捕获增强" },
            { "YouTube 直播", "https://www.youtube.com/live", "只能窗口捕获增强（需能访问）" }
        };

        for (const LiveEntry& entry : entries)
        {
            auto* row = new QHBoxLayout;

            auto* open = new QPushButton(QString::fromUtf8(entry.name));
            open->setObjectName("GhostButton");
            open->setFixedWidth(140);

            auto* note = new QLabel(QString::fromUtf8(entry.note));
            note->setObjectName("Muted");
            note->setWordWrap(true);

            const QString url = QString::fromUtf8(entry.url);
            connect(open, &QPushButton::clicked, this, [this, url]()
            {
                openUrlForTest(url);
                statusBar()->showMessage(
                    QStringLiteral("已在首页打开：%1").arg(url), 5000);
            });

            row->addWidget(open);
            row->addWidget(note, 1);
            layout->addLayout(row);
        }

        layout->addStretch();

        pages->addWidget(content);
    }

    // ---- 第 5 页：视频中心（播放记录）----
    videoCenterPage = new VideoCenterPage;
    pages->addWidget(videoCenterPage);

    // ---- 第 6 页：我的收藏 ----
    favoritePage = new FavoritePage;
    pages->addWidget(favoritePage);

    // ---- 第 7 页：历史记录 ----
    historyPage = new HistoryPage;
    pages->addWidget(historyPage);

    // ---- 第 8 页：设置 ----
    settingsPage = new SettingsPage;
    settingsPage->onLiveDisplayModeChanged = [this](int mode)
    {
        setLiveDisplayMode(mode, true);
    };
    settingsPage->onLiveSubtitleStyleChanged = [this]()
    {
        if (mpvWindow)
        {
            mpvWindow->restartLiveSubtitleIfRunning();
        }
    };
    pages->addWidget(settingsPage);

    rightLayout->addWidget(pages, 1);

    mainLayout->addWidget(rightPanel, 1);

    // 底部状态栏
    typeStatus = new QLabel("网页类型：待识别");
    loginStatus = new QLabel("登录状态：由网站管理（未检测）");
    playbackStatus = new QLabel("播放状态：空闲");

    statusBar()->addWidget(typeStatus);
    statusBar()->addPermanentWidget(loginStatus);
    statusBar()->addPermanentWidget(playbackStatus);
}

void MainWindow::setupConnections()
{
    // 左侧导航
    for (int i = 0; i < NavCount; ++i)
    {
        connect(navButtons[i], &QPushButton::clicked,
            this, [this, i]()
            {
                switchPage(i);
            });
    }

    // 主题切换
    connect(themeButton, &QPushButton::clicked,
        this, [this]()
        {
            toggleTheme();
        });

    // 网址导航
    connect(goButton, &QPushButton::clicked,
        this, [this]()
        {
            navigateToUrl();
        });

    connect(addressBar, &QLineEdit::returnPressed,
        this, [this]()
        {
            navigateToUrl();
        });

    // 浏览器前进、后退、刷新
    connect(backButton, &QPushButton::clicked,
        this, [this]()
        {
            if (WebViewWidget* view = currentBrowser())
            {
                view->goBack();
            }
        });

    connect(forwardButton, &QPushButton::clicked,
        this, [this]()
        {
            if (WebViewWidget* view = currentBrowser())
            {
                view->goForward();
            }
        });

    connect(refreshButton, &QPushButton::clicked,
        this, [this]()
        {
            if (WebViewWidget* view = currentBrowser())
            {
                view->reload();
            }
        });

    // 网站登录：让用户在网站自身页面登录
    connect(loginButton, &QPushButton::clicked,
        this, [this]()
        {
            statusBar()->showMessage(
                "请在当前网站的登录页面使用自己的账号登录。", 5000
            );
            addressBar->setFocus();
        });

    connect(mpvButton, &QPushButton::clicked,
        this, [this]()
        {
            openMpvForCurrentVideo();
        });

    connect(liveEnhanceButton, &QPushButton::clicked,
        this, [this]()
        {
            toggleLiveEnhance();
        });

    // 「⛶ 高画质」「✦ 画面增强」是开关型按钮，但真实状态可能被外部动
    // 偷偷改掉：用户直接点高画质窗体的 X、增强自己因为页面切走而退出。
    // 每 400ms 对一次真实状态，只在真的不一致时才重刷，不闪。
    auto* toggleSync = new QTimer(this);
    toggleSync->setInterval(400);
    connect(toggleSync, &QTimer::timeout, this, [this]()
    {
        const bool liveOn = (liveOverlay != nullptr);
        const bool mpvOn = (mpvWindow != nullptr && mpvWindow->isVisible());
        const bool stale = (liveEnhanceButton && liveEnhanceButton->isChecked() != liveOn)
                        || (mpvButton && mpvButton->isChecked() != mpvOn);
        if (stale)
        {
            refreshLiveEnhanceButtons();
        }
    });
    toggleSync->start();

    // 标签栏回调
    tabBar->setCurrentIndexChangedCallback(
        [this](int index)
        {
            activateTab(index);
        });

    tabBar->setCloseRequestedCallback(
        [this](int index)
        {
            closeTab(index);
        });

    tabBar->setNewTabRequestedCallback(
        [this]()
        {
            createTab();
        });

    // 历史记录 / 收藏 / 视频中心里双击或点「打开」：
    // 切回首页并在当前标签里加载那个地址。
    const auto openUrlFromPage = [this](const QString& url)
    {
        if (url.trimmed().isEmpty())
        {
            return;
        }

        switchPage(NavHome);

        if (WebViewWidget* view = currentBrowser())
        {
            view->navigate(QUrl(url).toString(QUrl::FullyEncoded));
        }
    };

    if (historyPage)
        historyPage->onOpenUrl = openUrlFromPage;

    if (favoritePage)
        favoritePage->onOpenUrl = openUrlFromPage;

    if (videoCenterPage)
        videoCenterPage->onOpenUrl = openUrlFromPage;

    // 设置页：主题切换立刻作用到整个界面（包括网页底色）。
    if (settingsPage)
    {
        settingsPage->onThemeChanged = [this](bool dark)
        {
            if (darkTheme == dark)
            {
                return;
            }

            // 设置页自己已经把卡片重绘成新主题了，这里只做全局切换，
            // 不再回写设置（避免和 toggleTheme 里的 setDarkTheme 打架）。
            darkTheme = !darkTheme;
            applyTheme();
        };
    }

    // 创建第一个标签页
    createTab("https://www.bing.com/");

}

void MainWindow::showNavPage(int index)
{
    switchPage(index);
}

void MainWindow::switchPage(int index)
{
    if (index < 0 || index >= NavCount)
        return;

    // 换页时覆盖层必须撤掉：它盖在网页视频原位，换页后位置就没意义了。
    if (index != NavHome)
    {
        stopLiveEnhance();
    }

    // 离开实时增强页时保留增强运行：
    // 用户要切回首页看网页里的视频，实时增强结果会叠加显示在 video 上方。
    // 只有切到其他非首页页面（设置/收藏等）才停掉，避免在后台空耗。
    if (realtimeEnhancePage && index != NavRealtimeEnhance && index != NavHome
        && realtimeEnhancePage->isRunning())
    {
        realtimeEnhancePage->stopEnhancement();
    }

    pages->setCurrentIndex(index);

    // AI 增强页有自己的标题，这里只切换说明区
    const bool isEnhancePage = (index == NavImageEnhance
        || index == NavVideoEnhance
        || index == NavRealtimeEnhance);

    // 工具条上的浏览器控件只在首页有意义
    const bool isHomePage = (index == NavHome);

    backButton->setVisible(isHomePage);
    forwardButton->setVisible(isHomePage);
    refreshButton->setVisible(isHomePage);
    addressBar->setVisible(isHomePage);
    goButton->setVisible(isHomePage);
    loginButton->setVisible(isHomePage);
    themeButton->setVisible(isHomePage);
    mpvButton->setVisible(isHomePage);
    if (liveEnhanceButton)
    {
        liveEnhanceButton->setVisible(isHomePage);
    }

    const QString titles[NavCount] = {
        "首页",
        "AI 图片增强",
        "AI 视频增强",
        "AI 超分预览（实验）",
        "直播",
        "视频中心",
        "我的收藏",
        "历史记录",
        "设置"
    };

    const QString descriptions[NavCount] = {
        "使用 MediaHub 浏览你喜欢的网站、视频和直播。",
        "用 Real-ESRGAN 把图片放大 4 倍，成品保存在原图所在文件夹。",
        "把本地视频逐帧放大，成品保存在原视频所在文件夹。",
        "只做模型效果预览：抓网页画面跑 ONNX 超分，结果留在预览框里，不改播放画面。",
        "常用直播平台入口（完整直播中心未实现）。",
        "发现和管理视频内容。",
        "查看已收藏的网站、直播间和视频。",
        "查看你的浏览历史。",
        "自定义 MediaHub 的外观与行为。"
    };

    pageTitle->setText(titles[index]);
    pageDescription->setText(descriptions[index]);

    // 新页面（历史记录/收藏/视频中心）自带标题和说明，避免外层重复。
    const bool selfTitled =
        index == NavVideoEnhance
        || index == NavRealtimeEnhance
        || index == NavLive
        || index == NavHistory
        || index == NavFavorite
        || index == NavVideo
        || index == NavSettings;

    pageTitle->setVisible(!selfTitled);
    pageDescription->setVisible(!isEnhancePage && !selfTitled);

    for (int i = 0; i < NavCount; ++i)
        navButtons[i]->setChecked(i == index);
}

void MainWindow::navigateToUrl()
{
    QString input = addressBar->text().trimmed();

    if (input.isEmpty())
        return;

    // 用户把本地文件拖进地址栏，或者输入了 file:///D:/x.html 这种形式。
    if (input.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)
        || QFileInfo(input).isAbsolute())
    {
        const QString path = QUrl(input).isLocalFile()
            ? QUrl(input).toLocalFile()
            : input;

        QUrl local = QUrl::fromLocalFile(path);
        if (!local.isValid() || !QFileInfo::exists(local.toLocalFile()))
        {
            QMessageBox::warning(
                this,
                "文件不存在",
                QString("找不到这个文件：\n%1").arg(path)
            );
            return;
        }

        switchPage(NavHome);
        if (WebViewWidget* view = currentBrowser())
            view->navigate(local.toString(QUrl::FullyEncoded));
        return;
    }

    if (!input.contains("://"))
        input.prepend("https://");

    QUrl url(input);

    // about:blank / data: / chrome: 这类没有 host 的合法地址要放行，
    // 只有真正的空 host（例如 "https://"）才算错误。
    const bool isSpecial =
        url.scheme().compare(QStringLiteral("about"), Qt::CaseInsensitive) == 0
        || url.scheme().compare(QStringLiteral("data"), Qt::CaseInsensitive) == 0;

    if (!url.isValid() || (url.host().isEmpty() && !isSpecial))
    {
        QMessageBox::warning(
            this,
            "网址错误",
            "请输入有效的网址。"
        );
        return;
    }

    switchPage(NavHome);

    if (WebViewWidget* view = currentBrowser())
    {
        view->navigate(url.toString(QUrl::FullyEncoded));
    }
}

void MainWindow::toggleTheme()
{
    darkTheme = !darkTheme;
    AppSettings::instance().setDarkTheme(darkTheme);
    applyTheme();
}

// 真正把当前 darkTheme 应用到所有控件。
// 设置页里切换主题时也走这里（它自己先把卡片画好，这里统一收尾）。
void MainWindow::applyTheme()
{
    qApp->setStyleSheet(
        ThemeManager::getStyleSheet(darkTheme)
    );

    // 原生标题栏跟着主题走，不然深色界面顶上会是一条白条。
    ThemeManager::applyDarkTitleBar(this, darkTheme);

    if (imageEnhancePage)
        imageEnhancePage->setDarkTheme(darkTheme);

    if (videoEnhancePage)
        videoEnhancePage->setDarkTheme(darkTheme);

    if (realtimeEnhancePage)
        realtimeEnhancePage->setDarkTheme(darkTheme);

    if (historyPage)
        historyPage->setDarkTheme(darkTheme);

    if (favoritePage)
        favoritePage->setDarkTheme(darkTheme);

    if (videoCenterPage)
        videoCenterPage->setDarkTheme(darkTheme);

    if (settingsPage)
        settingsPage->setDarkTheme(darkTheme);

    if (mpvWindow)
        mpvWindow->setDarkTheme(darkTheme);

    // WebView2 是原生子窗口，不跟随 QSS，必须单独同步背景色。
    for (const BrowserTab& tab : browserTabs)
    {
        if (tab.view)
        {
            tab.view->setDarkTheme(darkTheme);
        }
    }

    if (tabBar)
    {
        tabBar->setDarkTheme(darkTheme);
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (!event->mimeData()->hasUrls())
        return;

    QStringList images;
    QStringList ignored;

    QStringList paths;

    for (const QUrl& url : event->mimeData()->urls())
    {
        if (url.isLocalFile())
            paths << url.toLocalFile();
    }

    ImageEnhancePage::classifyPaths(paths, images, ignored);

    if (images.isEmpty())
        return;

    // 拖图片进主窗口时自动切到 AI 增强页。
    if (pages && pages->currentIndex() != NavImageEnhance)
        switchPage(NavImageEnhance);

    event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    QStringList paths;

    for (const QUrl& url : event->mimeData()->urls())
    {
        if (url.isLocalFile())
            paths << url.toLocalFile();
    }

    if (paths.isEmpty())
        return;

    event->acceptProposedAction();

    // 拖进来的是视频就送去 AI 视频增强，图片则走图片增强。
    QStringList videos;

    for (const QString& path : paths)
    {
        if (videoEnhancePage && VideoEnhancePage::isSupportedVideoFile(path))
            videos << path;
    }

    if (!videos.isEmpty())
    {
        switchPage(NavVideoEnhance);

        if (videoEnhancePage)
            videoEnhancePage->addVideo(videos.first());

        return;
    }

    switchPage(NavImageEnhance);

    if (imageEnhancePage)
        imageEnhancePage->addFiles(paths);
}

// --------------------------------------------------------------
// 多标签
// --------------------------------------------------------------

WebViewWidget* MainWindow::currentBrowser() const
{
    if (currentTabIndex >= 0 && currentTabIndex < browserTabs.size())
    {
        return browserTabs[currentTabIndex].view;
    }

    return nullptr;
}

int MainWindow::indexOfBrowser(const WebViewWidget* view) const
{
    for (int i = 0; i < browserTabs.size(); ++i)
    {
        if (browserTabs[i].view == view)
        {
            return i;
        }
    }

    return -1;
}

// 给某个标签的 WebViewWidget 绑定回调。
//
// 关键点：回调里必须重新按指针查一次索引，而不能捕获创建时的 index。
// 因为标签可以关闭、顺序会变，捕获的旧索引会指向错误的标签。
void MainWindow::wireTabCallbacks(WebViewWidget* view, int /*index*/)
{
    if (!view)
    {
        return;
    }

    // 地址变化：只有当前标签能改写地址栏
    view->setUrlChangedCallback(
        [this, view](const QString& url)
        {
            const int tabIndex = indexOfBrowser(view);
            if (tabIndex < 0)
            {
                return;
            }

            browserTabs[tabIndex].url = url;

            // 记录浏览历史：recordVisit 内部会忽略非 http(s) 地址，
            // 标题先用地址占位，等页面标题回调到了再补上。
            HistoryStore::instance().recordVisit(
                url,
                browserTabs[tabIndex].title.isEmpty()
                    ? url
                    : browserTabs[tabIndex].title);

            if (tabIndex != currentTabIndex)
            {
                return;
            }

            // 避免用户正在输入时被导航事件覆盖
            if (!addressBar->hasFocus())
            {
                // 新建的空白标签不把 about:blank 显示到地址栏，
                // 让用户可以直接输入新地址。
                addressBar->setText(
                    url == QStringLiteral("about:blank") ? QString() : url);
            }
        });

    view->setContainsFullScreenElementCallback(
        [this, view](bool contains)
        {
            // 网页里的视频进入全屏时，把整个窗口切成全屏；
            // 退出时恢复。只有当前标签的全屏事件才影响窗口。
            if (indexOfBrowser(view) != currentTabIndex)
            {
                return;
            }

            setVideoFullscreen(contains);
        });

    // 页面标题变化：更新对应标签的文字
    view->setTitleChangedCallback(
        [this, view](const QString& title)
        {
            const int tabIndex = indexOfBrowser(view);
            if (tabIndex < 0)
            {
                return;
            }

            updateTabTitle(
                tabIndex,
                title.trimmed().isEmpty()
                    ? QStringLiteral("新标签页")
                    : title.trimmed());

            // 标题拿到后再同步给历史记录（先在地址回调里占位过）。
            HistoryStore::instance().updateTitle(
                browserTabs[tabIndex].url, title);
        });

    // 网页请求新窗口（target=_blank / 中键 / Ctrl+点击 / window.open）：
    // 像浏览器一样在当前标签右边新建一个标签页并加载它。
    view->setNewWindowRequestedCallback(
        [this, view](const QString& url)
        {
            // 空地址（例如纯 window.open() 后由脚本写入内容）退化为空白标签。
            const QString target = url.trimmed();

            int insertAt = indexOfBrowser(view);
            if (insertAt < 0)
            {
                insertAt = browserTabs.size();
            }
            else
            {
                insertAt += 1;   // 紧挨着来源标签右边
            }

            createTab(target, insertAt);
        });

    // 状态消息
    view->setStatusCallback(
        [this, view](const QString& message)
        {
            if (indexOfBrowser(view) == currentTabIndex)
            {
                statusBar()->showMessage(message, 5000);
            }
        });

    // 媒体识别结果：只处理当前标签
    view->setMediaInfoCallback(
        [this, view](const MediaInfo& info)
        {
            if (indexOfBrowser(view) != currentTabIndex)
            {
                return;
            }

            if (typeStatus)
            {
                typeStatus->setText(
                    QStringLiteral("网页类型：") + info.typeText());
            }

            QString playbackText =
                QStringLiteral("播放状态：") + info.playbackText();

            if (info.hasVideo)
            {
                playbackText += QStringLiteral(" | 视频数量：");
                playbackText += QString::number(info.videoCount);

                if (info.videoWidth > 0 && info.videoHeight > 0)
                {
                    playbackText += QStringLiteral(" | 分辨率：");
                    playbackText += QString::number(info.videoWidth);
                    playbackText += QStringLiteral("×");
                    playbackText += QString::number(info.videoHeight);
                }
            }

            if (playbackStatus)
            {
                playbackStatus->setText(playbackText);

                QString tooltip = info.status;

                if (!info.reason.isEmpty())
                {
                    if (!tooltip.isEmpty())
                    {
                        tooltip += "\n";
                    }

                    tooltip += info.reason;
                }

                playbackStatus->setToolTip(tooltip);
            }
        });
}

WebViewWidget* MainWindow::createTab(const QString& url, int insertIndex)
{
    if (!tabStack)
    {
        return nullptr;
    }

    auto* view = new WebViewWidget;
    view->setDarkTheme(darkTheme);

    BrowserTab tab;
    tab.view = view;
    tab.url = url;
    tab.title = QStringLiteral("新标签页");

    int targetIndex = insertIndex;
    if (targetIndex < 0 || targetIndex > browserTabs.size())
    {
        targetIndex = browserTabs.size();
    }

    browserTabs.insert(targetIndex, tab);
    tabStack->insertWidget(targetIndex, view);

    // 插入后所有标签的索引都变了，回调是按指针查索引的，不需要重绑。
    wireTabCallbacks(view, targetIndex);

    // 先把标签栏同步成新的标签数量，再切换过去。
    refreshTabBar();
    activateTab(targetIndex);

    if (!url.isEmpty())
    {
        view->navigate(url);
    }

    return view;
}

void MainWindow::activateTab(int index)
{
    if (index < 0 || index >= browserTabs.size())
    {
        return;
    }

    // 覆盖层是挂在某个标签的 WebView 上的，切标签就撤掉。
    stopLiveEnhance();

    currentTabIndex = index;
    tabStack->setCurrentIndex(index);

    if (tabBar)
    {
        tabBar->setCurrentIndex(index);
    }

    WebViewWidget* view = browserTabs[index].view;

    if (view)
    {
        view->setDarkTheme(darkTheme);
        view->setFocus();

        if (!addressBar->hasFocus())
        {
            const QString tabUrl = browserTabs[index].url;
            addressBar->setText(
                tabUrl == QStringLiteral("about:blank") ? QString() : tabUrl);
        }
    }

    // 注意：这里不强制 switchPage(NavHome)。
    // 否则用户在 AI 增强页关闭/切换标签时会被弹回首页。
    // 真正需要跳回首页的场景（地址栏导航）由 navigateToUrl 自己处理。
}

void MainWindow::closeTab(int index)
{
    if (index < 0 || index >= browserTabs.size())
    {
        return;
    }

    BrowserTab tab = browserTabs.takeAt(index);

    if (tab.view)
    {
        tab.view->setParent(nullptr);
        tabStack->removeWidget(tab.view);

        // WebView2 的 controller 在析构里 Close()。
        delete tab.view;
        tab.view = nullptr;
    }

    // 一个标签都不剩时，自动开一个新的，避免空白窗口
    if (browserTabs.isEmpty())
    {
        currentTabIndex = -1;
        createTab("https://www.bing.com/");
        return;
    }

    if (index < currentTabIndex)
    {
        --currentTabIndex;
    }
    else if (index == currentTabIndex)
    {
        currentTabIndex = qMin(index, browserTabs.size() - 1);
    }

    refreshTabBar();
    activateTab(currentTabIndex);
}

void MainWindow::refreshTabBar()
{
    if (!tabBar)
    {
        return;
    }

    QStringList titles;

    for (const BrowserTab& tab : browserTabs)
    {
        titles << tab.title;
    }

    tabBar->rebuild(titles, currentTabIndex);
}

void MainWindow::updateTabTitle(int index, const QString& title)
{
    if (index < 0 || index >= browserTabs.size())
    {
        return;
    }

    browserTabs[index].title = title;

    if (tabBar)
    {
        QStringList titles;

        for (const BrowserTab& tab : browserTabs)
        {
            titles << tab.title;
        }

        tabBar->updateTitles(titles);
    }
}

MainWindow::~MainWindow()
{
    // 高画质窗口是没有父窗口的顶层窗口（原因见 ensureMpvWindow），
    // 不归 Qt 的对象树管，这里必须手动收掉，否则进程退出时会漏一个窗口。
    delete mpvWindow;
    mpvWindow = nullptr;

    // 冻结帧窗口同样是无父窗口的顶层窗口，手动收掉。
    delete liveFreeze;
    liveFreeze = nullptr;

    // 先断开所有回调，避免析构过程中 WebView2 事件再回调到已经半销毁的窗口。
    for (BrowserTab& tab : browserTabs)
    {
        if (tab.view)
        {
            tab.view->setUrlChangedCallback(nullptr);
            tab.view->setTitleChangedCallback(nullptr);
            tab.view->setNewWindowRequestedCallback(nullptr);
            tab.view->setStatusCallback(nullptr);
            tab.view->setMediaInfoCallback(nullptr);
        }
    }

    // 把本地记录立即落盘，避免关闭瞬间丢失。
    HistoryStore::instance().flush();
    FavoriteStore::instance().flush();
    PlaylistStore::instance().flush();
}

void MainWindow::keyPressEvent(QKeyEvent* event)
{
    if (handleGlobalShortcut(event))
    {
        return;
    }

    QMainWindow::keyPressEvent(event);
}

// 全局快捷键的统一处理。
// 键位来自 ShortcutRegistry（用户在设置页里可以改），这里只按 id 匹配。
// 返回 true 表示已经消费掉，调用方不要再往下传。
bool MainWindow::handleGlobalShortcut(QKeyEvent* event)
{
    using namespace Shortcuts;

    // ---- 标签页 ----
    if (matches(QStringLiteral("browser.newTab"), event))
    {
        createTab();
        event->accept();
        return true;
    }

    if (matches(QStringLiteral("browser.closeTab"), event))
    {
        closeTab(currentTabIndex);
        event->accept();
        return true;
    }

    if (matches(QStringLiteral("browser.nextTab"), event))
    {
        if (browserTabs.size() > 1)
        {
            activateTab((currentTabIndex + 1) % browserTabs.size());
        }
        event->accept();
        return true;
    }

    if (matches(QStringLiteral("browser.prevTab"), event))
    {
        if (browserTabs.size() > 1)
        {
            const int n = browserTabs.size();
            activateTab((currentTabIndex - 1 + n) % n);
        }
        event->accept();
        return true;
    }

    // 地址栏 / 刷新 / 高画质只在首页有意义。
    if (matches(QStringLiteral("browser.focusAddress"), event))
    {
        switchPage(NavHome);
        if (addressBar)
        {
            addressBar->setFocus(Qt::ShortcutFocusReason);
            addressBar->selectAll();
        }
        event->accept();
        return true;
    }

    if (matches(QStringLiteral("browser.reload"), event))
    {
        if (pages && pages->currentIndex() == NavHome)
        {
            if (WebViewWidget* view = currentBrowser())
            {
                view->reload();
                event->accept();
                return true;
            }
        }
        return false;
    }

    if (matches(QStringLiteral("browser.highQuality"), event))
    {
        if (pages && pages->currentIndex() == NavHome && currentBrowser())
        {
            openMpvForCurrentVideo();
            event->accept();
            return true;
        }
        return false;
    }

    if (matches(QStringLiteral("browser.liveEnhance"), event))
    {
        if (pages && pages->currentIndex() == NavHome && currentBrowser())
        {
            toggleLiveEnhance();
            event->accept();
            return true;
        }
        return false;
    }

    // ---- 全屏 ----
    if (matches(QStringLiteral("browser.fullscreen"), event))
    {
        setVideoFullscreen(!videoFullscreen);
        event->accept();
        return true;
    }

    if (matches(QStringLiteral("browser.exitFullscreen"), event) && videoFullscreen)
    {
        setVideoFullscreen(false);
        event->accept();
        return true;
    }

    // ---- 开发期诊断（键位固定，不进设置页）----
    if ((event->modifiers() & Qt::ControlModifier)
        && (event->modifiers() & Qt::ShiftModifier))
    {
        if (event->key() == Qt::Key_P)
        {
            runLiveFrameProbeOnCurrentTab();
            event->accept();
            return true;
        }

        if (event->key() == Qt::Key_D)
        {
            runVideoDiagnosticOnCurrentTab();
            event->accept();
            return true;
        }

        if (event->key() == Qt::Key_G)
        {
            runSyncGrabTestOnCurrentTab();
            event->accept();
            return true;
        }
    }

    return false;
}

// --------------------------------------------------------------
// 实时取帧实验（开发期工具）
// --------------------------------------------------------------

void MainWindow::ensureMpvWindow()
{
    if (!mpvWindow)
    {
        // 不给父窗口：mpv 用 --wid 自己建子窗口，若挂在 MainWindow 下，
        // Qt 在显示/重排时会重建 native 窗口句柄，mpv 仍在往旧句柄画，
        // 擦出 0xc0000374 堆损坏。做成顶层窗口最稳。
        mpvWindow = new MpvPlayerWindow(nullptr);
        mpvWindow->setDarkTheme(darkTheme);
        // 高画质窗口一关，把网页播放器的声音还回去（开的时候被 pause + muted 了）。
        mpvWindow->onDismissed = [this]() { restoreWebPlayerAudio(); };
    }
}

// 开高画质时网页的 <video> 被 pause + muted（不然两份声音叠在一起）。
// 关掉高画质后要把声音还给网页：只对一个标签做过 mute，所以恢复也只针对它，
// 而且要核对 URL —— 中途用户可能已经在同一个标签里换了页。
void MainWindow::restoreWebPlayerAudio()
{
    WebViewWidget* view = mpvOriginView.data();
    const QString origin = mpvOriginUrl;
    // 清空记录：closeEvent 和高画质窗口自己的 close 可能都会走到这里，
    // 第二次进来没有记录就直接返回，免得重复往网页里塞脚本。
    mpvOriginView.clear();
    mpvOriginUrl.clear();
    if (!view)
    {
        return;
    }

    const QString script = QStringLiteral(
        "(() => {"
        "  let n = 0;"
        "  document.querySelectorAll('video').forEach(v => {"
        "    try {"
        "      v.muted = false;"
        "      if (v.volume === 0) v.volume = 1;"
        "      const p = v.play();"
        "      if (p && p.catch) p.catch(() => {});"
        "      ++n;"
        "    } catch (e) {}"
        "  });"
        "  return n;"
        "})()");

    const QPointer<WebViewWidget> guard(view);
    const auto runRestore = [guard, script](const QString& why) {
        if (!guard)
        {
            return;
        }
        guard->executeScript(script, [why](bool ok, const QString& result) {
            qDebug().noquote() << "[MPV] 恢复网页声音（" << why << "）" << (ok ? "成功" : "失败")
                               << result;
        });
    };

    if (!origin.isEmpty() && view->currentUrl() != origin)
    {
        // 用户已经在同一个标签里换了页：那个页面没被我们静音，别去动它。
        qDebug().noquote() << "[MPV] 标签页已换页，跳过恢复" << origin;
        return;
    }

    // 站点在切源/切码率后会重新起播并再次静音，和开始接管时一样补两次。
    runRestore(QStringLiteral("立即"));
    QTimer::singleShot(600, this, [runRestore]() { runRestore(QStringLiteral("600ms 补一次")); });
    QTimer::singleShot(1600, this, [runRestore]() { runRestore(QStringLiteral("1600ms 补一次")); });

    statusBar()->showMessage(QStringLiteral("已关闭高画质，网页播放器声音已恢复"), 4000);
}

// 页面里找面积最大的 <video>，返回它的 CSS 矩形 + 视口尺寸。
// 起增强时要问一次，之后页面滚动 / 切全屏 / 站点换布局时还要再问（resync）。
QString MainWindow::videoRectScript()
{
    return QStringLiteral(
        "(() => {"
        "  function scan(doc, ox, oy, depth) {"
        "    let best = null;"
        "    try {"
        "      const win = doc.defaultView || window;"
        "      const vw = win.innerWidth || 0, vh = win.innerHeight || 0;"
        "      const vs = doc.querySelectorAll('video');"
        "      for (const v of vs) {"
        "        const r = v.getBoundingClientRect();"
        "        const a = Math.max(0, r.width) * Math.max(0, r.height);"
        // 10x10 这类微型 <video> 是站点的占位/预加载元素，选中它覆盖层就缩成一小格，
        // 甚至被判"尺寸不可用"直接不增强。
        "        if (r.width < 64 || r.height < 36) { continue; }"
        // 可见面积优先，不是面积优先：抖音这类列表站把滚出去的 video 留在 DOM 里，
        // 只挑面积最大的会挑中视口外那个（rect.y 是 -689 这种），覆盖层永远对不上。
        "        const cw = Math.max(0, Math.min(r.right, vw) - Math.max(r.left, 0));"
        "        const ch = Math.max(0, Math.min(r.bottom, vh) - Math.max(r.top, 0));"
        "        const score = cw * ch * 1000 + a;"
        "        if (!best || score > best.score) {"
        "          best = { v, area: a, score: score,"
        "                   x: r.x + ox, y: r.y + oy, w: r.width, h: r.height };"
        "        }"
        "      }"
        "    } catch (e) {}"
        "    if (depth <= 0) return best;"
        "    try {"
        "      for (const f of doc.querySelectorAll('iframe')) {"
        "        try {"
        "          const doc2 = f.contentWindow && f.contentWindow.document;"
        "          if (!doc2) continue;"
        "          const fr = f.getBoundingClientRect();"
        "          const sub = scan(doc2, ox + fr.x + (f.clientLeft || 0),"
        "                                 oy + fr.y + (f.clientTop || 0), depth - 1);"
        "          if (sub && (!best || sub.score > best.score)) best = sub;"
        "        } catch (e) {}"
        "      }"
        "    } catch (e) {}"
        "    return best;"
        "  }"
        "  const best = scan(document, 0, 0, 3);"
        "  const out = {"
        "    ok: !!best,"
        "    iw: window.innerWidth || 0,"
        "    ih: window.innerHeight || 0,"
        "    vw: best ? best.v.videoWidth : 0,"
        "    vh: best ? best.v.videoHeight : 0,"
        "    paused: best ? !!best.v.paused : true,"
        "    title: document.title || ''"
        "  };"
        "  if (best) {"
        "    out.x = best.x; out.y = best.y;"
        "    out.w = best.w; out.h = best.h;"
        "  }"
        "  return out;"
        "})()");
}

// 常驻脚本：页面自己盯着视频位置，滚动/缩放/换布局一变就 postMessage 上来。
// 之前只有每 0.3 秒一次的 executeScript 轮询，滚动时覆盖层总是慢半拍
// （用户原话"鼠标滚动时会有延迟跟不上"）。这条通道是事件驱动的，跟着页面走。
// 首行注释是 WebView2 的脚本键（addDocumentScript 按它去重/移除）。
QString MainWindow::liveGeometryScript()
{
    return QStringLiteral(
        "// mh-script: live-geometry\n"
        "(function () {\n"
        "  if (window.__mhGeomHook) { return; }\n"
        "  window.__mhGeomHook = true;\n"
        "  function scan(doc, ox, oy, depth) {\n"
        "    let best = null;\n"
        "    try {\n"
        "      const win = doc.defaultView || window;\n"
        "      const vw = win.innerWidth || 0, vh = win.innerHeight || 0;\n"
        "      const vs = doc.querySelectorAll('video');\n"
        "      for (const v of vs) {\n"
        "        const r = v.getBoundingClientRect();\n"
        "        const a = Math.max(0, r.width) * Math.max(0, r.height);\n"
        "        if (r.width < 64 || r.height < 36) { continue; }\n"
        "        const cw = Math.max(0, Math.min(r.right, vw) - Math.max(r.left, 0));\n"
        "        const ch = Math.max(0, Math.min(r.bottom, vh) - Math.max(r.top, 0));\n"
        "        const score = cw * ch * 1000 + a;\n"
        "        if (!best || score > best.score) {\n"
        "          best = { v, area: a, score: score, x: r.x + ox, y: r.y + oy, w: r.width, h: r.height };\n"
        "        }\n"
        "      }\n"
        "    } catch (e) {}\n"
        "    if (depth <= 0) { return best; }\n"
        "    try {\n"
        "      for (const f of doc.querySelectorAll('iframe')) {\n"
        "        try {\n"
        "          const doc2 = f.contentWindow && f.contentWindow.document;\n"
        "          if (!doc2) { continue; }\n"
        "          const fr = f.getBoundingClientRect();\n"
        "          const sub = scan(doc2, ox + fr.x + (f.clientLeft || 0),\n"
        "                                 oy + fr.y + (f.clientTop || 0), depth - 1);\n"
        "          if (sub && (!best || sub.score > best.score)) { best = sub; }\n"
        "        } catch (e) {}\n"
        "      }\n"
        "    } catch (e) {}\n"
        "    return best;\n"
        "  }\n"
        "  let last = '';\n"
        "  let queued = false;\n"
        "  function report() {\n"
        "    queued = false;\n"
        "    try {\n"
        "      const best = scan(document, 0, 0, 3);\n"
        "      const out = { mh: 'vrect', ok: !!best,\n"
        "                    iw: window.innerWidth || 0,\n"
        "                    ih: window.innerHeight || 0,\n"
        "                    vw: best ? best.v.videoWidth : 0,\n"
        "                    vh: best ? best.v.videoHeight : 0 };\n"
        "      if (best) { out.x = best.x; out.y = best.y; out.w = best.w; out.h = best.h; }\n"
        "      const s = JSON.stringify(out);\n"
        "      if (s === last) { return; }\n"
        "      last = s;\n"
        "      if (window.chrome && window.chrome.webview) {\n"
        "        window.chrome.webview.postMessage(s);\n"
        "      }\n"
        "    } catch (e) {}\n"
        "  }\n"
        "  function kick() {\n"
        "    if (queued) { return; }\n"
        "    queued = true;\n"
        "    if (window.requestAnimationFrame) { requestAnimationFrame(report); }\n"
        "    else { setTimeout(report, 16); }\n"
        "  }\n"
        "  addEventListener('scroll', kick, true);\n"
        "  addEventListener('wheel', kick, { capture: true, passive: true });\n"
        "  addEventListener('resize', kick, true);\n"
        "  try { new ResizeObserver(kick).observe(document.documentElement); } catch (e) {}\n"
        "  try {\n"
        "    new MutationObserver(kick).observe(document.documentElement,\n"
        "      { childList: true, subtree: true, attributes: true,\n"
        "        attributeFilter: ['style', 'class', 'width', 'height'] });\n"
        "  } catch (e) {}\n"
        "  setInterval(report, 1000);\n"
        "  report();\n"
        "})();\n");
}

// 给当前标签页装上常驻几何监听：文档脚本（页面一变就报位置）+ 消息监听者。
// 文档脚本每份新文档都会自动执行，所以同一个控件装一次就够，换标签页要重装。
void MainWindow::ensureLiveGeometryHook(WebViewWidget* view)
{
    if (!view)
    {
        return;
    }

    if (liveGeomListenerView != view)
    {
        if (liveGeomListenerView && liveGeomListenerId > 0)
        {
            liveGeomListenerView->removeWebMessageListener(liveGeomListenerId);
        }
        liveGeomListenerId = view->addWebMessageListener(
            [this](const QString& message) { onLiveGeometryMessage(message); });
        liveGeomListenerView = view;
    }

    if (liveGeomView != view)
    {
        bool installed = false;
        view->addDocumentScript(liveGeometryScript(), &installed);
        if (installed)
        {
            liveGeomView = view;
            qDebug().noquote() << "[LIVE] 已给页面装上位置监听（滚动跟手）";
        }

        // 文档脚本只对"之后新创建的文档"生效，当前这一页早就加载完了，
        // 所以立刻再执行一次，把监听挂到现有文档上（重复执行有 __mhGeomHook 兜着）。
        view->executeScript(liveGeometryScript(), nullptr);
    }
}

// WebView2 有时把 JSON 结果再包一层字符串，这里统一解开。
static QJsonObject liveScriptObject(const QString& raw)
{
    QJsonObject obj = QJsonDocument::fromJson(raw.toUtf8()).object();
    if (obj.isEmpty())
    {
        QString inner = raw.trimmed();
        if (inner.startsWith(QLatin1Char('"')) && inner.endsWith(QLatin1Char('"')))
        {
            inner = inner.mid(1, inner.size() - 2);
            inner.replace(QStringLiteral("\\\""), QStringLiteral("\""));
            inner.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
            obj = QJsonDocument::fromJson(inner.toUtf8()).object();
        }
    }
    return obj;
}

// dip（网页控件里的逻辑坐标）→ WGC 要的裁剪区（相对主窗口左上角的物理像素）。
// 用 mapToGlobal + ClientToScreen 推，比读刚 show() 的原生窗口矩形可靠。
QRect MainWindow::liveCropForDip(const QRect& dip) const
{
    WebViewWidget* browser = liveView.data();
    if (!browser || dip.isEmpty())
    {
        return liveCrop;
    }

    MainWindow* self = const_cast<MainWindow*>(this);
    const HWND mainHwnd = reinterpret_cast<HWND>(self->winId());
    RECT mainRect{};
    GetWindowRect(mainHwnd, &mainRect);

    const double dpr = browser->devicePixelRatioF();
    const QPoint videoInClient = browser->mapTo(self, dip.topLeft());
    POINT clientOrigin{ 0, 0 };
    ClientToScreen(mainHwnd, &clientOrigin);

    const int cropX = clientOrigin.x + qRound(videoInClient.x() * dpr)
                      - static_cast<int>(mainRect.left);
    const int cropY = clientOrigin.y + qRound(videoInClient.y() * dpr)
                      - static_cast<int>(mainRect.top);
    return QRect(cropX, cropY, qRound(dip.width() * dpr), qRound(dip.height() * dpr));
}

void MainWindow::toggleLiveEnhance()
{
    if (liveOverlay)
    {
        stopLiveEnhance();
        if (liveEnhanceButton)
        {
            liveEnhanceButton->setChecked(false);
        }
        refreshLiveEnhanceButtons();
        statusBar()->showMessage(QStringLiteral("已关闭画面增强"), 3000);
        return;
    }

    WebViewWidget* view = currentBrowser();
    if (!view)
    {
        QMessageBox::information(this, QStringLiteral("画面增强"),
            QStringLiteral("当前没有打开的网页标签。\n\n"
                           "先在首页打开一个视频页面，再点「✦ 画面增强」。"));
        return;
    }

    // 找页面里面积最大的 <video>，拿它在视口里的 CSS 矩形。
    // 会钻进同源 iframe（YouTube 嵌入页、部分站点的播放器都在 iframe 里，
    // 只查顶层文档会找不到视频而退化成整页增强）。
    // 跨域 iframe 访问会抛异常，try/catch 掉，退回到"能用多少算多少"。
    const QString script = videoRectScript();

    const QPointer<WebViewWidget> safeView(view);

    view->executeScript(script, [this, safeView](bool ok, const QString& raw)
    {
        WebViewWidget* browser = safeView.data();
        if (!browser)
        {
            return;
        }

        const QJsonObject obj = liveScriptObject(raw);

        if (!ok)
        {
            statusBar()->showMessage(QStringLiteral("画面增强：拿不到页面里的视频位置"), 5000);
            if (liveEnhanceButton)
            {
                liveEnhanceButton->setChecked(false);
            }
            return;
        }

        const double innerW = obj.value(QStringLiteral("iw")).toDouble();
        const double innerH = obj.value(QStringLiteral("ih")).toDouble();
        const bool hasVideo = obj.value(QStringLiteral("ok")).toBool();

        qDebug().noquote() << "[LIVE] 页面 rect" << obj.value(QStringLiteral("x")).toDouble()
                           << obj.value(QStringLiteral("y")).toDouble()
                           << obj.value(QStringLiteral("w")).toDouble()
                           << obj.value(QStringLiteral("h")).toDouble()
                           << "视口" << innerW << innerH
                           << "控件" << browser->width() << browser->height()
                           << "dpr" << browser->devicePixelRatioF()
                           << "源" << obj.value(QStringLiteral("vw")).toDouble()
                           << "x" << obj.value(QStringLiteral("vh")).toDouble();

        // CSS px → Qt 逻辑像素。这里要**不裁剪**的原始矩形：
        // 页面滚动到一半时视频只剩一条边，裁出来的目标会把画面压扁，
        // 所以整块不在视口里就干脆不盖（下面统一判断）。
        QRect dip;
        if (hasVideo)
        {
            dip = ViewportMap::cssRectToWidgetRaw(
                obj.value(QStringLiteral("x")).toDouble(),
                obj.value(QStringLiteral("y")).toDouble(),
                obj.value(QStringLiteral("w")).toDouble(),
                obj.value(QStringLiteral("h")).toDouble(),
                innerW, innerH, browser->rect());
        }

        // 页面里确实没有 <video>（或它尺寸是 0）才退化成整页增强：
        // 至少"网页上的画面放大后变清楚"这件事还是成立的。
        //
        // 但「有 <video>、只是现在滚出可视区了」不能这么退化——那一瞬间
        // 会突然把整页当成目标，覆盖层就地变成一个盖满屏幕的大块，
        // 就是用户看到的"左上角黑块 / 画面跑偏"。这种情况直接不开，说清楚。
        if (!hasVideo)
        {
            dip = browser->rect();
            statusBar()->showMessage(
                QStringLiteral("没找到 <video> 元素，改为整页画面增强"), 5000);
        }
        else
        {
            // 视频比视口高、或滚到只露出大半截：按露出部分增强，不再拒绝。
            // 以前要求"整块露出来"，抖音推荐流这种页面永远不满足，点了没反应。
            if (!ViewportMap::isUsable(dip))
            {
                statusBar()->showMessage(
                    QStringLiteral("页面里的视频尺寸是 0，先播放起来再开画面增强"), 6000);
                if (liveEnhanceButton)
                {
                    liveEnhanceButton->setChecked(false);
                }
                return;
            }
            if (!ViewportMap::fitsInside(dip, browser->rect()))
            {
                const QRect vis = dip.intersected(browser->rect());
                if (vis.width() >= 96 && vis.height() >= 64)
                {
                    dip = vis;
                    statusBar()->showMessage(
                        QStringLiteral("视频只露出一部分，先增强露出来的这块"), 5000);
                }
                else
                {
                    statusBar()->showMessage(
                        QStringLiteral("页面里的视频现在基本不在画面里，先把它滚进来再开画面增强"), 6000);
                    if (liveEnhanceButton)
                    {
                        liveEnhanceButton->setChecked(false);
                    }
                    return;
                }
            }
        }
        if (!ViewportMap::isUsable(dip))
        {
            if (liveEnhanceButton)
            {
                liveEnhanceButton->setChecked(false);
            }
            return;
        }

        auto* overlay = new LiveEnhanceOverlay(nullptr);

        // 先把基准矩形记下来，目标的"放大/铺满"都基于它换算。
        liveDip = dip;
        liveView = browser;
        const QRect targetDip = liveTargetDip();

        qDebug().noquote() << "[LIVE] 显示方式" << liveDisplayMode
                           << "视频矩形" << dip << "目标矩形" << targetDip
                           << "网页区域" << browser->rect();

        // 顶层窗口：位置用全局坐标。它不是网页控件的子窗口，
        // 所以 WGC 抓主窗口时不会把它抓回去（避免自我叠加）。
        const QPoint overlayGlobal = browser->mapToGlobal(targetDip.topLeft());
        overlay->setGeometry(QRect(overlayGlobal, targetDip.size()));
        overlay->show();

        const HWND overlayHwnd = reinterpret_cast<HWND>(overlay->winId());
        SetWindowPos(overlayHwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

        // 裁剪区：主窗口里"网页视频那块矩形"的位置，相对窗口矩形、物理像素。
        // 换算收在 liveCropForDip() 里，之后页面滚动 / 切全屏时 resync 走同一条路。
        const HWND mainHwnd = reinterpret_cast<HWND>(winId());
        RECT mainRect{};
        GetWindowRect(mainHwnd, &mainRect);

        const QRect crop = liveCropForDip(dip);
        liveCrop = crop;
        liveMainSize = size();

        qDebug().noquote() << "[LIVE] 坐标：视频" << dip << "全局" << overlayGlobal
                           << "裁剪（相对窗口）" << crop
                           << "窗口" << mainRect.left << mainRect.top;

        // 增强层帧率，优先级：环境变量 > 设置里固定值 > 自动（实测页面出帧率）。
        // 30fps 片源没必要按 60 抓：抓帧+转换+shader 全都是双份开销。
        double fps = 30.0;
        if (qEnvironmentVariableIsSet("MEDIAHUB_LIVE_FPS"))
        {
            fps = qEnvironmentVariableIntValue("MEDIAHUB_LIVE_FPS");
        }
        else
        {
            const int configured = AppSettings::instance().liveCaptureFps();
            if (configured >= 30)
            {
                fps = configured;
            }
            else
            {
                const double measured = WindowCapture::probeArrivalFps(mainHwnd, crop, 700);
                fps = (measured >= 45.0) ? 60.0 : 30.0;
                statusBar()->showMessage(
                    QStringLiteral("实测页面出帧 %1 fps，增强层按 %2 fps 跑")
                        .arg(measured, 0, 'f', 1).arg(fps), 5000);
            }
        }

        liveOverlay = overlay;
        ++liveGen;
        liveRectBusy = false;
        liveVideoGone = false;
        liveCrop = crop;
        liveFps = fps;
        liveViewport = QSize(qRound(innerW), qRound(innerH));

        // 页面里装常驻的位置监听：滚动时覆盖层才跟得上（不然只能等 0.3 秒轮询）。
        ensureLiveGeometryHook(browser);

        // 覆盖层是独立顶层窗口，必须跟着网页视频走：拖窗口、改尺寸、
        // 切标签都要重新对齐；主窗口最小化/隐藏时也要一起收起来。
        //
        // 16ms 一轮对齐：位置的真相来自页面自己推上来的矩形（滚动/缩放即时），
        // 这里只负责把顶层窗口摆过去，不再做缓动。
        liveSyncTimer = new QTimer(this);
        liveSyncTimer->setInterval(16);
        connect(liveSyncTimer, &QTimer::timeout, this, [this]()
        {
            if (!liveOverlay || !liveView)
            {
                return;
            }

            // 页面会变：滚动、切网页全屏、站点自己换布局；窗口也会变（最大化/全屏）。
            // 每 16ms 问一次 JS 太浪费，每 20 轮（约 0.3 秒）问一次；
            // 窗口尺寸一变就立刻重新对齐（WGC 的捕获项尺寸在 start 时就冻住了）。
            ++liveSyncTicks;
            const bool mainSizeChanged = (size() != liveMainSize);
            if (mainSizeChanged || (liveSyncTicks % 20) == 0)
            {
                // 换标签页 / 脚本当时没装成功：顺手补装一次（0.3 秒一次，代价可忽略）。
                if (liveView)
                {
                    ensureLiveGeometryHook(liveView);
                }
                resyncLiveEnhanceGeometry(mainSizeChanged);
            }
            if (liveRectBusy)
            {
                // 正在重新对齐，先别拿旧坐标摆窗口。
                return;
            }

            if (liveVideoGone)
            {
                // 视频不在可视区（滚走了 / 正在切全屏），等 resync 把它找回来。
                return;
            }

            if (!isVisible() || isMinimized())
            {
                liveOverlay->hide();
                hideLiveFreezeFrame();
                return;
            }

            // 覆盖层是「置顶 + 鼠标穿透」的独立顶层窗口，它盖在所有程序之上。
            // 只用 isVisible() 判断不够：用户切去别的程序（在浏览器里看同一路视频）时，
            // 主窗口依然"可见"，覆盖层就浮在那个程序上面，显示一块位置和内容都错位的画面。
            //
            // 这里必须问 Win32 的前台窗口，不能用 isActiveWindow()：
            // 实测主窗口被别的程序盖住时 Qt 仍然报告 active=true（窗口被 ShowWindow
            // 恢复后就不会再收到失活事件），判断会失效。前台窗口属于本进程才露出来。
            {
                const HWND fg = GetForegroundWindow();
                DWORD fgPid = 0;
                if (fg)
                {
                    GetWindowThreadProcessId(fg, &fgPid);
                }
                if (fgPid != 0 && fgPid != GetCurrentProcessId())
                {
                    if (liveOverlay->isVisible())
                    {
                        liveOverlay->hide();
                        qDebug().noquote() << "[LIVE] 前台切到别的程序（pid" << fgPid
                                           << "），覆盖层收起，避免盖在别的窗口上面";
                    }
                    // 冻结帧是「置顶」窗口，同样不能在别人的程序上面浮着
                    hideLiveFreezeFrame();
                    return;
                }
            }

            // 预热：mpv 起来之前是一块纯黑，别让用户先看到它。
            // 光看推送帧数不够：帧已经塞进管道、mpv 的 vo 还没配好时显示出来也是黑的，
            // 所以要等 vo-configured。
            if (!liveOverlay->readyToShow())
            {
                if (liveOverlay->isVisible())
                {
                    liveOverlay->hide();
                }
                return;
            }

            syncLiveOverlayPosition();

            // 每 2 秒汇报一次：跟随滞后有多严重，用数字说话。
            // 用 60 而不是 0 做相位：整 20 轮那一刻正好在跑 resync（busy 早退），
            // 放在那里永远打不出来。
            if ((liveSyncTicks % 120) == 7)
            {
                qDebug().noquote() << "[LIVE] 跟手统计：近 2 秒覆盖层最大偏移"
                                   << liveMaxDelta << "逻辑px（0~2 是正常）";
                liveMaxDelta = 0;
            }

            if (!liveOverlay->isVisible())
            {
                liveOverlay->show();
                SetWindowPos(reinterpret_cast<HWND>(liveOverlay->winId()), HWND_TOPMOST,
                             0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                qDebug().noquote() << "[LIVE] 前台回到 MediaHub，覆盖层重新显示";
            }

            // 新会话已经在出帧了：冻结帧撤掉，换成真画面（这一步同时是
            // "重启型黑屏"的收尾，所以放在 show 之后而不是 before）。
            hideLiveFreezeFrame();
        });
        liveSyncTimer->start();

        QString error;
        if (!overlay->startEnhance(mainHwnd, crop, fps, &error))
        {
            statusBar()->showMessage(QStringLiteral("画面增强启动失败：%1").arg(error), 8000);
            stopLiveEnhance();
            if (liveEnhanceButton)
            {
                liveEnhanceButton->setChecked(false);
            }
            return;
        }

        if (liveEnhanceButton)
        {
            liveEnhanceButton->setChecked(true);
        }
        refreshLiveEnhanceButtons();

        qDebug().noquote() << "[LIVE] 覆盖层" << targetDip << "裁剪（相对窗口）" << crop
                           << "窗口" << mainRect.right - mainRect.left << "x"
                           << mainRect.bottom - mainRect.top;
        statusBar()->showMessage(
            QStringLiteral("画面增强已开启：%1").arg(overlay->statusText()), 6000);

        // 状态行每 2 秒刷一次真实数字（抓/送/丢）。
        // 只在启动时打一次快照会一直显示"抓 0 帧"，看起来像没工作。
        liveStatusTimer = new QTimer(this);
        connect(liveStatusTimer, &QTimer::timeout, this, [this]()
        {
            if (!liveOverlay)
            {
                return;
            }
            statusBar()->showMessage(
                QStringLiteral("画面增强：%1").arg(liveOverlay->statusText()));
        });
        liveStatusTimer->start(2000);
    });
}

// 起增强之后页面随时会变：滚动、切「网页全屏」、站点自己换布局、
// 主窗口最大化。这些都会让「视频在页面里的矩形」跟起增强时算下的裁剪区对不上，
// 表现就是覆盖层和视频错位、或者只剩一块黑（裁剪区已经跑到画面外）。
//
// 这里按页面重新回报的矩形修正：
//   · 只是挪位置      → 改裁剪区就行，不重启，画面不会黑；
//   · 尺寸真的变了    → WGC 的捕获项尺寸和 mpv 的 rawvideo 尺寸都是定死的，
//                       只能就地重启一次会话。
void MainWindow::resyncLiveEnhanceGeometry(bool restartCapture)
{
    if (!liveOverlay || !liveView || liveRectBusy)
    {
        return;
    }

    liveRectBusy = true;
    const bool forceRestart = restartCapture || (size() != liveMainSize);
    // 注意：这里不再提前 hide()。隐藏放在真正重启之前（applyLiveVideoRect 里），
    // 否则全屏动画一开始就把增强画面撤掉，整段动画都露出未增强的原画，看着像"掉回原样"。

    QPointer<WebViewWidget> safeView(liveView);
    const quint64 gen = liveGen;
    safeView->executeScript(videoRectScript(),
        [this, safeView, forceRestart, gen](bool ok, const QString& raw)
    {
        if (gen != liveGen)
        {
            // 这轮已经在路上时用户关了/重开了增强，结果作废。
            return;
        }
        liveRectBusy = false;

        WebViewWidget* browser = safeView.data();
        if (!ok || !browser || !liveOverlay || !liveView)
        {
            ++liveRectFailures;
            return;
        }

        const QJsonObject obj = liveScriptObject(raw);
        if (!obj.value(QStringLiteral("ok")).toBool())
        {
            // 页面里有视频，但脚本量不到它的矩形：跨域 iframe（脚本进不去）、
            // DRM/受保护内容（videoWidth 读出来是 0）、或页面把画面塞进了 canvas。
            // 这三种「抓窗口增强」都做不了，得明确告一声，不能让人对着错位的层猜。
            if (++liveRectFailures == 4)
            {
                statusBar()->showMessage(
                    QStringLiteral("这个页面的视频区域量不到（跨域 iframe / 受保护内容 / canvas 渲染），"
                                   "画面增强用不了。这类站点请改用「⛶ 高画质」，或直接在网页里看原画。"),
                    12000);
                qWarning().noquote() << "[LIVE] 连续" << liveRectFailures
                                     << "次量不到视频矩形，页面可能不支持原位增强";
            }
            return;
        }
        liveRectFailures = 0;

        applyLiveVideoRect(obj, forceRestart);
    });
}

// 下方面板的自适应：窗口矮的时候不能还硬塞四行说明。
//
// 分级规则（从上到下优先保住）：
//   1. 按钮行（画面增强 / 高画质 / 设置）—— 这是功能入口，任何时候都要在；
//   2. 四条使用说明 —— 只有面板最多占三成高度、并且装得下的时候才显示。
// 面板高度按"刚好放下可见内容"重分配（allowResize），否则会出现两种坏情况：
// 说明被藏了但面板还是 150px 空白；或者说明要显示、面板却停在上次的 58px，
// 结果文字被压成 0 高、按钮被挤成空框（实测截图里就是三个空按钮）。
// 用户手动拖分隔条时不动他拖出来的尺寸（allowResize=false）。
void MainWindow::updateLowerPanelLayout(bool allowResize)
{
    if (!browserLowerPanel || !lowerTipsBox || !browserSplitter)
    {
        return;
    }

    // 标题 + 按钮行 + 上下内边距：实测 36px 高的按钮加 10+10 边距、6 间距 ≈ 58。
    const int compactHeight = 58;
    const int handle = browserSplitter->handleWidth();
    const int avail = browserSplitter->height();

    // 说明文字的高度必须在"面板当前宽度"下算：四条都开了 wordWrap，
    // 窗口窄的时候同一段话会多占两行。用 sizeHint 会算成单行，判定就偏乐观。
    int tipsHeight = 0;
    if (QLayout* tipsLayout = lowerTipsBox->layout())
    {
        const int wrapWidth = qMax(200, (tabStack ? tabStack->width() : width()) - 32);
        tipsHeight = tipsLayout->hasHeightForWidth()
                         ? tipsLayout->heightForWidth(wrapWidth)
                         : tipsLayout->sizeHint().height();
    }

    // 面板最多占三成：这是"网页优先"的硬线，比"网页区至少 340"好判断——
    // 后者在小窗口上会把说明算进来（1400x900 显示、1024x600 也该显示，可它只有 600 高）。
    const int maxPanel = qMax(compactHeight, avail * 3 / 10);
    const bool showTips = (compactHeight + tipsHeight) <= maxPanel;

    if (lowerTipsBox->isVisible() != showTips)
    {
        lowerTipsBox->setVisible(showTips);
        // avail 是 splitter 的总高（网页区 + 下方面板），不是面板自己的高度，
        // 日志里必须写清楚，不然看起来像"面板 561px 却按 168 的上限算"的矛盾。
        qDebug().noquote() << "[UI] 网页+下方面板总高" << avail << "px，面板上限" << maxPanel
                           << "px，说明文字需要" << tipsHeight << "px →"
                           << (showTips ? "显示说明" : "只显示按钮行（高度不够放说明）");
    }

    if (allowResize)
    {
        const int want = showTips ? (compactHeight + tipsHeight) : compactHeight;
        const QList<int> sizes = browserSplitter->sizes();
        if (sizes.size() == 2 && sizes[1] != want)
        {
            const int web = qMax(120, avail - want - handle);
            browserSplitter->setSizes({ web, want });
            qDebug().noquote() << "[UI] 下方面板重分配 →" << want
                               << "px（网页区" << web << "px）";
        }
    }
}


// 页面报回来的视频矩形，统一从这里落地。
// 两条入口共用：定时器里 0.3 秒一次的 executeScript（兜底，含跨域 iframe），
// 以及页面自己 scroll/resize 时 postMessage 上来的实时矩形（跟手）。
void MainWindow::applyLiveVideoRect(const QJsonObject& obj, bool forceRestart)
{
    if (!liveOverlay || !liveView)
    {
        return;
    }

    WebViewWidget* browser = liveView;
    const double innerW = obj.value(QStringLiteral("iw")).toDouble();
    const double innerH = obj.value(QStringLiteral("ih")).toDouble();

    const QRect dip = ViewportMap::cssRectToWidgetRaw(
        obj.value(QStringLiteral("x")).toDouble(),
        obj.value(QStringLiteral("y")).toDouble(),
        obj.value(QStringLiteral("w")).toDouble(),
        obj.value(QStringLiteral("h")).toDouble(),
        innerW, innerH, browser->rect());
    // 抖音这类推荐流：视频往往比视口还高，或者滚到一半只露出大半截。
    // 以前一刀切"必须整块在视口里"，这类页面永远不满足 → 覆盖层永远收起 →
    // 表现就是"点了画面增强没反应"。现在只要露出够多，就按露出部分裁剪增强。
    const QRect visibleDip = dip.intersected(browser->rect());
    const bool partialEnough = !ViewportMap::fitsInside(dip, browser->rect())
        && visibleDip.width() >= 96 && visibleDip.height() >= 64
        && qint64(visibleDip.width()) * visibleDip.height() * 5
               >= qint64(dip.width()) * dip.height();
    if (!ViewportMap::isUsable(dip) || (!ViewportMap::fitsInside(dip, browser->rect()) && !partialEnough))
    {
        // 视频滚出视口 / 只剩一条边 / 正在切全屏：别乱换目标，先把覆盖层收起来，
        // 等它回到画面里再自动跟上（抓帧会话留着，回来不用重建）。
        liveVideoGone = true;
        livePendingRect = QRect();
        if (liveOverlay)
        {
            if (liveOverlay->isVisible())
            {
                qDebug().noquote() << "[LIVE] 视频不在可视区（" << dip
                                   << "），覆盖层先收起";
            }
            else if ((++liveGeomMessages % 800) == 0)
            {
                qDebug().noquote() << "[LIVE] 视频长时间不在可视区：" << dip
                                   << "网页控件" << liveView->rect();
            }
            liveOverlay->hide();
            hideLiveFreezeFrame();
        }
        return;
    }
    QRect targetDip = dip;
    if (partialEnough)
    {
        targetDip = visibleDip;
    }
    if (liveVideoGone)
    {
        liveVideoGone = false;
        qDebug().noquote() << "[LIVE] 视频回到视口里" << dip
                           << "取露出部分" << targetDip;
    }

    const bool moved = (targetDip.topLeft() != liveDip.topLeft());
    const bool sizeChanged = (targetDip.size() != liveDip.size());
    if (!forceRestart && !moved && !sizeChanged)
    {
        livePendingRect = targetDip;
        return;
    }

    const QRect crop = liveCropForDip(targetDip);
    const bool sameFrameSize = (crop.size() == liveCrop.size());
    const QSize viewport(qRound(innerW), qRound(innerH));

    // 尺寸没变、只是挪了位置：改裁剪区就行，不重建会话（不会黑，也不掉帧）。
    // 这条要走"立刻生效"，不能等稳定判定——页面滚动时位置一直在变，
    // 等它稳下来中间一直是错位的。
    if (!forceRestart && sameFrameSize)
    {
        liveDip = targetDip;
        liveCrop = crop;
        liveViewport = viewport;
        if (liveOverlay->setCaptureCrop(crop))
        {
            return;
        }
        // 抓帧那边尺寸已经不认了（尺寸变了却没察觉），继续往下走重启。
    }

    // 尺寸真的变了：只能重启（WGC 捕获项尺寸 + mpv rawvideo 尺寸都是定死的）。
    // 滚动/缩放动画会让矩形每帧都变一点，按每一帧重启就会变成
    // "每 0.3 秒重建一次 mpv + WGC"（实测画面狂闪、帧率掉到底）。
    //
    // 以前"窗口尺寸变了（最大化/全屏/拉伸）"是例外：直接跳过稳定判定立刻重启，
    // 理由是"用户明确动作，等稳定会一直卡住"。但那正好踩在最坏的情况上——
    // 全屏过渡有 200~300ms 的动画，这期间每一轮 16ms tick 都满足
    // size() != liveMainSize，于是连续重建十几次 mpv + WGC 会话：
    // 画面一闪一黑、帧率掉到底，用户报的"全屏和缩小时黑屏卡顿"就是这个。
    // 现在一律要求"同一个矩形稳住 90ms"再动手：动画期间矩形一直在变，
    // 计时不断重置，动画一结束 90ms 后只重启一次。
    if (livePendingRect != targetDip)
    {
        livePendingRect = targetDip;
        livePendingMs = QDateTime::currentMSecsSinceEpoch();
        return;
    }
    if (QDateTime::currentMSecsSinceEpoch() - livePendingMs < 90)
    {
        return;
    }

    liveDip = targetDip;
    liveCrop = crop;
    liveViewport = viewport;

    QString error;
    // 重启期间 mpv 要重新建交换链，这段没画面。先把当前这一帧冻在屏幕上，
    // 首帧到了再换成真画面（见定时器里的 readyToShow 判定）；拿不到帧
    // （还没出过画面）就退回原来的做法，让用户看网页原画。
    showLiveFreezeFrame(liveOverlay->freezeFrame());
    liveOverlay->hide();
    ++liveRestarts;
    qDebug().noquote() << "[LIVE] resync: 准备重启会话" << crop
                       << "（本会话第" << liveRestarts << "次重启）";
    if (!liveOverlay->startEnhance(reinterpret_cast<HWND>(winId()), crop, liveFps, &error))
    {
        statusBar()->showMessage(
            QStringLiteral("画面增强重新对齐失败：%1").arg(error), 8000);
        stopLiveEnhance();
        refreshLiveEnhanceButtons();
        return;
    }
    liveMainSize = size();
    qDebug().noquote() << "[LIVE] 视频/窗口尺寸变了，已就地重启增强，裁剪区" << crop
                       << "dip" << targetDip;
}

// 页面里装了 scroll/resize 监听，位置一变就 postMessage 上来（见 liveGeometryScript）。
// 走这条路覆盖层是"跟手"的：不再等 0.3 秒一次的轮询。
void MainWindow::onLiveGeometryMessage(const QString& message)
{
    if (!liveOverlay || !liveView)
    {
        return;
    }
    if (!message.contains(QStringLiteral("vrect")))
    {
        return;
    }

    const QJsonObject obj = QJsonDocument::fromJson(message.toUtf8()).object();
    if (obj.value(QStringLiteral("mh")).toString() != QStringLiteral("vrect")
        || !obj.value(QStringLiteral("ok")).toBool())
    {
        return;
    }

    ++liveGeomMessages;
    if (liveGeomMessages == 1)
    {
        qDebug().noquote() << "[LIVE] 收到页面主动推送的视频位置（滚动跟手通道已通）";
    }
    else if ((liveGeomMessages % 200) == 0)
    {
        qDebug().noquote() << "[LIVE] 页面已推送" << liveGeomMessages << "次位置";
    }

    applyLiveVideoRect(obj, size() != liveMainSize);

    // 位置一到就直接摆窗口，不等下一个 16ms tick：
    // 页面的滚动位置是每帧都在变的，走定时器还要再多压一帧（实测稳态差 10px）。
    // 覆盖层没露出来（预热 / 前台不在本程序）时不在这里抢着显形，交给定时器。
    if (liveOverlay && liveOverlay->isVisible())
    {
        syncLiveOverlayPosition();
    }
}

void MainWindow::syncLiveOverlayPosition()
{
    if (!liveOverlay || !liveView || liveRectBusy || liveVideoGone)
    {
        return;
    }

    const QRect targetDip = liveTargetDip();
    if (targetDip.isEmpty())
    {
        return;
    }

    const QRect target(liveView->mapToGlobal(targetDip.topLeft()), targetDip.size());
    const QRect current = liveOverlay->geometry();
    if (current == target)
    {
        return;
    }

    // 记一下"画面对不齐的最远距离"，滚动跟手不跟手就看这个数。
    const int delta = qMax(qAbs(current.x() - target.x()), qAbs(current.y() - target.y()));
    if (delta > liveMaxDelta)
    {
        liveMaxDelta = delta;
    }

    // 直接到位，不做缓动插值。
    // 以前是"距离远就一次到位、近了按 0.35 插值"，本意是拖动窗口时别抖；
    // 但滚动是连续位移，插值每次都只走三分之一，覆盖层就永远落在后面
    // （用户说的"鼠标滚动时会有延迟跟不上"）。现在位置由页面事件实时推上来，
    // 插值只会把这层即时性吃掉。
    liveOverlay->setGeometry(target);
}

// ---- 冻结帧 ----
//
// 会话重启时（切全屏、拉窗口、改显示方式）mpv 要重建交换链，这段没有输出。
// 原来的做法是 hide 覆盖层、让用户看网页原画 200~300ms，用户感知就是
// "全屏/缩小时黑一下、卡一下"。
// 现在重启前先把 mpv 正在显示的那一帧取出来（screenshot-raw，从 vo 拿像素，
// 不走窗口捕获——那个时刻窗口正要销毁，抓出来是黑的），贴一块无边框窗口在
// 新的目标位置上顶住；新会话首帧到了立刻撤掉。
void MainWindow::showLiveFreezeFrame(const QImage& frame)
{
    if (frame.isNull() || !liveView)
    {
        return;
    }

    const QRect dip = liveTargetDip();
    if (dip.isEmpty())
    {
        return;
    }

    if (!liveFreeze)
    {
        liveFreeze = new QLabel(nullptr, Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint);
        liveFreeze->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        liveFreeze->setAttribute(Qt::WA_ShowWithoutActivating, true);
        liveFreeze->setObjectName(QStringLiteral("LiveFreeze"));
        liveFreeze->setStyleSheet(QStringLiteral("background: black;"));
    }

    const QRect target(liveView->mapToGlobal(dip.topLeft()), dip.size());
    liveFreezePixmap = QPixmap::fromImage(frame);
    liveFreeze->setPixmap(liveFreezePixmap.scaled(target.size(), Qt::IgnoreAspectRatio,
                                                  Qt::SmoothTransformation));
    liveFreeze->setGeometry(target);
    liveFreeze->show();
    liveFreeze->raise();

    // 兜底：正常 200~300ms 就撤了，万一新会话没起来（站点把视频挪走了），
    // 也不能让一张静止画面一直盖着正在播的网页。
    if (!liveFreezeTimer)
    {
        liveFreezeTimer = new QTimer(this);
        liveFreezeTimer->setSingleShot(true);
        connect(liveFreezeTimer, &QTimer::timeout, this, [this]() { hideLiveFreezeFrame(); });
    }
    liveFreezeTimer->start(1500);

    qDebug().noquote() << "[LIVE] 冻结帧顶住重启空窗" << frame.size() << "→" << target.size();
}

void MainWindow::hideLiveFreezeFrame()
{
    if (liveFreezeTimer)
    {
        liveFreezeTimer->stop();
    }
    if (liveFreeze && liveFreeze->isVisible())
    {
        liveFreeze->hide();
    }
}

// 增强层的目标矩形（网页控件坐标系）。
// 抓帧区域永远锁定在"视频本身那块矩形"（源像素不变），放大交给 mpv 的
// shader 在输出尺寸上做——这样 1080p 源放开到 1440p 才是真超分，
// 而不是浏览器先糊一遍、再被整体拉大。
QRect MainWindow::liveTargetDip() const
{
    if (!liveView || liveDip.isEmpty())
    {
        return liveDip;
    }

    const QRect viewRect = liveView->rect();
    if (viewRect.isEmpty() || liveDisplayMode == 0)
    {
        return liveDip;
    }

    QSize size = liveDip.size();

    if (liveDisplayMode == 1)
    {
        // 放大 1.5 倍；超出网页区域就等比收回来，别压到侧边栏上。
        size = QSize(qRound(size.width() * 1.5), qRound(size.height() * 1.5));
        if (size.width() > viewRect.width() || size.height() > viewRect.height())
        {
            size.scale(viewRect.size(), Qt::KeepAspectRatio);
        }
    }
    else
    {
        // 铺满网页区域：按视频比例放到最大，多出来的地方留黑边（mpv 自己 letterbox）。
        size.scale(viewRect.size(), Qt::KeepAspectRatio);
    }

    QRect box(QPoint(0, 0), size);
    box.moveCenter(viewRect.center());
    return box;
}

void MainWindow::setLiveDisplayMode(int mode, bool persist)
{
    liveDisplayMode = qBound(0, mode, 2);

    if (persist)
    {
        AppSettings::instance().setLiveDisplayMode(liveDisplayMode);
    }

    const QStringList names{ QStringLiteral("原位 1:1"),
                             QStringLiteral("放大 1.5 倍"),
                             QStringLiteral("铺满网页区域") };
    statusBar()->showMessage(
        QStringLiteral("画面增强显示：%1").arg(names.value(liveDisplayMode)), 4000);
}

void MainWindow::showLiveDisplayMenu(const QPoint& globalPos)
{
    QMenu menu(this);
    menu.addAction(QStringLiteral("画面增强显示方式"))->setEnabled(false);
    menu.addSeparator();

    auto* group = new QActionGroup(&menu);
    group->setExclusive(true);

    const QStringList names{ QStringLiteral("原位 1:1（只盖住视频本身）"),
                             QStringLiteral("放大 1.5 倍（居中，超出网页区域自动收回）"),
                             QStringLiteral("铺满网页区域（伪全屏）") };

    for (int i = 0; i < names.size(); ++i)
    {
        QAction* action = menu.addAction(names[i]);
        action->setCheckable(true);
        action->setChecked(i == liveDisplayMode);
        group->addAction(action);

        connect(action, &QAction::triggered, this, [this, i]()
        {
            setLiveDisplayMode(i, true);
            syncSettingsLiveDisplayMode();
        });
    }

    menu.addSeparator();
    QAction* hint = menu.addAction(QStringLiteral("放大由 shader 完成，源画面分辨率不变"));
    hint->setEnabled(false);

    menu.exec(globalPos);
}

void MainWindow::syncSettingsLiveDisplayMode()
{
    if (settingsPage)
    {
        settingsPage->syncLiveDisplayMode();
    }
}

void MainWindow::stopLiveEnhance()
{
    // 重新对齐的异步回调可能还在路上，回来时别让它再摸已经拆掉的覆盖层。
    liveRectBusy = true;
    hideLiveFreezeFrame();

    if (liveSyncTimer)
    {
        liveSyncTimer->deleteLater();
        liveSyncTimer = nullptr;
    }

    if (liveStatusTimer)
    {
        liveStatusTimer->stop();
        liveStatusTimer->deleteLater();
        liveStatusTimer = nullptr;
    }

    if (!liveOverlay)
    {
        return;
    }

    if (liveGeomListenerView && liveGeomListenerId > 0)
    {
        liveGeomListenerView->removeWebMessageListener(liveGeomListenerId);
    }
    liveGeomListenerId = 0;
    liveGeomListenerView.clear();
    liveGeomView.clear();

    liveOverlay->stopEnhance();
    liveOverlay->hide();
    liveOverlay->deleteLater();
    liveOverlay = nullptr;
    liveCrop = QRect();
    liveDip = QRect();
    liveView.clear();
    liveMainSize = QSize();
    ++liveGen;
    liveRectBusy = false;
    liveVideoGone = false;

    refreshLiveEnhanceButtons();
}

void MainWindow::refreshLiveEnhanceButtons()
{
    // 唯一真相是 liveOverlay 在不在：两个按钮都照它刷，谁点的都会同步。
    const bool on = (liveOverlay != nullptr);
    // 高画质那颗照「mpv 窗口是不是真的开着」刷，用户直接点窗体的 X 关掉也能跟上。
    const bool mpvOn = (mpvWindow != nullptr && mpvWindow->isVisible());

    if (liveEnhanceButton)
    {
        const QSignalBlocker blocker(liveEnhanceButton);
        liveEnhanceButton->setChecked(on);
        liveEnhanceButton->setText(on ? QStringLiteral("✦ 画面增强（已开）")
                                      : QStringLiteral("✦ 画面增强"));
    }

    if (mpvButton)
    {
        const QSignalBlocker blocker(mpvButton);
        mpvButton->setChecked(mpvOn);
        mpvButton->setText(mpvOn ? QStringLiteral("⛶ 高画质（已开）")
                                 : QStringLiteral("⛶ 高画质"));
    }

    // 两颗并排、宽度必须一致，而且一律按「已开」这条最长文案算：
    // 按当前文案算，开关切换时宽度会跳，工具栏跟着抖；按 sizeHint 算又会截字
    // （QSS 的 padding 是在样式应用之后才生效的，早算出来的值偏小）。
    if (mpvButton && liveEnhanceButton)
    {
        const QFontMetrics fm(liveEnhanceButton->font());
        const int textWidth = qMax(fm.horizontalAdvance(QStringLiteral("✦ 画面增强（已开）")),
                                   fm.horizontalAdvance(QStringLiteral("⛶ 高画质（已开）")));
        const int width = textWidth + 32;   // 左右 padding 各 10、边框各 1、再留 10 余量
        if (mpvButton->minimumWidth() != width)
        {
            mpvButton->setFixedWidth(width);
            liveEnhanceButton->setFixedWidth(width);
        }
    }

    if (lowerLiveButton)
    {
        const QSignalBlocker blocker(lowerLiveButton);
        lowerLiveButton->setChecked(on);
        lowerLiveButton->setText(on ? QStringLiteral("✦ 画面增强（已开）")
                                    : QStringLiteral("✦ 画面增强"));
    }
}

void MainWindow::scrollSettingsToShortcuts()
{
    if (settingsPage)
    {
        switchPage(NavSettings);
        settingsPage->scrollToShortcuts();
    }
}

void MainWindow::openSettingsShortcutEditor(const QString& id)
{
    if (settingsPage)
    {
        switchPage(NavSettings);
        settingsPage->openShortcutEditor(id);
    }
}

void MainWindow::startLiveEnhanceForTest(){
    // 等于点一次按钮：没开就开，已开就关（用来测关闭路径会不会崩）。
    toggleLiveEnhance();
}

void MainWindow::openUrlForTest(const QString& url)
{
    if (url.isEmpty())
    {
        return;
    }

    switchPage(NavHome);
    if (WebViewWidget* view = currentBrowser())
    {
        view->navigate(url);
    }
    else if (auto* created = createTab(url))
    {
        (void)created;
    }
}

// 自动化回归：开高画质静音网页 → 关高画质恢复网页声音。
// 页面里必须有一个能自动播放的 <video>（用本地 html + 本地 mp4 即可）。
void MainWindow::testMpvAudioRestore(const QString& pageUrl)
{
    openUrlForTest(pageUrl);
    if (!mpvWindow)
    {
        ensureMpvWindow();   // 只为拿到 onDismissed 回调
    }

    auto readState = [this](const QString& tag)
    {
        WebViewWidget* view = currentBrowser();
        if (!view)
        {
            return;
        }
        view->executeScript(QStringLiteral(
            "(() => {"
            "  const v = document.querySelector('video');"
            "  if (!v) return 'no-video';"
            "  return JSON.stringify({"
            "    muted: v.muted, paused: v.paused,"
            "    volume: Math.round(v.volume * 100) / 100,"
            "    t: Math.round(v.currentTime * 10) / 10,"
            "    w: v.videoWidth, h: v.videoHeight,"
            "    mutedAttr: v.hasAttribute('muted'),"
            "    src: (v.currentSrc || v.src || '').slice(-40)"
            "  });"
            "})()"),
            [tag](bool ok, const QString& r)
            {
                qInfo().noquote() << "[AUDIO-TEST]" << tag << (ok ? "" : "脚本失败") << r;
            });
    };

    // 1) 3 秒后：模拟点「高画质」时对网页做的事。
    QTimer::singleShot(3000, this, [this, readState]()
    {
        WebViewWidget* view = currentBrowser();
        if (!view)
        {
            return;
        }
        mpvOriginView = view;
        mpvOriginUrl = view->currentUrl();
        view->executeScript(QStringLiteral(
            "(() => {"
            "  document.querySelectorAll('video').forEach(v => { try { v.pause(); v.muted = true; } catch (e) {} });"
            "  return 'paused';"
            "})()"), nullptr);
        readState(QStringLiteral("接管后"));
    });

    // 2) 5.5 秒后：等于用户关掉高画质窗口（回调会调 restoreWebPlayerAudio）。
    QTimer::singleShot(5500, this, [this, readState]()
    {
        if (mpvWindow)
        {
            mpvWindow->closeAndStop();
        }
        readState(QStringLiteral("关闭即刻"));
    });

    // 3) 8 秒后：看 600ms/1600ms 两次补刀有没有把 muted 真的去掉。
    QTimer::singleShot(8000, this, [readState]()
    {
        readState(QStringLiteral("关闭后 2.5 秒"));
    });
}

// 高画质窗口的界面取证：底栏按钮是 Qt 控件，grab 抓得到（视频区是原生窗口，会是黑的）。
void MainWindow::grabMpvChromeForTest(const QString& path)
{
    if (!mpvWindow)
    {
        qDebug().noquote() << "[MPV] 抓界面图失败：高画质窗口还没建";
        return;
    }
    mpvWindow->grabChromeForTest(path);
    qDebug().noquote() << "[MPV] 抓界面图" << path;
}

bool MainWindow::dumpLiveFrameForTest(const QString& path)
{
    if (liveCrop.isEmpty())
    {
        return false;
    }

    QString error;
    const bool ok = WindowCapture::grabToPng(reinterpret_cast<HWND>(winId()), liveCrop, path, &error);
    qDebug().noquote() << "[LIVE] 抓当前增强画面" << (ok ? "成功" : "失败")
                       << path << error;

    if (liveOverlay)
    {
        const QString overlayPath = path + QStringLiteral(".overlay.png");
        liveOverlay->dumpSelfToPng(overlayPath);
    }

    return ok;
}

void MainWindow::openMpvForBilibili(WebViewWidget* view, const QString& pageUrl)
{
    if (!view || !mpvWindow)
    {
        return;
    }

    mpvWindow->show();
    mpvWindow->raise();
    mpvWindow->activateWindow();
    mpvWindow->addLog(QStringLiteral(
        "B 站视频：正在解析真实播放地址（playurl + WBI 签名，带上浏览器的登录态）…"));
    statusBar()->showMessage(QStringLiteral("正在向 B 站取播放地址…"));

    const QPointer<WebViewWidget> safeView(view);

    view->executeScript(BilibiliPlayurl::buildStartScript(),
        [this, safeView, pageUrl](bool ok, const QString&)
        {
            if (!mpvWindow || !safeView)
            {
                return;
            }
            if (!ok)
            {
                mpvWindow->addLog(QStringLiteral("页面脚本执行失败，无法解析 B 站播放地址。"));
                statusBar()->showMessage(QStringLiteral("B 站地址解析失败"), 5000);
                return;
            }

            // 脚本是异步 fetch，WebView2 不会等待 Promise，所以这里轮询状态。
            auto ticks = std::make_shared<int>(0);
            auto* timer = new QTimer(this);
            timer->setInterval(250);

            QObject::connect(timer, &QTimer::timeout, this,
                [this, safeView, pageUrl, timer, ticks]()
                {
                    if (!mpvWindow || !safeView)
                    {
                        timer->stop();
                        timer->deleteLater();
                        return;
                    }

                    if (++(*ticks) > 60)   // 15 秒
                    {
                        timer->stop();
                        timer->deleteLater();
                        mpvWindow->addLog(QStringLiteral("解析 B 站播放地址超时（15 秒）。"));
                        statusBar()->showMessage(QStringLiteral("解析 B 站地址超时"), 5000);
                        return;
                    }

                    safeView->executeScript(BilibiliPlayurl::buildPollScript(),
                        [this, safeView, pageUrl, timer](bool pollOk, const QString& raw)
                        {
                            const QJsonObject wrapper =
                                QJsonDocument::fromJson(raw.toUtf8()).object();
                            const QString state = wrapper.value(QStringLiteral("state")).toString();

                            if (state == QStringLiteral("running") ||
                                state == QStringLiteral("none"))
                            {
                                return;
                            }

                            timer->stop();
                            timer->deleteLater();

                            if (!mpvWindow)
                            {
                                return;
                            }

                            const BilibiliPlayurl::Media media =
                                BilibiliPlayurl::parseResult(pollOk, raw);

                            if (!media.ok)
                            {
                                mpvWindow->addLog(QStringLiteral("取 B 站播放地址失败：%1")
                                    .arg(media.reason.isEmpty()
                                             ? QStringLiteral("未知原因")
                                             : media.reason));
                                mpvWindow->addLog(QStringLiteral("接口原始返回：%1")
                                    .arg(raw.left(400)));
                                statusBar()->showMessage(QStringLiteral("B 站地址解析失败"), 6000);
                                return;
                            }

                            const QString caption = media.qualityName.isEmpty()
                                ? media.title
                                : QStringLiteral("%1 · %2 · %3×%4")
                                      .arg(media.title, media.qualityName)
                                      .arg(media.width).arg(media.height);

                            mpvWindow->addLog(QStringLiteral(
                                "已拿到 DASH 流：%1×%2 %3fps%4%5%6")
                                    .arg(media.width).arg(media.height)
                                    .arg(media.fps, 0, 'f', 0)
                                    .arg(media.qualityName.isEmpty()
                                             ? QString()
                                             : QStringLiteral(" · ") + media.qualityName)
                                    .arg(media.codec.isEmpty()
                                             ? QString()
                                             : QStringLiteral(" · ") + media.codec)
                                    .arg(media.bandwidth > 0
                                             ? QStringLiteral(" · %1 Mbps")
                                                   .arg(media.bandwidth / 1000000.0, 0, 'f', 1)
                                             : QStringLiteral(" · 码率未知")));

                            if (!media.qualityNames.isEmpty())
                            {
                                mpvWindow->addLog(QStringLiteral("这个视频可选的画质：%1")
                                    .arg(media.qualityNames.join(QStringLiteral(" / "))));
                            }

                            if (media.audioUrls.isEmpty())
                            {
                                mpvWindow->addLog(QStringLiteral(
                                    "注意：这次没有解析到独立音轨，可能只有画面没有声音。"));
                            }
                            else if (media.audioUrls.size() > 1)
                            {
                                mpvWindow->addLog(QStringLiteral(
                                    "音轨候选 %1 条（含 CDN 备用节点）")
                                        .arg(media.audioUrls.size()));
                            }

                            // Cookie 有的是 HttpOnly，页面 JS 读不到，从 WebView2 取。
                            const QPointer<WebViewWidget> cookieView = safeView;
                            safeView->fetchCookieHeader(
                                QStringLiteral("https://www.bilibili.com"),
                                [this, cookieView, media, caption](const QString& cookie)
                                {
                                    if (!mpvWindow)
                                    {
                                        return;
                                    }

                                    if (cookie.isEmpty())
                                    {
                                        mpvWindow->addLog(QStringLiteral(
                                            "没取到 B 站 Cookie，将只用 Referer 访问 CDN"
                                            "（低码率通常也能播，4K/HDR 可能失败）。"));
                                    }

                                    mpvWindow->playSource(
                                        media.videoUrl,
                                        QStringLiteral("https://www.bilibili.com/"),
                                        caption,
                                        media.audioUrls.join(QLatin1Char('|')),
                                        cookie,
                                        media.videoUrls.join(QLatin1Char('|')));

                                    statusBar()->showMessage(
                                        QStringLiteral("已把 B 站视频交给 mpv"), 4000);
                                });
                        });
                });

            timer->start();
        });
}

void MainWindow::openMpvForBilibiliLive(WebViewWidget* view, const QString& pageUrl)
{
    Q_UNUSED(pageUrl);

    if (!view || !mpvWindow)
    {
        return;
    }

    mpvWindow->show();
    mpvWindow->raise();
    mpvWindow->activateWindow();
    mpvWindow->addLog(QStringLiteral(
        "B 站直播：正在解析直播间地址（getRoomPlayInfo，带上浏览器的登录态）…"));
    statusBar()->showMessage(QStringLiteral("正在向 B 站取直播地址…"));

    const QPointer<WebViewWidget> safeView(view);

    view->executeScript(BilibiliLive::buildStartScript(),
        [this, safeView](bool ok, const QString&)
        {
            if (!mpvWindow || !safeView)
            {
                return;
            }
            if (!ok)
            {
                mpvWindow->addLog(QStringLiteral("页面脚本执行失败，无法解析直播间地址。"));
                statusBar()->showMessage(QStringLiteral("直播间地址解析失败"), 5000);
                return;
            }

            auto ticks = std::make_shared<int>(0);
            auto* timer = new QTimer(this);
            timer->setInterval(250);

            QObject::connect(timer, &QTimer::timeout, this,
                [this, safeView, timer, ticks]()
                {
                    if (!mpvWindow || !safeView)
                    {
                        timer->stop();
                        timer->deleteLater();
                        return;
                    }

                    if (++(*ticks) > 60)   // 15 秒
                    {
                        timer->stop();
                        timer->deleteLater();
                        mpvWindow->addLog(QStringLiteral("解析直播地址超时（15 秒）。"));
                        statusBar()->showMessage(QStringLiteral("解析直播地址超时"), 5000);
                        return;
                    }

                    safeView->executeScript(BilibiliLive::buildPollScript(),
                        [this, safeView, timer](bool pollOk, const QString& raw)
                        {
                            const QJsonObject wrapper =
                                QJsonDocument::fromJson(raw.toUtf8()).object();
                            const QString state = wrapper.value(QStringLiteral("state")).toString();

                            if (state == QStringLiteral("running") ||
                                state == QStringLiteral("none"))
                            {
                                return;
                            }

                            timer->stop();
                            timer->deleteLater();

                            if (!mpvWindow)
                            {
                                return;
                            }

                            const BilibiliLive::Stream stream =
                                BilibiliLive::parseResult(pollOk, raw);

                            if (!stream.ok)
                            {
                                mpvWindow->addLog(QStringLiteral("取直播地址失败：%1")
                                    .arg(stream.reason.isEmpty()
                                             ? QStringLiteral("未知原因")
                                             : stream.reason));
                                mpvWindow->addLog(QStringLiteral("接口原始返回：%1")
                                    .arg(raw.left(400)));
                                statusBar()->showMessage(QStringLiteral("直播地址解析失败"), 6000);
                                return;
                            }

                            const QString qualityName = BilibiliLive::qualityName(stream.qn);
                            const QString caption = QStringLiteral("%1 · 直播%2 · %3")
                                .arg(stream.title.isEmpty()
                                         ? QStringLiteral("B 站直播")
                                         : stream.title,
                                     qualityName.isEmpty()
                                         ? QString()
                                         : QStringLiteral(" ") + qualityName,
                                     stream.format.isEmpty()
                                         ? QStringLiteral("http")
                                         : stream.format);

                            mpvWindow->addLog(QStringLiteral("已拿到直播流：%1 · qn=%2 · 候选 %3 条")
                                .arg(stream.format.isEmpty() ? QStringLiteral("未知格式")
                                                             : stream.format)
                                .arg(stream.qn)
                                .arg(stream.urls.size()));

                            // http-flv 画面和声音在一路，不需要外挂音轨。
                            safeView->fetchCookieHeader(
                                QStringLiteral("https://live.bilibili.com"),
                                [this, stream, caption](const QString& cookie)
                                {
                                    if (!mpvWindow)
                                    {
                                        return;
                                    }

                                    mpvWindow->playSource(
                                        stream.urls.first(),
                                        QStringLiteral("https://live.bilibili.com/"),
                                        caption,
                                        QString(),
                                        cookie);

                                    statusBar()->showMessage(
                                        QStringLiteral("已把直播交给 mpv"), 4000);
                                });
                        });
                });

            timer->start();
        });
}

void MainWindow::openMpvForCurrentVideo()
{
    ensureMpvWindow();

    WebViewWidget* view = currentBrowser();
    if (!view)
    {
        QMessageBox::information(this,
            QStringLiteral("高画质播放"),
            QStringLiteral("当前没有打开的网页标签。\n\n"
                           "先在首页打开一个视频页面，再点「⛶ 高画质」。"));
        return;
    }

    const QString pageUrl = view->currentUrl();

    // 记下被接管的标签页和地址：关掉高画质时要把它还回来（只还原这一个）。
    mpvOriginView = view;
    mpvOriginUrl = pageUrl;

    // 高画质接管画面：先把「✦ 画面增强」关掉。两套同时开着时，
    // 一个在抓窗口重画、一个在播直链，屏幕上是两份一样的画面，GPU 也是双份开销。
    if (liveOverlay)
    {
        stopLiveEnhance();
        if (liveEnhanceButton)
        {
            liveEnhanceButton->setChecked(false);
        }
        statusBar()->showMessage(
            QStringLiteral("已关闭「画面增强」，改由高画质窗口接管"), 4000);
    }

    // 网页播放器先暂停：否则网页和 mpv 会同时出声。
    view->executeScript(QStringLiteral(
        "(() => {"
        "  document.querySelectorAll('video').forEach(v => { try { v.pause(); v.muted = true; } catch (e) {} });"
        "  return 'paused';"
        "})()"), nullptr);

    // B 站这类站点在换源/切码率后会自己把 video 再起播一次，导致"网页里的视频又出来了"。
    // 补两次暂停+静音（暂停只管一次是不够的）。
    for (int delay : {700, 1800})
    {
        const QPointer<WebViewWidget> guard(view);
        QTimer::singleShot(delay, this, [guard]()
            {
                if (!guard)
                {
                    return;
                }
                guard->executeScript(QStringLiteral(
                    "(() => {"
                    "  document.querySelectorAll('video').forEach(v => {"
                    "    try { v.pause(); v.muted = true; } catch (e) {}"
                    "  });"
                    "  return 'paused';"
                    "})()"), nullptr);
            });
    }

    // B 站：<video>.currentSrc 是 blob:（MSE 分片），必须先换成 playurl
    // 给出的真实 DASH 地址，才能交给 mpv。
    if (BilibiliPlayurl::isVideoPage(pageUrl))
    {
        openMpvForBilibili(view, pageUrl);
        return;
    }

    // B 站直播：同样不是直链，用 getRoomPlayInfo 换 http-flv 再交给 mpv。
    if (BilibiliLive::isLivePage(pageUrl))
    {
        openMpvForBilibiliLive(view, pageUrl);
        return;
    }

    // 取页面里的候选地址：
    //   1) <video> 的 currentSrc / src（currentSrc 才是真正在播的地址）
    //   2) <source> 子标签（有些站点 src 是空的，只挂 source）
    //   3) data-src 这类懒加载属性
    //   4) performance 资源里最近出现过的 .m3u8 / .mp4 / .flv
    //      ——大量中小站点（含部分海外站）其实是直链，只是没写进 video.src。
    const QString script = QStringLiteral(
        "(() => {"
        "  const v = document.querySelector('video');"
        "  const list = [];"
        "  const push = u => { if (u && typeof u === 'string' && list.indexOf(u) < 0) list.push(u); };"
        "  if (v) {"
        "    push(v.currentSrc); push(v.src);"
        "    try { v.querySelectorAll('source').forEach(s => { push(s.src); push(s.getAttribute('src')); }); } catch (e) {}"
        "    try { ['data-src','data-url','data-video','data-mp4'].forEach(k => push(v.getAttribute(k))); } catch (e) {}"
        "  }"
        "  try {"
        "    performance.getEntriesByType('resource').slice(-400).forEach(e => {"
        "      const n = e.name || '';"
        "      if (!/^blob:/i.test(n) && /\\.(m3u8|mp4|flv)(\\?|$)/i.test(n)) push(n);"
        "    });"
        "  } catch (e) {}"
        "  return {"
        "    src: v ? (v.currentSrc || v.src || '') : '',"
        "    page: location.href,"
        "    title: document.title || '',"
        "    w: v ? v.videoWidth : 0,"
        "    h: v ? v.videoHeight : 0,"
        "    list: list"
        "  };"
        "})()");

    view->executeScript(script,
        [this, pageUrl](bool ok, const QString& raw)
        {
            if (!mpvWindow)
            {
                return;
            }

            // ExecuteScript 返回的是返回值的 JSON 序列化；
            // 个别情况下会再包一层字符串字面量，两种都兼容。
            QJsonObject obj = QJsonDocument::fromJson(raw.toUtf8()).object();
            if (obj.isEmpty())
            {
                QString inner = raw.trimmed();
                if (inner.startsWith(QLatin1Char('"')) && inner.endsWith(QLatin1Char('"')))
                {
                    inner = inner.mid(1, inner.size() - 2);
                    inner.replace(QStringLiteral("\\\""), QStringLiteral("\""));
                    inner.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
                    obj = QJsonDocument::fromJson(inner.toUtf8()).object();
                }
            }

            QString src = obj.value(QStringLiteral("src")).toString();
            const QString title = obj.value(QStringLiteral("title")).toString();
            const int width = obj.value(QStringLiteral("w")).toInt();
            const int height = obj.value(QStringLiteral("h")).toInt();

            // 候选地址池：video.src 是 blob: 时，改成性能条目里抓到的直链。
            QStringList candidates;
            for (const QJsonValue& value : obj.value(QStringLiteral("list")).toArray())
            {
                const QString item = value.toString();
                if (!item.isEmpty() &&
                    !item.startsWith(QStringLiteral("blob:"), Qt::CaseInsensitive) &&
                    !candidates.contains(item))
                {
                    candidates << item;
                }
            }

            const bool srcIsBlob = src.startsWith(QStringLiteral("blob:"), Qt::CaseInsensitive);
            if (srcIsBlob || src.isEmpty())
            {
                if (!candidates.isEmpty())
                {
                    mpvWindow->addLog(QStringLiteral(
                        "网页用的是 blob: 流，但页面里找到了 %1 条直链，交给 mpv 试播。")
                                          .arg(candidates.size()));
                    src = candidates.takeFirst();
                }
                else
                {
                    src.clear();
                }
            }

            mpvWindow->show();
            mpvWindow->raise();
            mpvWindow->activateWindow();

            if (!ok || src.isEmpty())
            {
                // 按站点给准确原因，而不是笼统的"没找到 video"。
                const QString host = QUrl(pageUrl).host().toLower();
                QString why;

                if (host.contains(QStringLiteral("youtube")) ||
                    host.contains(QStringLiteral("googlevideo")))
                {
                    why = QStringLiteral(
                        "YouTube 用 MSE 分片播放，正片还带 Widevine DRM——"
                        "WebView2 里没有 Widevine 模块，mpv 也拿不到可播的直链。\n"
                        "这一站只能继续用网页播放器。");
                }
                else if (host.contains(QStringLiteral("douyin")) ||
                         host.contains(QStringLiteral("iesdouyin")) ||
                         host.contains(QStringLiteral("kuaishou")))
                {
                    why = QStringLiteral(
                        "抖音/快手网页版是 MSE + 强签名播放，CDN 也不给 CORS：\n"
                        "· 「高画质」拿不到直链；\n"
                        "· 「AI 实时增强」抓帧时 canvas 会被标记 taint，取不到画面。\n"
                        "这两项在这类站点上都不成立，只能看网页原画质。");
                }
                else if (host.contains(QStringLiteral("iqiyi")) ||
                         host.contains(QStringLiteral("v.qq.com")) ||
                         host.contains(QStringLiteral("qq.com")) ||
                         host.contains(QStringLiteral("youku")) ||
                         host.contains(QStringLiteral("mgtv")) ||
                         host.contains(QStringLiteral("netflix")))
                {
                    why = QStringLiteral(
                        "这个站点用的是 Widevine DRM 加密流，WebView2 和 mpv 都无法解码，"
                        "只能用它自己的播放器（且画质受网页限制）。");
                }
                else
                {
                    why = QStringLiteral(
                        "这个页面里没有找到能交给 mpv 的直链（只有 blob: 或压根没有 <video>）。\n"
                        "可以点「打开文件」，或把视频直链粘到上面的输入框里。");
                }

                mpvWindow->addLog(why);
                statusBar()->showMessage(QStringLiteral("这个页面无法交给 mpv"), 6000);
                return;
            }

            const QString caption = width > 0 && height > 0
                ? QStringLiteral("%1 · %2×%3").arg(title.isEmpty() ? src : title)
                      .arg(width).arg(height)
                : (title.isEmpty() ? src : title);

            mpvWindow->playSource(src, pageUrl, caption);
            statusBar()->showMessage(QStringLiteral("已交给 mpv 播放"), 4000);
        });
}

void MainWindow::runLiveFrameProbeOnCurrentTab()
{
    WebViewWidget* view = currentBrowser();

    if (!view)
    {
        QMessageBox::information(this,
            QStringLiteral("实时取帧实验"),
            QStringLiteral("当前没有打开的网页标签。\n\n"
                           "请先打开一个正在播放视频的页面，再按 Ctrl+Shift+P。"));
        return;
    }

    view->runLiveFrameProbe(
        [this](bool ok, const QString& payload)
        {
            if (!ok)
            {
                QMessageBox::warning(this,
                    QStringLiteral("实时取帧实验失败"),
                    payload);
                return;
            }

            // 把测量结果整理成可读文本。
            const QJsonDocument doc = QJsonDocument::fromJson(payload.toUtf8());
            const QJsonObject obj = doc.object();

            auto statLine = [&obj](const QString& key) -> QString
            {
                const QJsonObject s = obj.value(key).toObject();
                if (s.isEmpty())
                {
                    return QStringLiteral("    （无数据）");
                }
                return QStringLiteral("    平均 %1 ms  中位 %2 ms  P90 %3 ms  最小 %4 ms  最大 %5 ms")
                    .arg(s.value(QStringLiteral("avg")).toDouble(), 0, 'f', 2)
                    .arg(s.value(QStringLiteral("p50")).toDouble(), 0, 'f', 2)
                    .arg(s.value(QStringLiteral("p90")).toDouble(), 0, 'f', 2)
                    .arg(s.value(QStringLiteral("min")).toDouble(), 0, 'f', 2)
                    .arg(s.value(QStringLiteral("max")).toDouble(), 0, 'f', 2);
            };

            QString text;
            text += QStringLiteral("取帧方式：%1\n")
                .arg(obj.value(QStringLiteral("mode")).toString());
            text += QStringLiteral("支持 requestVideoFrameCallback：%1\n")
                .arg(obj.value(QStringLiteral("hasRVFC")).toBool()
                         ? QStringLiteral("是") : QStringLiteral("否"));
            text += QStringLiteral("视频分辨率：%1 × %2\n")
                .arg(obj.value(QStringLiteral("width")).toInt())
                .arg(obj.value(QStringLiteral("height")).toInt());
            text += QStringLiteral("每帧原始字节数：%1 KB（RGBA）\n")
                .arg(obj.value(QStringLiteral("bytesPerFrame")).toInt() / 1024);
            text += QStringLiteral("实测视频帧率：%1 fps\n")
                .arg(obj.value(QStringLiteral("estimatedFps")).toDouble(), 0, 'f', 2);
            text += QStringLiteral("采样帧数：%1\n\n")
                .arg(obj.value(QStringLiteral("samples")).toInt());

            text += QStringLiteral("【总耗时】（读出一帧的总时间）\n");
            text += statLine(QStringLiteral("total")) + QStringLiteral("\n\n");

            text += QStringLiteral("【drawImage】\n");
            text += statLine(QStringLiteral("draw")) + QStringLiteral("\n\n");

            text += QStringLiteral("【getImageData】\n");
            text += statLine(QStringLiteral("read")) + QStringLiteral("\n\n");

            const QJsonArray checksums = obj.value(QStringLiteral("checksums")).toArray();
            QStringList cs;
            for (const auto& v : checksums)
            {
                cs << QString::number(v.toInt());
            }
            text += QStringLiteral("前 5 帧采样校验和：%1\n")
                .arg(cs.join(QStringLiteral(", ")));
            text += QStringLiteral("（校验和不同说明确实读到了不同的帧）");

            QMessageBox box(QMessageBox::Information,
                            QStringLiteral("实时取帧实验"),
                            text,
                            QMessageBox::Ok,
                            this);
            box.setTextInteractionFlags(Qt::TextSelectableByMouse);
            box.exec();
        });
}

// 视频元素状态诊断（开发期工具）。
// 只读取 <video> 的基础属性，不做任何取帧，用来确认
// requestVideoFrameCallback 为什么一次都没触发。
void MainWindow::runVideoDiagnosticOnCurrentTab()
{
    WebViewWidget* view = currentBrowser();

    if (!view)
    {
        QMessageBox::information(this,
            QStringLiteral("视频元素诊断"),
            QStringLiteral("当前没有打开的网页标签。"));
        return;
    }

    const QString script = QStringLiteral(R"JS(
(() => {
    const videos = Array.from(document.querySelectorAll("video"));
    const list = videos.map((v, i) => ({
        index: i,
        src: (v.currentSrc || v.src || "").slice(0, 120),
        videoWidth: v.videoWidth,
        videoHeight: v.videoHeight,
        readyState: v.readyState,
        paused: v.paused,
        ended: v.ended,
        muted: v.muted,
        autoplay: v.autoplay,
        hidden: v.hidden,
        display: getComputedStyle(v).display,
        visibility: getComputedStyle(v).visibility,
        hasRVFC: typeof v.requestVideoFrameCallback === "function",
        currentTime: v.currentTime,
        duration: v.duration,
        error: v.error ? v.error.code : null
    }));
    const overlay = document.getElementById("__mhEnhancedOverlay");
    return JSON.stringify({
        videoCount: videos.length,
        visibilityState: document.visibilityState,
        hidden: document.hidden,
        hasRVFCOnProto: typeof HTMLVideoElement.prototype.requestVideoFrameCallback === "function",
        hasOffscreen: typeof OffscreenCanvas === "function",
        overlayExists: !!overlay,
        overlaySize: overlay ? overlay.width + "x" + overlay.height : "",
        overlayDisplay: overlay ? getComputedStyle(overlay).display : "",
        overlayVisible: overlay ? (overlay.getBoundingClientRect().width + "x" + overlay.getBoundingClientRect().height) : "",
        hasGrab: typeof window.__mhGrab === "object" && window.__mhGrab !== null,
        ua: navigator.userAgent.slice(0, 80),
        videos: list
    });
})()
)JS");

    view->executeScript(
        script,
        [this](bool ok, const QString& payload)
        {
            if (!ok || payload.isEmpty())
            {
                QMessageBox::warning(this,
                    QStringLiteral("视频元素诊断失败"),
                    QStringLiteral("脚本执行失败。"));
                return;
            }

            // ExecuteScript 回传的是「JSON 字符串的 JSON」，先还原成真 JSON。
            // 注意 QJsonDocument 没有 isString()/string()（那是 QJsonValue 的），
            // 所以用 QJsonValue 解析后再取字符串。
            QString inner = payload.trimmed();
            if (inner.startsWith(QLatin1Char('"')))
            {
                const QJsonValue quotedValue = QJsonValue::fromJson(inner.toUtf8());
                if (quotedValue.isString())
                {
                    inner = quotedValue.toString();
                }
            }

            const QJsonDocument doc = QJsonDocument::fromJson(inner.toUtf8());
            const QJsonObject root = doc.object();

            QString text;
            text += QStringLiteral("video 元素个数：%1\n")
                .arg(root.value(QStringLiteral("videoCount")).toInt());
            text += QStringLiteral("document.visibilityState：%1（hidden=%2）\n")
                .arg(root.value(QStringLiteral("visibilityState")).toString())
                .arg(root.value(QStringLiteral("hidden")).toBool()
                         ? QStringLiteral("true") : QStringLiteral("false"));
            text += QStringLiteral("原型上有 requestVideoFrameCallback：%1\n")
                .arg(root.value(QStringLiteral("hasRVFCOnProto")).toBool()
                         ? QStringLiteral("是") : QStringLiteral("否"));
            text += QStringLiteral("有 OffscreenCanvas：%1\n")
                .arg(root.value(QStringLiteral("hasOffscreen")).toBool()
                         ? QStringLiteral("是") : QStringLiteral("否"));
            text += QStringLiteral("取帧脚本已注入：%1\n")
                .arg(root.value(QStringLiteral("hasGrab")).toBool()
                         ? QStringLiteral("是") : QStringLiteral("否"));
            text += QStringLiteral("增强叠加层：存在=%1  尺寸=%2  显示=%3  可见=%4\n")
                .arg(root.value(QStringLiteral("overlayExists")).toBool()
                         ? QStringLiteral("是") : QStringLiteral("否"))
                .arg(root.value(QStringLiteral("overlaySize")).toString())
                .arg(root.value(QStringLiteral("overlayDisplay")).toString())
                .arg(root.value(QStringLiteral("overlayVisible")).toString());
            text += QStringLiteral("UA：%1\n\n")
                .arg(root.value(QStringLiteral("ua")).toString());

            const QJsonArray videos = root.value(QStringLiteral("videos")).toArray();
            for (const auto& item : videos)
            {
                const QJsonObject v = item.toObject();
                text += QStringLiteral("【video #%1】\n").arg(v.value(QStringLiteral("index")).toInt());
                text += QStringLiteral("  尺寸：%1 × %2\n")
                    .arg(v.value(QStringLiteral("videoWidth")).toInt())
                    .arg(v.value(QStringLiteral("videoHeight")).toInt());
                text += QStringLiteral("  readyState：%1（4 表示可播放）\n")
                    .arg(v.value(QStringLiteral("readyState")).toInt());
                text += QStringLiteral("  paused：%1   ended：%2   muted：%3   autoplay：%4\n")
                    .arg(v.value(QStringLiteral("paused")).toBool() ? QStringLiteral("是") : QStringLiteral("否"))
                    .arg(v.value(QStringLiteral("ended")).toBool() ? QStringLiteral("是") : QStringLiteral("否"))
                    .arg(v.value(QStringLiteral("muted")).toBool() ? QStringLiteral("是") : QStringLiteral("否"))
                    .arg(v.value(QStringLiteral("autoplay")).toBool() ? QStringLiteral("是") : QStringLiteral("否"));
                text += QStringLiteral("  display：%1   visibility：%2\n")
                    .arg(v.value(QStringLiteral("display")).toString())
                    .arg(v.value(QStringLiteral("visibility")).toString());
                text += QStringLiteral("  元素上有 requestVideoFrameCallback：%1\n")
                    .arg(v.value(QStringLiteral("hasRVFC")).toBool()
                             ? QStringLiteral("是") : QStringLiteral("否"));
                text += QStringLiteral("  currentTime：%1   时长：%2\n")
                    .arg(v.value(QStringLiteral("currentTime")).toDouble(), 0, 'f', 2)
                    .arg(v.value(QStringLiteral("duration")).toDouble(), 0, 'f', 2);
                text += QStringLiteral("  源：%1\n")
                    .arg(v.value(QStringLiteral("src")).toString());
                if (!v.value(QStringLiteral("error")).isNull())
                {
                    text += QStringLiteral("  错误码：%1\n")
                        .arg(v.value(QStringLiteral("error")).toInt());
                }
                text += QStringLiteral("\n");
            }

            QMessageBox box(QMessageBox::Information,
                            QStringLiteral("视频元素诊断"),
                            text,
                            QMessageBox::Ok,
                            this);
            box.setTextInteractionFlags(Qt::TextSelectableByMouse);
            box.exec();
        });
}

// 同步取帧测试（开发期工具）。
// 不注册 requestVideoFrameCallback，直接在脚本里连续抓 20 帧，
// 每帧之间用 Promise 等待下一帧（requestAnimationFrame + 视频时间前进），
// 用来验证「同一帧能不能被稳定读出来」以及耗时底线。
void MainWindow::runSyncGrabTestOnCurrentTab()
{
    WebViewWidget* view = currentBrowser();

    if (!view)
    {
        QMessageBox::information(this,
            QStringLiteral("同步取帧测试"),
            QStringLiteral("当前没有打开的网页标签。"));
        return;
    }

    const QString script = QStringLiteral(R"JS(
(() => {
    try {
        const videos = Array.from(document.querySelectorAll("video"));
        const video = videos.find(v => !v.paused && v.videoWidth > 0) || videos[0];
        if (!video || video.videoWidth === 0) {
            return JSON.stringify({ ok: false, reason: "没有可用的 video 元素", count: videos.length });
        }

        const w = video.videoWidth;
        const h = video.videoHeight;
        let canvas;
        try {
            canvas = new OffscreenCanvas(w, h);
        } catch (e1) {
            canvas = document.createElement("canvas");
            canvas.width = w;
            canvas.height = h;
        }
        const ctx = canvas.getContext("2d", { alpha: false, willReadFrequently: true });
        if (!ctx) {
            return JSON.stringify({ ok: false, reason: "拿不到 2d context" });
        }

        const totals = [];
        const draws = [];
        const reads = [];
        const checksums = [];
        const times = [];

        const startTime = video.currentTime;
        const t0 = performance.now();

        for (let i = 0; i < 20; i++) {
            const a = performance.now();
            ctx.drawImage(video, 0, 0, w, h);
            const b = performance.now();
            const data = ctx.getImageData(0, 0, w, h);
            const c = performance.now();

            let sum = 0;
            const total = w * h;
            const step = Math.max(1, Math.floor(total / 500));
            for (let p = 0; p < total; p += step) {
                const q = p * 4;
                sum = (sum + data.data[q] + data.data[q + 1] + data.data[q + 2]) % 65536;
            }

            draws.push(b - a);
            reads.push(c - b);
            totals.push(performance.now() - a);
            checksums.push(sum);
            times.push(video.currentTime);
        }

        function stat(arr) {
            const s = arr.slice().sort((x, y) => x - y);
            let sum = 0;
            for (const v of s) sum += v;
            return {
                avg: sum / s.length,
                p50: s[Math.floor(s.length / 2)],
                min: s[0],
                max: s[s.length - 1]
            };
        }

        return JSON.stringify({
            ok: true,
            width: w,
            height: h,
            bytesPerFrame: w * h * 4,
            videoTimeStart: startTime,
            videoTimeEnd: video.currentTime,
            wallMs: performance.now() - t0,
            total: stat(totals),
            draw: stat(draws),
            read: stat(reads),
            checksums: checksums,
            mediaTimes: times,
            usedOffscreen: typeof OffscreenCanvas === "function"
        });
    } catch (e) {
        return JSON.stringify({ ok: false, reason: "异常: " + String(e) + " @ " + (e.stack || "") });
    }
})()
)JS");

    view->executeScript(
        script,
        [this](bool ok, const QString& payload)
        {
            if (!ok || payload.isEmpty())
            {
                QMessageBox::warning(this,
                    QStringLiteral("同步取帧测试失败"),
                    QStringLiteral("脚本执行失败。"));
                return;
            }

            QString inner = payload.trimmed();
            const QString rawForDebug = payload.left(400);
            if (inner.startsWith(QLatin1Char('"')))
            {
                const QJsonValue quotedValue = QJsonValue::fromJson(inner.toUtf8());
                if (quotedValue.isString())
                {
                    inner = quotedValue.toString();
                }
            }

            const QJsonDocument doc = QJsonDocument::fromJson(inner.toUtf8());
            const QJsonObject root = doc.object();

            QString text;
            if (!root.value(QStringLiteral("ok")).toBool())
            {
                text = QStringLiteral("失败：%1\n\n原始返回：\n%2")
                    .arg(root.value(QStringLiteral("reason")).toString(), rawForDebug);
            }
            else
            {
                auto statLine = [&root](const QString& key) -> QString
                {
                    const QJsonObject s = root.value(key).toObject();
                    return QStringLiteral("平均 %1 ms  中位 %2 ms  最小 %3 ms  最大 %4 ms")
                        .arg(s.value(QStringLiteral("avg")).toDouble(), 0, 'f', 2)
                        .arg(s.value(QStringLiteral("p50")).toDouble(), 0, 'f', 2)
                        .arg(s.value(QStringLiteral("min")).toDouble(), 0, 'f', 2)
                        .arg(s.value(QStringLiteral("max")).toDouble(), 0, 'f', 2);
                };

                text += QStringLiteral("分辨率：%1 × %2（每帧 %3 KB RGBA）\n")
                    .arg(root.value(QStringLiteral("width")).toInt())
                    .arg(root.value(QStringLiteral("height")).toInt())
                    .arg(root.value(QStringLiteral("bytesPerFrame")).toInt() / 1024);
                text += QStringLiteral("视频时间：%1 → %2 秒\n")
                    .arg(root.value(QStringLiteral("videoTimeStart")).toDouble(), 0, 'f', 2)
                    .arg(root.value(QStringLiteral("videoTimeEnd")).toDouble(), 0, 'f', 2);
                text += QStringLiteral("墙钟耗时：%1 ms\n\n")
                    .arg(root.value(QStringLiteral("wallMs")).toDouble(), 0, 'f', 0);

                text += QStringLiteral("【单帧总耗时】\n  ") + statLine(QStringLiteral("total")) + QStringLiteral("\n");
                text += QStringLiteral("【drawImage】\n  ") + statLine(QStringLiteral("draw")) + QStringLiteral("\n");
                text += QStringLiteral("【getImageData】\n  ") + statLine(QStringLiteral("read")) + QStringLiteral("\n\n");

                const QJsonArray cs = root.value(QStringLiteral("checksums")).toArray();
                QStringList parts;
                for (int i = 0; i < cs.size(); ++i)
                {
                    parts << QString::number(cs.at(i).toInt());
                }
                text += QStringLiteral("20 次采样的校验和：\n%1\n\n（连续两次 96000 是同一帧，不同值说明读到了新帧）")
                    .arg(parts.join(QStringLiteral(", ")));
            }

            QMessageBox box(QMessageBox::Information,
                            QStringLiteral("同步取帧测试"),
                            text,
                            QMessageBox::Ok,
                            this);
            box.setTextInteractionFlags(Qt::TextSelectableByMouse);
            box.exec();
        });
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    // 本窗口尺寸变了：重算下方面板该显示"按钮 + 说明"还是"只显示按钮"。
    // 这里必须延后一拍：Resize 事件到达时布局还没重排，当下量到的高度是旧的。
    if (event->type() == QEvent::Resize && watched == this)
    {
        QTimer::singleShot(0, this, [this]()
        {
            updateLowerPanelLayout(true);

            // WebView2 是原生子窗口，Qt 缩放窗口时它不会自己跟着缩。
            // 不补这一下，网页会保持放之前的尺寸、盖住下面的「使用说明 / 按钮行」，
            // 看起来就是"下方空间不够、内容被挤没了"。
            // 分两拍补：0ms 时布局刚算完，50ms 时 WebView2 那边也已按新尺寸稳定，
            // 只补一次实测偶尔会留下旧的 bounds（底部露出一截网页把面板盖住）。
            auto syncAll = [this]()
            {
                if (!tabStack)
                {
                    return;
                }
                for (int i = 0; i < tabStack->count(); ++i)
                {
                    // WebViewWidget 没有 Q_OBJECT（原生子窗口包装类，不走信号槽），
                    // 不能用 qobject_cast；tabStack 里放的就是它，直接转。
                    if (QWidget* w = tabStack->widget(i))
                    {
                        static_cast<WebViewWidget*>(w)->updateBounds();
                    }
                }
            };
            syncAll();
            QTimer::singleShot(50, this, syncAll);
        });
        return QMainWindow::eventFilter(watched, event);
    }

    // 只关心键盘按下。
    if (event->type() != QEvent::KeyPress)
    {
        return QMainWindow::eventFilter(watched, event);
    }

    // 判断这个按键是否属于本窗口：
    //
    // 注意不能用 QApplication::focusWidget()。焦点落在 WebView2 这类
    // 原生子窗口里时 Qt 根本没有 focusWidget，F11 / Ctrl+T 就漏掉了。
    // 改用 activeWindow()：只要当前活动窗口是本 MainWindow 就处理。
    // 这样弹出对话框（文件选择框、消息框）时活动窗口不是本窗口，
    // 按键不会被抢走。
    if (QApplication::activeWindow() != this)
    {
        return QMainWindow::eventFilter(watched, event);
    }

    auto* keyEvent = static_cast<QKeyEvent*>(event);
    if (handleGlobalShortcut(keyEvent))
    {
        return true;
    }

    return QMainWindow::eventFilter(watched, event);
}

// ============================================================
// 视频全屏
// ============================================================
//
// 实现要点：
// 1. 进入前保存窗口几何和侧栏/工具栏的可见性，退出时原样恢复；
// 2. 去掉边框后把窗口显式铺满整块屏幕，同时隐藏所有应用 UI；
// 3. WebView2 是原生子窗口，控件隐藏后必须重新 put_Bounds，
//    否则它不会自动铺满（Qt 布局不会推动原生子窗口）。
namespace
{
    // 视频全屏时窗口应铺满的那块屏幕。
    // 优先用窗口当前所在的屏幕，取不到再退回主屏。
    QRect screenGeometryFor(QWidget* widget)
    {
        if (widget)
        {
            if (QScreen* screen = widget->screen())
            {
                return screen->geometry();
            }
        }

        if (QScreen* primary = QGuiApplication::primaryScreen())
        {
            return primary->geometry();
        }

        return QRect(0, 0, 1920, 1080);
    }
}

void MainWindow::setVideoFullscreen(bool fullscreen)
{
    if (videoFullscreen == fullscreen)
    {
        return;
    }

    WebViewWidget* view = currentBrowser();

    if (fullscreen)
    {
        savedWindowGeometry = saveGeometry();
        savedSidebarVisible = sidebarWidget ? sidebarWidget->isVisible() : true;
        savedToolbarVisible = toolbarWidget ? toolbarWidget->isVisible() : true;

        videoFullscreen = true;

        if (sidebarWidget)
        {
            sidebarWidget->setVisible(false);
        }
        if (toolbarWidget)
        {
            toolbarWidget->setVisible(false);
        }
        if (tabBar)
        {
            tabBar->setVisible(false);
        }
        if (pageTitle)
        {
            pageTitle->setVisible(false);
        }
        if (pageDescription)
        {
            pageDescription->setVisible(false);
        }
        if (statusBar())
        {
            statusBar()->setVisible(false);
        }
        // 全屏时下方面板也不占位置
        if (browserLowerPanel)
        {
            browserLowerPanel->setVisible(false);
        }

        // 全屏时不希望标题栏和边框占位置。
        //
        // 踩过的坑：直接用 showFullScreen() 不生效——本函数常常是从
        // WebView2 的原生回调（ContainsFullScreenElementChanged）里同步进来的，
        // 而 Qt 的窗口标志/可见性更新是排队到 QWindow 事件里做的，
        // 那次排队的更新会被 WebView2 的原生子窗口消息吞掉，
        // 结果控件都隐藏了、窗口尺寸却还是原来的。
        //
        // 现在分两步，都不依赖那些排队更新：
        // 1) setWindowState(WindowFullScreen) 让 Qt/系统进入真正的全屏状态；
        // 2) 再用纯 Win32 的 SetWindowPos 强制铺满屏幕矩形兜底，
        //    因为有些显卡驱动/Live TV 场景下全屏状态不会立刻改变窗口矩形。
        setWindowState(windowState() | Qt::WindowFullScreen);

        // SetWindowPos 用的是物理像素，而 Qt 的几何是逻辑像素，
        // 高 DPI（本机 125%）下必须换算，否则窗口只会铺到屏幕的一部分。
        const QRect target = screenGeometryFor(this);
        const qreal dpr = devicePixelRatioF();
        ::SetWindowPos(reinterpret_cast<HWND>(winId()),
                       HWND_TOP,
                       qRound(target.left() * dpr),
                       qRound(target.top() * dpr),
                       qRound(target.width() * dpr),
                       qRound(target.height() * dpr),
                       SWP_FRAMECHANGED | SWP_NOACTIVATE);
    }
    else
    {
        videoFullscreen = false;

        // 退出全屏状态，并用 Win32 把窗口摆回原来的矩形。
        // restoreGeometry() 会连窗口状态一起恢复，但它在全屏状态里
        // 只是改了内部记录，还需要 showNormal() 才真正作用于系统。
        setWindowState(windowState() & ~Qt::WindowFullScreen);
        showNormal();

        // 只调 restoreGeometry 就够了：它同时恢复窗口状态和几何。
        // 如果在这里再叠一次 SetWindowPos，会因为逻辑/物理像素换算
        // 二次缩放，让窗口比原来小一圈。
        if (!savedWindowGeometry.isEmpty())
        {
            restoreGeometry(savedWindowGeometry);
        }

        if (sidebarWidget)
        {
            sidebarWidget->setVisible(savedSidebarVisible);
        }
        if (toolbarWidget)
        {
            toolbarWidget->setVisible(savedToolbarVisible);
        }
        if (tabBar)
        {
            tabBar->setVisible(true);
        }
        if (pageTitle)
        {
            pageTitle->setVisible(true);
        }
        if (pageDescription)
        {
            // AI 增强页本来就不显示副标题，切回首页由 switchPage 决定，
            // 这里只在首页上恢复。
            pageDescription->setVisible(
                pages && pages->currentIndex() == NavHome);
        }
        if (statusBar())
        {
            statusBar()->setVisible(true);
        }
        if (browserLowerPanel)
        {
            browserLowerPanel->setVisible(true);
        }

        // 告诉网页退出它自己的 fullscreen 状态
        if (view)
        {
            view->requestFullscreen(false);
        }
    }

    // 布局变化后让原生 WebView2 子窗口重新铺满。
    //
    // 必须延迟：setGeometry()/restoreGeometry() 只是投递了布局请求，
    // 此刻 WebViewWidget 的 width()/height() 还是旧值，立刻 put_Bounds
    // 会把原生子窗口固定在旧尺寸上。
    // 全屏切换涉及窗口标志变更（去/加边框），Qt 要走好几轮事件循环
    // 才把新几何和布局全部落地，所以补三个时间点，确保最终铺满。
    if (view)
    {
        QPointer<WebViewWidget> guard(view);

        const auto syncBounds = [guard]()
        {
            if (guard)
            {
                guard->updateBounds();
            }
        };

        QTimer::singleShot(0, this, syncBounds);
        QTimer::singleShot(80, this, syncBounds);
        QTimer::singleShot(260, this, syncBounds);
        QTimer::singleShot(600, this, syncBounds);

        QTimer::singleShot(0, this, [guard]()
        {
            if (guard)
            {
                guard->setFocus();
            }
        });
    }
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    // 关窗口时如果还在视频全屏，恢复控件，避免下次启动几何异常。
    if (videoFullscreen)
    {
        setVideoFullscreen(false);
    }

    // 高画质窗口是独立顶层窗口，主窗口关掉时一并关掉，避免留下"孤儿"。
    if (mpvWindow)
    {
        mpvWindow->close();
    }

    QMainWindow::closeEvent(event);
}

