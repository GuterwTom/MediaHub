
#include "Pages/MpvPlayerWindow.h"


#include "ThemeManager.h"
#include "Storage/AppSettings.h"
#include "Storage/ResumeStore.h"
#include "Storage/ShortcutRegistry.h"
#include "Util/AppLog.h"

#include <QCloseEvent>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QElapsedTimer>

#include <memory>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QScreen>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>
#include <QWindow>

#include <windows.h>
#include <windowsx.h>

#include <cmath>

namespace
{
    // 秒 → mm:ss / h:mm:ss。mpv 在没有时长时返回 0，这里统一当"未知"显示。
    QString formatClock(double seconds)
    {
        if (!(seconds >= 0.0) || !std::isfinite(seconds))
        {
            return QStringLiteral("--:--");
        }

        const int total = static_cast<int>(seconds + 0.5);
        const int hours = total / 3600;
        const int minutes = (total % 3600) / 60;
        const int secs = total % 60;

        if (hours > 0)
        {
            return QStringLiteral("%1:%2:%3")
                .arg(hours)
                .arg(minutes, 2, 10, QLatin1Char('0'))
                .arg(secs, 2, 10, QLatin1Char('0'));
        }

        return QStringLiteral("%1:%2")
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(secs, 2, 10, QLatin1Char('0'));
    }

    // mpv 用 --wid 时会在这个宿主窗口里开自己的子窗口。
    // Qt 调整尺寸不会通知那个子窗口，所以每次 resize 手动同步一次。
    //
    // 同时把这些子窗口设成"鼠标穿透"：mpv 自己会吃鼠标事件，
    // 结果 Qt 收不到点击，视频区就没法做"点一下暂停 / 双击全屏"。
    // 加上 WS_EX_TRANSPARENT 之后事件落回 Qt 窗口，mpv 的 OSD 本来也关着，
    // 不需要自己处理鼠标。
    void resizeMpvChildren(HWND host)
    {
        if (!host)
        {
            return;
        }

        RECT client{};
        GetClientRect(host, &client);
        const int width = client.right - client.left;
        const int height = client.bottom - client.top;

        struct Ctx
        {
            int width;
            int height;
        } ctx{ width, height };

        EnumChildWindows(
            host,
            [](HWND child, LPARAM param) -> BOOL
            {
                const Ctx* data = reinterpret_cast<const Ctx*>(param);
                MoveWindow(child, 0, 0, data->width, data->height, TRUE);

                const LONG_PTR style = GetWindowLongPtrW(child, GWL_EXSTYLE);
                const LONG_PTR wanted = style | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
                if (style != wanted)
                {
                    SetWindowLongPtrW(child, GWL_EXSTYLE, wanted);
                    SetWindowPos(child, nullptr, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                                 SWP_NOACTIVATE | SWP_FRAMECHANGED);
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&ctx));
    }
}

// ---------------------------------------------------------------
// 视频宿主控件：只负责黑底 + 同步 mpv 子窗口尺寸
// ---------------------------------------------------------------

class MpvVideoHost : public QWidget
{
public:
    explicit MpvVideoHost(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_NativeWindow, true);
        setAttribute(Qt::WA_DontCreateNativeAncestors, true);
        setAutoFillBackground(true);

        QPalette pal = palette();
        pal.setColor(QPalette::Window, QColor(0, 0, 0));
        setPalette(pal);

        setMinimumHeight(200);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

        // 焦点落在视频区时，空格 / 方向键才会走到 MpvPlayerWindow::keyPressEvent，
        // 否则按键被地址栏吃掉（表现为"空格没反应"）。
        setFocusPolicy(Qt::StrongFocus);

        // 鼠标事件要跟得住，否则控制条不会因为"鼠标动了"而出现。
        setMouseTracking(true);
    }

    // 视频区上的鼠标行为（和网页播放器一致）：移动显示控制条、单击暂停、双击全屏。
    std::function<void()> onMouseMove;
    std::function<void()> onClick;
    std::function<void()> onDoubleClick;

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QWidget::resizeEvent(event);
        resizeMpvChildren(reinterpret_cast<HWND>(winId()));
    }

    void showEvent(QShowEvent* event) override
    {
        QWidget::showEvent(event);
        resizeMpvChildren(reinterpret_cast<HWND>(winId()));
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        QWidget::mouseMoveEvent(event);
        if (onMouseMove)
        {
            onMouseMove();
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        m_pressPos = event->position().toPoint();
        m_pressed = (event->button() == Qt::LeftButton);
        QWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (m_pressed && event->button() == Qt::LeftButton)
        {
            m_pressed = false;

            // 拖拽超过 6px 不算点击（避免手抖就暂停）。
            const QPoint delta = event->position().toPoint() - m_pressPos;
            if (delta.manhattanLength() < 6 && onClick)
            {
                onClick();
            }
        }
        QWidget::mouseReleaseEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && onDoubleClick)
        {
            onDoubleClick();
            return;
        }
        QWidget::mouseDoubleClickEvent(event);
    }

private:
    QPoint m_pressPos;
    bool m_pressed = false;
};

// ---------------------------------------------------------------

MpvPlayerWindow::MpvPlayerWindow(QWidget* parent)
    : QDialog(parent),
      // mpv 自己的日志已经在 MpvPlayer 里落过文件，这里只往界面上贴，避免重复。
      m_player([this](const QString& text)
               {
                   if (m_logView)
                   {
                       m_logView->appendPlainText(text);
                   }
               })
{
    setWindowTitle(QStringLiteral("高画质播放（libmpv）"));
    setAcceptDrops(true);
    resize(1100, 720);

    // 不要系统标题栏：深色模式下它的颜色不受我们控制（实测一直是浅色），
    // 改成 Qt 自绘的深色标题条，拖动/双击最大化/边缘缩放都在 nativeEvent 里补回来。
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint);

    m_voCandidates << QStringLiteral("gpu-next")
                   << QStringLiteral("gpu");

    buildUi();
    applyStyle();
    ThemeManager::applyDarkTitleBar(this, m_dark);

    // 鼠标停 3 秒就把控制条收起来，只看画面（网页播放器就是这么做的）。
    m_chromeTimer = new QTimer(this);
    m_chromeTimer->setSingleShot(true);
    m_chromeTimer->setInterval(3000);
    QObject::connect(m_chromeTimer, &QTimer::timeout, this, [this]()
    {
        // 暂停时留着控制条，避免用户找不到"继续播放"。
        if (m_player.isRunning() && !m_player.isPaused())
        {
            m_bottomBar->hide();
        }
        else
        {
            m_chromeTimer->start();
        }
    });

    // 鼠标移到浮层上的任何控件（按钮、滑块、下拉框）都算"用户还在操作"。
    m_bottomBar->installEventFilter(this);
    m_detailPanel->installEventFilter(this);

    for (QWidget* child : m_bottomBar->findChildren<QWidget*>())
    {
        child->installEventFilter(this);
    }

    for (QWidget* child : m_detailPanel->findChildren<QWidget*>())
    {
        child->installEventFilter(this);
    }

    layoutOverlays();
    showChrome();

    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(250);
    QObject::connect(m_pollTimer, &QTimer::timeout,
        this, [this]()
        {
            if (m_player.isRunning())
            {
                m_player.poll();
            }
            updateStatistics();
        });
    m_pollTimer->start();
}

MpvPlayerWindow::~MpvPlayerWindow()
{
    if (m_trtStream)
    {
        m_trtStream->stop();
        delete m_trtStream;
        m_trtStream = nullptr;
    }
    m_player.stop();
}

void MpvPlayerWindow::buildUi()
{
    // 整个窗口就是一块视频：顶栏、底栏、详情面板都是浮在视频上的半透明层，
    // 位置在 layoutOverlays() 里按窗口尺寸手工摆（不用 QLayout，
    // 否则视频没法铺满整窗，全屏时就会变成"只把 UI 放大"）。
    m_videoHost = new MpvVideoHost(this);
    m_videoHost->setGeometry(rect());
    m_videoHost->onMouseMove = [this]() { showChrome(); };
    m_videoHost->onClick = [this]() { togglePlayPauseFromVideo(); };
    m_videoHost->onDoubleClick = [this]() { setFullscreenMode(!isFullScreen()); };

    const int pad = 12;

    // ---- 自绘标题栏 ----
    // 深色 / 浅色两套颜色在 applyStyle() 里给，这里只搭结构。
    m_captionBar = new QWidget(this);
    m_captionBar->setObjectName(QStringLiteral("MpvCaption"));
    m_captionBar->setFixedHeight(32);
    m_captionBar->installEventFilter(this);

    auto* captionRow = new QHBoxLayout(m_captionBar);
    captionRow->setContentsMargins(10, 0, 6, 0);
    captionRow->setSpacing(2);

    m_captionTitle = new QLabel(QStringLiteral("高画质播放（libmpv）"), m_captionBar);
    m_captionTitle->setObjectName(QStringLiteral("MpvCaptionTitle"));
    m_captionTitle->installEventFilter(this);
    captionRow->addWidget(m_captionTitle, 1);

    auto makeCaptionButton = [this](const QString& tip)
    {
        auto* button = new QPushButton(m_captionBar);
        button->setObjectName(QStringLiteral("MpvCaptionButton"));
        button->setFixedSize(40, 24);
        button->setCursor(Qt::ArrowCursor);
        button->setToolTip(tip);
        button->setFocusPolicy(Qt::NoFocus);
        button->setIconSize(QSize(12, 12));
        button->setFlat(true);
        return button;
    };

    m_captionMinButton = makeCaptionButton(QStringLiteral("最小化"));
    m_captionMaxButton = makeCaptionButton(QStringLiteral("最大化"));
    m_captionFullButton = makeCaptionButton(QStringLiteral("全屏"));
    m_captionCloseButton = makeCaptionButton(QStringLiteral("关闭"));

    captionRow->addWidget(m_captionMinButton);
    captionRow->addWidget(m_captionMaxButton);
    captionRow->addWidget(m_captionFullButton);
    captionRow->addWidget(m_captionCloseButton);

    connect(m_captionMinButton, &QPushButton::clicked, this, [this]() { showMinimized(); });
    connect(m_captionMaxButton, &QPushButton::clicked, this,
            [this]() { toggleMaximizeRestore(); });
    connect(m_captionFullButton, &QPushButton::clicked, this,
            [this]() { setFullscreenMode(!isFullScreen()); });
    connect(m_captionCloseButton, &QPushButton::clicked, this, [this]() { close(); });
    updateCaptionIcons();

    // ---- 片源栏（窗口顶部的固定一条，不再是浮层）----
    // 地址和标题属于"窗口"而不是"画面"，钉在视频上方；
    // 视频紧接在它下面，只有进度/音量/全屏这些控件浮在画面里。
    m_topBar = new QWidget(this);
    m_topBar->setObjectName(QStringLiteral("SourceBar"));
    auto* root = new QVBoxLayout(m_topBar);
    root->setContentsMargins(pad, 8, pad, 8);
    root->setSpacing(4);

    auto* sourceRow = new QHBoxLayout();
    sourceRow->setSpacing(8);

    m_urlEdit = new QLineEdit(this);
    m_urlEdit->setPlaceholderText(
        QStringLiteral("视频直链（mp4 / m3u8 / flv）或本地文件路径"));
    m_urlEdit->setClearButtonEnabled(true);

    auto* openFileButton = new QPushButton(QStringLiteral("打开文件"), this);
    openFileButton->setObjectName(QStringLiteral("SecondaryButton"));

    sourceRow->addWidget(m_urlEdit, 1);
    sourceRow->addWidget(openFileButton);
    root->addLayout(sourceRow);

    m_titleLabel = new QLabel(QStringLiteral("还没有片源"), m_topBar);
    m_titleLabel->setObjectName(QStringLiteral("Muted"));
    m_titleLabel->setWordWrap(false);

    // 常驻信息条：源分辨率 / fps / 生效档位 / 丢帧。
    // 之前这些只在「详情」面板里，面板默认收起，用户没法判断增强到底生效没有，
    // 也没法看出"源比窗口大"导致 Anime4K 白跑。放在标题同一行右侧，不占额外高度。
    m_infoLabel = new QLabel(QStringLiteral("—"), m_topBar);
    m_infoLabel->setObjectName(QStringLiteral("MetaLine"));
    m_infoLabel->setWordWrap(false);
    m_infoLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_infoLabel->setToolTip(
        QStringLiteral("源分辨率 · 实际帧率 · 生效的增强档位 · 丢帧数。\n"
                       "「源≥窗口」表示画面没有被放大，Anime4K 的放大环节会被跳过。"));

    auto* titleRow = new QHBoxLayout();
    titleRow->setSpacing(12);
    titleRow->addWidget(m_titleLabel, 1);
    titleRow->addWidget(m_infoLabel, 0);
    root->addLayout(titleRow);

    // ---- 底栏（浮层）：进度 + 控制 ----
    m_bottomBar = new QWidget(this);
    m_bottomBar->setObjectName(QStringLiteral("BottomBar"));
    auto* bottomBox = new QVBoxLayout(m_bottomBar);
    bottomBox->setContentsMargins(pad, 8, pad, pad);
    bottomBox->setSpacing(6);

    auto* seekRow = new QHBoxLayout();
    seekRow->setSpacing(8);

    m_seekSlider = new QSlider(Qt::Horizontal, this);
    m_seekSlider->setRange(0, 1000);
    m_seekSlider->setValue(0);
    m_seekSlider->setToolTip(QStringLiteral("拖动跳转（松手才真正 seek，避免拖动过程疯狂请求）"));

    m_timeLabel = new QLabel(QStringLiteral("00:00 / 00:00"), this);
    m_timeLabel->setObjectName(QStringLiteral("Muted"));
    m_timeLabel->setMinimumWidth(96);
    m_timeLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    seekRow->addWidget(m_seekSlider, 1);
    seekRow->addWidget(m_timeLabel);
    bottomBox->addLayout(seekRow);

    // ---- 控制条 ----
    // 拆两行：塞一行时 14 个控件会把按钮压到字都放不下（"实时字幕 停止"会贴在一起）。
    // 第一行只放播放链路和右上角功能，第二行放倍速/音量/画质/超分这条参数链。
    auto* controlRow = new QHBoxLayout();
    controlRow->setSpacing(8);
    auto* qualityRow = new QHBoxLayout();
    qualityRow->setSpacing(8);

    m_playPauseButton = new QPushButton(QStringLiteral("播放 / 暂停"), this);
    m_playPauseButton->setObjectName(QStringLiteral("PrimaryButton"));
    m_playPauseButton->setMinimumHeight(36);

    m_stopButton = new QPushButton(QStringLiteral("停止"), this);
    m_stopButton->setObjectName(QStringLiteral("SecondaryButton"));
    m_stopButton->setMinimumHeight(36);

    // 音轨：B 站外挂音轨只有一条，本地 mkv 常见双音轨（国语/日语），
    // 用 mpv 的 cycle aid 在最省事的前提下把选择权交出去。
    m_audioButton = new QPushButton(QStringLiteral("音轨"), this);
    m_audioButton->setObjectName(QStringLiteral("SecondaryButton"));
    m_audioButton->setMinimumHeight(36);
    m_audioButton->setToolTip(QStringLiteral("切换音轨（多音轨文件时生效）"));

    // 字幕：mpv 原生 sub-add / cycle sid。没挂字幕时选文件，挂了之后轮换轨道。
    // 名字必须写成「本地字幕」：原来只写「字幕」，和右边那颗「实时字幕」只差两个字，
    // 用户想开实时听写结果点了它、弹出文件选择框，被当成功能坏了。
    m_subButton = new QPushButton(QStringLiteral("本地字幕"), this);
    m_subButton->setObjectName(QStringLiteral("SecondaryButton"));
    m_subButton->setMinimumHeight(36);
    m_subButton->setToolTip(
        QStringLiteral("挂本地字幕文件（srt/ass/ssa/vtt）。\n"
                       "点一下：没挂字幕时选文件；已挂字幕时按\n"
                       "「本地字幕 → 字幕轨 1 → 字幕轨 2 → 关闭」轮换。\n"
                       "同目录下的同名 .srt/.ass 会自动加载（sub-auto=fuzzy）。\n\n"
                       "要让程序自己听写画面里的说话 → 用右边那颗「实时字幕」。"));

    // 实时字幕：抓当前播放的声音做流式识别（sherpa-onnx zipformer，纯 CPU），
    // 结果写成 ASS 挂到 mpv 字幕轨上，所以样式/位置跟普通字幕一致。
    m_liveSubButton = new QPushButton(QStringLiteral("实时字幕"), this);
    m_liveSubButton->setObjectName(QStringLiteral("SwitchButton"));
    m_liveSubButton->setMinimumHeight(36);
    m_liveSubButton->setCheckable(true);
    m_liveSubButton->setToolTip(
        QStringLiteral("抓正在播放的声音做实时听写，字幕直接显示在画面上。\n"
                       "首次开启要加载 160MB 模型（约 1~2 秒），出字滞后 0.5~1 秒。\n"
                       "中文/英文，多说话人、大背景音乐时准确率会下降。"));

    auto* speedLabel = new QLabel(QStringLiteral("倍速"), this);
    speedLabel->setObjectName(QStringLiteral("Muted"));

    m_speedCombo = new QComboBox(this);
    for (double s : { 0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 3.0 })
    {
        m_speedCombo->addItem(QStringLiteral("%1×").arg(s, 0, 'g', 3), s);
    }
    m_speedCombo->setCurrentIndex(2);   // 1.0×
    m_speedCombo->setFixedWidth(72);
    m_speedCombo->setToolTip(QStringLiteral("[ 减速 / ] 加速，0.5× 到 3×"));

    // TensorRT 超分（实验）：本地文件才有效。开启后画面由 python 助手
    // 用 Real-ESRGAN + TensorRT 真放大 4 倍，再由 mpv 以 rawvideo 接流播放。
    m_trtButton = new QPushButton(QStringLiteral("TRT 超分"), this);
    m_trtButton->setObjectName(QStringLiteral("SwitchButton"));
    m_trtButton->setMinimumHeight(36);
    m_trtButton->setCheckable(true);
    m_trtButton->setToolTip(
        QStringLiteral("TensorRT 真超分（Real-ESRGAN x4，FP16）：\n"
                       "只对本地文件生效；360p→1440p 每帧约 13 ms（RTX 5060 实测）。\n"
                       "开启后会以「外部进程放大 + mpv 接流」方式重播当前文件。"));

    // 降噪 + CAS：B 站这类低码率源的主要问题是块状噪点 + 编码脏边，
    // 先降噪再锐化比直接锐化噪点干净得多；高码率源上开了反而糊，所以做成开关。
    m_denoiseButton = new QPushButton(QStringLiteral("降噪"), this);
    m_denoiseButton->setObjectName(QStringLiteral("SwitchButton"));
    m_denoiseButton->setMinimumHeight(36);
    m_denoiseButton->setCheckable(true);
    m_denoiseButton->setToolTip(
        QStringLiteral("hqdn3d 轻降噪（ffmpeg lavfi）：\n"
                       "专治低码率在线源的块状噪点和脏边。\n"
                       "高码率源（4K/蓝光）开了反而会糊，按片源自己判断。\n"
                       "1080p 下 CPU 约多花 5–8 ms/帧，卡的话关掉即可。"));

    auto* volumeLabel = new QLabel(QStringLiteral("音量"), this);
    volumeLabel->setObjectName(QStringLiteral("Muted"));

    m_volumeSlider = new QSlider(Qt::Horizontal, this);
    m_volumeSlider->setRange(0, 100);
    m_volumeSlider->setValue(80);
    m_volumeSlider->setFixedWidth(120);

    auto* shaderLabel = new QLabel(QStringLiteral("画质增强"), this);
    shaderLabel->setObjectName(QStringLiteral("Muted"));

    m_shaderCombo = new QComboBox(m_bottomBar);
    m_shaderCombo->addItem(QStringLiteral("关闭（原始画面）"), QStringLiteral("off"));
    m_shaderCombo->addItem(QStringLiteral("真人实拍：锐化 + 去色带"), QStringLiteral("live"));
    m_shaderCombo->addItem(QStringLiteral("自动：按窗口倍率放大（动画向）"),
                           QStringLiteral("auto"));
    m_shaderCombo->addItem(QStringLiteral("Anime4K 轻量（S）"), QStringLiteral("s"));
    m_shaderCombo->addItem(QStringLiteral("Anime4K 标准（M）"), QStringLiteral("m"));
    m_shaderCombo->addItem(QStringLiteral("Anime4K 极清（VL）"), QStringLiteral("vl"));
    m_shaderCombo->addItem(QStringLiteral("Anime4K 只放大（M）"), QStringLiteral("upscale_m"));
    m_shaderCombo->addItem(QStringLiteral("Anime4K 只修线条（M）"), QStringLiteral("restore_m"));
    m_shaderCombo->setToolTip(
        QStringLiteral("Anime4K 是给动画线条设计的 CNN shader，跑在 GPU 上，1080p→4K 每帧约 1–3 ms；\n"
                       "真人实拍（电影、游戏录屏、直播）用它提升很有限，选「真人实拍」这档更明显。"));
    // 默认就是「真人实拍：锐化 + 去色带」——B 站这类站点的实际内容以实拍为主，
    // Anime4K 用在实拍上几乎看不出区别，反而会让人以为"增强没生效"。
    m_shaderCombo->setCurrentIndex(1);

    // 全屏按钮放在浮层右下角，和网页播放器一致：不再占顶部窗口栏的位置。
    m_fullscreenButton = new QPushButton(QStringLiteral("全屏"), this);
    m_fullscreenButton->setObjectName(QStringLiteral("SecondaryButton"));
    m_fullscreenButton->setMinimumHeight(36);
    m_fullscreenButton->setToolTip(QStringLiteral("全屏（F）/ 退出（Esc）"));

    // 「对比」：按住/点一下就在"当前档位"和"关闭增强"之间切，
    // 直接看同一帧的差别——这是判断增强到底有没有用的唯一可靠办法。
    m_compareButton = new QPushButton(QStringLiteral("对比原画"), m_bottomBar);
    m_compareButton->setObjectName(QStringLiteral("SecondaryButton"));
    m_compareButton->setMinimumHeight(36);
    m_compareButton->setCheckable(true);
    m_compareButton->setToolTip(
        QStringLiteral("点一下切到「关闭增强」看原画，再点一下切回来"));

    m_detailButton = new QPushButton(QStringLiteral("详情"), m_bottomBar);
    m_detailButton->setObjectName(QStringLiteral("SecondaryButton"));
    m_detailButton->setMinimumHeight(36);
    m_detailButton->setToolTip(QStringLiteral("显示解码 / 丢帧统计和 mpv 日志"));

    // 「输出」：用户自己指定要超到的分辨率，不再只能跟窗口。
    auto* targetLabel = new QLabel(QStringLiteral("输出"), this);
    targetLabel->setObjectName(QStringLiteral("Muted"));

    m_targetCombo = new QComboBox(m_bottomBar);
    m_targetCombo->addItem(QStringLiteral("自动（跟窗口）"), 0);
    m_targetCombo->addItem(QStringLiteral("1080P（1920×1080）"), 1080);
    m_targetCombo->addItem(QStringLiteral("1440P（2560×1440）"), 1440);
    m_targetCombo->addItem(QStringLiteral("2160P（3840×2160）"), 2160);
    m_targetCombo->addItem(QStringLiteral("原尺寸（不放大）"), -1);
    m_targetCombo->setToolTip(
        QStringLiteral("AI 档位的目标输出高度。选固定值后就不再跟窗口走，"
                       "倍率和层数按「目标 ÷ 源」算；\n"
                       "倍率不到 1.5× 时用 EWA Lanczos（CNN 放大 2 倍再缩回不划算），"
                       "1.5× 以上才上 CNN。"));
    QObject::connect(m_targetCombo, &QComboBox::currentIndexChanged,
        this, [this](int)
        {
            m_targetHeight = m_targetCombo->currentData().toInt();
            applyShaderPreset();
        });

    // 开关型按钮：文字跟着状态走（多了个「（已开）」），宽度按最长文案预先定死，
    // 切换时不会把旁边的控件挤来挤去——和主窗口顶部那两颗一个做法。
    {
        const auto setupSwitch = [](QPushButton* b, const QString& base)
        {
            const QFontMetrics fm(b->font());
            const int w = qMax(fm.horizontalAdvance(base),
                               fm.horizontalAdvance(base + QStringLiteral("（已开）"))) + 34;
            b->setMinimumWidth(w);
            QObject::connect(b, &QPushButton::toggled, b, [b, base](bool on)
            {
                b->setText(on ? base + QStringLiteral("（已开）") : base);
            });
        };
        setupSwitch(m_liveSubButton, QStringLiteral("实时字幕"));
        setupSwitch(m_trtButton, QStringLiteral("TRT 超分"));
        setupSwitch(m_denoiseButton, QStringLiteral("降噪"));
    }

    controlRow->addWidget(m_playPauseButton);
    controlRow->addWidget(m_stopButton);
    controlRow->addWidget(m_audioButton);
    controlRow->addWidget(m_subButton);
    controlRow->addWidget(m_liveSubButton);
    controlRow->addStretch();
    controlRow->addWidget(m_compareButton);
    controlRow->addWidget(m_detailButton);
    controlRow->addWidget(m_fullscreenButton);

    qualityRow->addWidget(speedLabel);
    qualityRow->addWidget(m_speedCombo);
    qualityRow->addSpacing(8);
    qualityRow->addWidget(volumeLabel);
    qualityRow->addWidget(m_volumeSlider);
    qualityRow->addSpacing(10);
    qualityRow->addWidget(shaderLabel);
    qualityRow->addWidget(m_shaderCombo);
    qualityRow->addWidget(targetLabel);
    qualityRow->addWidget(m_targetCombo);
    qualityRow->addWidget(m_trtButton);
    qualityRow->addWidget(m_denoiseButton);
    qualityRow->addStretch();

    // 窄窗口时这四颗小标题会被收起来（见 layoutOverlays），控件本身不隐藏。
    m_qualityLabels = { speedLabel, volumeLabel, shaderLabel, targetLabel };
    speedLabel->setToolTip(m_speedCombo->toolTip());
    volumeLabel->setToolTip(QStringLiteral("音量（滚轮 / 上下键微调）"));
    shaderLabel->setToolTip(m_shaderCombo->toolTip());
    targetLabel->setToolTip(m_targetCombo->toolTip());

    bottomBox->addLayout(controlRow);
    bottomBox->addLayout(qualityRow);

    // ---- 详情面板（浮层，默认收起）----
    m_detailPanel = new QWidget(this);
    m_detailPanel->setObjectName(QStringLiteral("DetailPanel"));
    auto* detailBox = new QVBoxLayout(m_detailPanel);
    detailBox->setContentsMargins(12, 10, 12, 10);
    detailBox->setSpacing(6);

    m_statLabel = new QLabel(QStringLiteral("等待片源"), m_detailPanel);
    m_statLabel->setObjectName(QStringLiteral("MetaLine"));
    m_statLabel->setWordWrap(true);
    detailBox->addWidget(m_statLabel);

    m_logView = new QPlainTextEdit(m_detailPanel);
    m_logView->setReadOnly(true);
    m_logView->setObjectName(QStringLiteral("LogView"));
    m_logView->setMaximumHeight(96);
    detailBox->addWidget(m_logView, 1);

    m_detailPanel->hide();

    // ---- 连接 ----
    QObject::connect(openFileButton, &QPushButton::clicked,
        this, [this]() { pickFile(); });

    QObject::connect(m_playPauseButton, &QPushButton::clicked,
        this, [this]() { togglePlayPause(); });

    QObject::connect(m_stopButton, &QPushButton::clicked,
        this, [this]() { stopPlayback(); });

    QObject::connect(m_audioButton, &QPushButton::clicked,
        this, [this]() { cycleAudioTrack(); });

    QObject::connect(m_liveSubButton, &QPushButton::clicked,
        this, [this]() { toggleLiveSubtitle(); });

    QObject::connect(m_subButton, &QPushButton::clicked,
        this, [this]()
        {
            // 判断"现在有没有字幕可选"不能只看 sid：没字幕时 mpv 的 sid 还是 auto。
            // 数一下 track-list 里到底有没有 type=sub 的轨道。
            bool hasSubTrack = false;
            const int trackCount = m_player.getString(QStringLiteral("track-list/count")).toInt();
            for (int i = 0; i < trackCount; ++i)
            {
                if (m_player.getString(QStringLiteral("track-list/%1/type").arg(i))
                    == QStringLiteral("sub"))
                {
                    hasSubTrack = true;
                    break;
                }
            }

            // 没挂过、也没有字幕轨 → 弹文件框；否则轮换（含关闭）。
            if (m_manualSubs.isEmpty() && !hasSubTrack)
            {
                openSubtitleFile();
                return;
            }

            // 已经有字幕轨：给个两项菜单，避免"想挂新字幕却被切成关闭"。
            QMenu menu(this);
            QAction* pickAction = menu.addAction(QStringLiteral("选择字幕文件…"));
            QAction* cycleAction = menu.addAction(QStringLiteral("切换字幕轨 / 关闭"));
            QAction* chosen = menu.exec(QCursor::pos());

            if (chosen == pickAction)
            {
                openSubtitleFile();
            }
            else if (chosen == cycleAction)
            {
                cycleSubtitleTrack();
            }
        });

    QObject::connect(m_speedCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
        this, [this](int)
        {
            setPlaybackSpeed(m_speedCombo->currentData().toDouble());
        });

    QObject::connect(m_trtButton, &QPushButton::clicked,
        this, [this]() { toggleTrtUpscale(); });

    QObject::connect(m_denoiseButton, &QPushButton::clicked,
        this, [this]() { toggleDenoise(); });

    QObject::connect(m_seekSlider, &QSlider::sliderPressed,
        this, [this]() { m_seeking = true; });

    QObject::connect(m_seekSlider, &QSlider::sliderReleased,
        this, [this]()
        {
            m_seeking = false;
            const double duration = m_player.getDouble(QStringLiteral("duration"));
            if (duration > 0.0)
            {
                seekToSeconds(duration * static_cast<double>(m_seekSlider->value()) / 1000.0);
            }
        });

    QObject::connect(m_detailButton, &QPushButton::clicked,
        this, [this]() { toggleDetailPanel(); });

    QObject::connect(m_compareButton, &QPushButton::toggled,
        this, [this](bool) { applyShaderPreset(); });

    QObject::connect(m_fullscreenButton, &QPushButton::clicked,
        this, [this]() { setFullscreenMode(!isFullScreen()); });

    QObject::connect(m_volumeSlider, &QSlider::valueChanged,
        this, [this](int value)
        {
            if (m_player.isRunning())
            {
                m_player.setVolume(value);
            }
        });

    QObject::connect(m_shaderCombo, &QComboBox::currentIndexChanged,
        this, [this](int) { applyShaderPreset(); });

    QObject::connect(m_urlEdit, &QLineEdit::returnPressed,
        this, [this]()
        {
            playSource(m_urlEdit->text().trimmed(), QString(), QString());
        });
}

void MpvPlayerWindow::layoutOverlays()
{
    if (!m_videoHost || !m_topBar || !m_bottomBar)
    {
        return;
    }

    const int width = qMax(200, this->width());
    const int height = qMax(120, this->height());

    const bool chrome = !isFullScreen();

    // 自绘标题栏只在窗口模式下占 32px，全屏整条让出来。
    const int captionHeight = (chrome && m_captionBar) ? m_captionBar->height() : 0;
    if (m_captionBar)
    {
        m_captionBar->setGeometry(0, 0, width, captionHeight);
    }

    // 片源栏（地址 + 标题）钉在标题栏下面；全屏时整条让出来给画面。
    const int topHeight = (chrome && m_topBar->isVisible())
        ? qMax(0, m_topBar->sizeHint().height())
        : 0;

    m_topBar->setGeometry(0, captionHeight, width, topHeight);

    // 视频紧接在片源栏下面，剩下的空间全部归画面。
    const QRect videoRect(0, captionHeight + topHeight, width, height - captionHeight - topHeight);
    m_videoHost->setGeometry(videoRect);

    // 底栏是浮在「画面内部」的圆角条，不是窗口的一部分。
    const int pad = 12;
    const int barWidth = qMax(200, videoRect.width() - 2 * pad);

    // 窄窗口（常见是 WPS 让出的 1024 宽）时，第二行的「倍速 / 音量 / 画质增强 / 输出」
    // 四个小标题先收起来——控件本身都留着，tooltip 里也有说明，但不会再把下拉框挤变形。
    {
        const bool roomy = barWidth >= 1080;
        for (QLabel* label : m_qualityLabels)
        {
            if (label)
            {
                label->setVisible(roomy);
            }
        }
    }

    const int bottomHeight = m_bottomBar->sizeHint().height();

    m_bottomBar->setGeometry(videoRect.x() + pad,
                             videoRect.y() + videoRect.height() - pad - bottomHeight,
                             barWidth, bottomHeight);

    const int detailHeight = qBound(120, videoRect.height() / 3, 190);
    m_detailPanel->setGeometry(videoRect.x() + pad,
                               videoRect.y() + pad,
                               qMin(520, barWidth), detailHeight);
}

void MpvPlayerWindow::grabChromeForTest(const QString& path)
{
    if (!m_bottomBar)
    {
        return;
    }
    // 全屏时底栏本来靠鼠标驱动自动隐藏，取证要先亮出来；再禁掉自动隐藏定时器。
    m_bottomBar->show();
    m_bottomBar->raise();
    m_bottomBar->setVisible(true);
    if (m_topBar)
    {
        m_topBar->setVisible(!isFullScreen());
    }
    layoutOverlays();
    QApplication::processEvents();
    const QPixmap shot = grab();
    if (shot.isNull() || !shot.save(path))
    {
        appendLog(QStringLiteral("抓窗口图失败：%1").arg(path));
        return;
    }
    appendLog(QStringLiteral("抓窗口图：%1（%2x%3）")
                  .arg(path)
                  .arg(shot.width())
                  .arg(shot.height()));
}

void MpvPlayerWindow::showChrome()
{
    if (!m_topBar || !m_bottomBar)
    {
        return;
    }

    // 片源栏是窗口的一部分，窗口模式下一直显示；只有全屏才收起。
    if (!isFullScreen())
    {
        m_topBar->show();
        if (m_captionBar)
        {
            m_captionBar->show();
            m_captionBar->raise();
        }
    }
    else if (m_captionBar)
    {
        m_captionBar->hide();
    }

    m_bottomBar->show();
    m_bottomBar->raise();
    m_topBar->raise();
    layoutOverlays();
    scheduleChromeHide();
}

bool MpvPlayerWindow::eventFilter(QObject* watched, QEvent* event)
{
    // 自绘标题栏：按住拖动整窗（交给系统做，吸附/多屏切换都能用），双击最大化/还原。
    if (watched == m_captionBar || watched == m_captionTitle)
    {
        if (event->type() == QEvent::MouseButtonDblClick)
        {
            // 全屏状态下双击退回窗口（和系统窗口一致），否则最大化/还原。
            if (isFullScreen())
            {
                setFullscreenMode(false);
            }
            else
            {
                toggleMaximizeRestore();
            }
            return true;
        }

        if (event->type() == QEvent::MouseButtonPress
            && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton)
        {
            if (windowHandle())
            {
                windowHandle()->startSystemMove();
            }
            return true;
        }
    }

    // 鼠标在浮层（以及浮层里的按钮/滑块）上时，控制条不能收起来。
    auto* widget = qobject_cast<QWidget*>(watched);
    const bool onChrome = widget != nullptr
        && (widget == m_bottomBar || widget == m_detailPanel
            || (m_bottomBar && m_bottomBar->isAncestorOf(widget))
            || (m_detailPanel && m_detailPanel->isAncestorOf(widget)));

    if (onChrome)
    {
        if (event->type() == QEvent::Enter || event->type() == QEvent::MouseMove)
        {
            if (m_chromeTimer)
            {
                m_chromeTimer->stop();
            }
        }
        else if (event->type() == QEvent::Leave)
        {
            scheduleChromeHide();
        }
    }

    return QDialog::eventFilter(watched, event);
}

void MpvPlayerWindow::scheduleChromeHide()
{
    if (!m_chromeTimer)
    {
        return;
    }

    m_chromeTimer->start();
}

void MpvPlayerWindow::toggleDetailPanel()
{
    m_detailVisible = !m_detailVisible;
    m_detailPanel->setVisible(m_detailVisible);
    m_detailPanel->raise();
    layoutOverlays();
    showChrome();
}

void MpvPlayerWindow::togglePlayPauseFromVideo()
{
    // 鼠标点在视频区：播放/暂停，同时把控制条亮出来（和网页播放器一致）。
    togglePlayPause();
    showChrome();
}

void MpvPlayerWindow::setFullscreenMode(bool fullscreen)
{
    qDebug().noquote() << "[ui] 切换全屏：" << fullscreen << "当前全屏" << isFullScreen()
                       << "最大化" << isMaximized() << "rect" << geometry();
    const bool entering = fullscreen && !isFullScreen();
    const bool leaving = !fullscreen && isFullScreen();
    if (!entering && !leaving)
    {
        // 状态没变也要保证浮层对齐（外部可能直接调过来）。
    }

    if (entering)
    {
        // 记住进全屏前是不是最大化的，退出时原样还回去。
        // 以前退出统一走 showNormal()，从最大化进来的就掉回普通尺寸。
        m_wasMaximizedBeforeFullscreen = isMaximized();
        if (!m_wasMaximizedBeforeFullscreen)
        {
            m_normalGeometry = geometry();
        }
        showFullScreen();
    }
    else if (leaving)
    {
        if (m_wasMaximizedBeforeFullscreen)
        {
            showMaximized();
            if (!isMaximized())
            {
                // 无边框窗口 showMaximized() 偶尔不落地，按屏幕可用区域自己摆。
                const QRect area = screen() ? screen()->availableGeometry() : QRect();
                if (!area.isEmpty())
                {
                    setGeometry(area);
                }
            }
        }
        else
        {
            showNormal();
            if (!m_normalGeometry.isEmpty())
            {
                setGeometry(m_normalGeometry);
            }
        }
    }

    // 全屏只留画面 + 自动隐藏的底栏；退出后恢复顶栏和地址栏。
    if (isFullScreen())
    {
        m_topBar->hide();
    }
    else
    {
        m_topBar->show();
    }

    m_videoHost->setFocus(Qt::OtherFocusReason);
    showChrome();
    updateCaptionIcons();

    // 全屏切换后窗口尺寸变化是异步的，等 Qt 处理完再校准一次 mpv 子窗口。
    QTimer::singleShot(0, this, [this]()
    {
        layoutOverlays();
        if (m_videoHost)
        {
            resizeMpvChildren(reinterpret_cast<HWND>(m_videoHost->winId()));
        }
    });
}

// 标题栏的"最大化 / 还原"。
// 为什么不用 showNormal()：这是无边框 QDialog，实测点"还原"窗口纹丝不动
// （Win32 的 SW_RESTORE 对它不认，rect 一直停在 0,0 2560x1380）。
// 所以自己记一份"最大化之前的几何"，还原时先 showNormal() 再 setGeometry 兜底。
void MpvPlayerWindow::toggleMaximizeRestore()
{
    qDebug().noquote() << "[ui] 标题栏：最大化/还原被点，isMaximized"
                       << isMaximized() << "isFullScreen" << isFullScreen()
                       << "rect" << geometry();

    if (isFullScreen())
    {
        setFullscreenMode(false);
        return;
    }

    if (isMaximized())
    {
        if (m_normalGeometry.isEmpty())
        {
            const QRect area = screen() ? screen()->availableGeometry() : QRect();
            m_normalGeometry = QRect(area.topLeft() + QPoint(160, 120),
                                     QSize(1600, 900));
        }

        showNormal();
        setGeometry(m_normalGeometry);
    }
    else
    {
        m_normalGeometry = geometry();
        showMaximized();
        if (!isMaximized())
        {
            const QRect area = screen() ? screen()->availableGeometry() : QRect();
            if (!area.isEmpty())
            {
                setGeometry(area);
            }
        }
    }

    updateCaptionIcons();
    layoutOverlays();
}

// 标题栏按钮的图标：优先用 Windows 自带的图标字体（Segoe MDL2 Assets），
// 字形和系统窗口按钮一致、125% 缩放下也锐利；字体不存在时退回自绘线框图。
// 以前直接用 "— □ ✕" 当按钮文字，字号/基线跟着样式表乱跑，看着就是"没做好"。
void MpvPlayerWindow::updateCaptionIcons()
{
    if (!m_captionMaxButton)
    {
        return;
    }

    const QColor color = m_dark ? QColor(0xcf, 0xd4, 0xe0) : QColor(0x2b, 0x30, 0x3c);
    const qreal dpr = devicePixelRatioF();
    static const bool hasSegoe = QFontDatabase::families().contains(
        QStringLiteral("Segoe MDL2 Assets"));

    // kind: 0 最小化 1 最大化 2 还原 3 全屏 4 退出全屏 5 关闭
    auto makeIcon = [color, dpr](int kind) -> QIcon
    {
        const int side = 16;
        QPixmap pm(QSize(qRound(side * dpr), qRound(side * dpr)));
        pm.fill(Qt::transparent);
        pm.setDevicePixelRatio(dpr);

        QPainter p(&pm);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.setRenderHint(QPainter::Antialiasing, true);

        if (hasSegoe)
        {
            static const ushort glyphs[6] = { 0xE921, 0xE922, 0xE923,
                                              0xE740, 0xE73F, 0xE8BB };
            QFont font(QStringLiteral("Segoe MDL2 Assets"));
            font.setPixelSize(11);
            p.setFont(font);
            p.setPen(color);
            p.drawText(QRectF(0, 0, side, side), Qt::AlignCenter,
                       QString(QChar(glyphs[qBound(0, kind, 5)])));
            p.end();
            return QIcon(pm);
        }

        QPen pen(color);
        pen.setWidthF(1.2);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        const qreal lo = 3.0, hi = side - 3.0, mid = side / 2.0;

        switch (kind)
        {
        case 0:
            p.drawLine(QPointF(lo + 0.5, mid), QPointF(hi - 0.5, mid));
            break;
        case 1:
            p.drawRect(QRectF(lo, lo, hi - lo, hi - lo));
            break;
        case 2:
            p.drawRect(QRectF(lo, lo + 2.0, hi - lo - 2.0, hi - lo - 2.0));
            p.drawLine(QPointF(lo + 2.0, lo), QPointF(hi, lo));
            p.drawLine(QPointF(hi, lo), QPointF(hi, hi - 2.0));
            break;
        case 3:
        case 4:
        {
            const qreal a = 4.0;
            const qreal r = side - 3.0;
            p.drawLine(QPointF(lo, lo + a), QPointF(lo, lo));
            p.drawLine(QPointF(lo, lo), QPointF(lo + a, lo));
            p.drawLine(QPointF(r - a, lo), QPointF(r, lo));
            p.drawLine(QPointF(r, lo), QPointF(r, lo + a));
            p.drawLine(QPointF(lo, r - a), QPointF(lo, r));
            p.drawLine(QPointF(lo, r), QPointF(lo + a, r));
            p.drawLine(QPointF(r - a, r), QPointF(r, r));
            p.drawLine(QPointF(r, r), QPointF(r, r - a));
            break;
        }
        case 5:
            p.drawLine(QPointF(lo, lo), QPointF(hi, hi));
            p.drawLine(QPointF(hi, lo), QPointF(lo, hi));
            break;
        default:
            break;
        }

        p.end();
        return QIcon(pm);
    };

    m_captionMinButton->setIcon(makeIcon(0));
    m_captionMaxButton->setIcon(makeIcon(isMaximized() ? 2 : 1));
    m_captionFullButton->setIcon(makeIcon(isFullScreen() ? 4 : 3));
    m_captionCloseButton->setIcon(makeIcon(5));

    m_captionMaxButton->setToolTip(isMaximized() ? QStringLiteral("向下还原")
                                                 : QStringLiteral("最大化"));
    m_captionFullButton->setToolTip(isFullScreen() ? QStringLiteral("退出全屏")
                                                    : QStringLiteral("全屏"));

    // 底栏那颗文字按钮跟着状态换名字，不然进了全屏还写着"全屏"。
    if (m_fullscreenButton)
    {
        m_fullscreenButton->setText(isFullScreen() ? QStringLiteral("退出全屏")
                                                   : QStringLiteral("全屏"));
    }
}

void MpvPlayerWindow::applyStyle()
{
    if (m_dark)
    {
        setStyleSheet(QStringLiteral(R"(
            QDialog { background: #0c0e13; }
            QLabel#Muted { color: #a7adbb; font-size: 12px; }
            QLabel#MetaLine { color: #c7ccd8; font-size: 12px; }
            /* 自绘标题栏：跟主窗口一样的深色，标题文字浅灰 */
            QWidget#MpvCaption { background: #14161c; }
            QLabel#MpvCaptionTitle { color: #d6dae4; font-size: 12px; }
            QPushButton#MpvCaptionButton {
                background: transparent; border: none; border-radius: 6px;
                color: #cfd4e0; font-size: 12px;
            }
            QPushButton#MpvCaptionButton:hover { background: rgba(255, 255, 255, 34); }
            QPushButton#MpvCaptionButton:pressed { background: rgba(255, 255, 255, 60); }
            /* 片源栏：窗口的一部分，实色贴边（不是浮层） */
            QWidget#SourceBar {
                background: #14161c;
                border-bottom: 1px solid #232833;
            }
            /* 控制条：浮在画面内部，半透明到能看清底下的画面 */
            QWidget#BottomBar {
                background: rgba(10, 12, 18, 110);
                border-radius: 12px;
            }
            /* 浮层里的文字/控件统一用浅色，才不会被画面内容吃掉 */
            QWidget#BottomBar QLabel { color: #e8ebf2; }
            QWidget#BottomBar QPushButton#SecondaryButton {
                background: rgba(255, 255, 255, 26); color: #ffffff;
            }
            QWidget#BottomBar QPushButton#SecondaryButton:hover {
                background: rgba(255, 255, 255, 56);
            }
            QWidget#BottomBar QComboBox {
                background: rgba(255, 255, 255, 22); color: #ffffff;
                border: 1px solid rgba(255, 255, 255, 46);
            }
            QWidget#BottomBar QComboBox QAbstractItemView {
                background: #1d212b; color: #e6e8ee;
            }
            QWidget#BottomBar QSlider::groove:horizontal {
                background: rgba(255, 255, 255, 70);
            }
            QWidget#DetailPanel {
                background: rgba(12, 14, 19, 225);
                border: 1px solid #2a2f3a;
                border-radius: 12px;
            }
            QPushButton#PrimaryButton {
                background: #5865f2; color: #ffffff; border: none;
                border-radius: 7px; padding: 6px 14px; font-weight: bold;
            }
            QPushButton#PrimaryButton:hover { background: #6b77ff; }
            QPushButton#SecondaryButton {
                background: rgba(255, 255, 255, 24); color: #e6e8ee;
                border: none; border-radius: 7px; padding: 6px 12px;
            }
            QPushButton#SecondaryButton:hover { background: rgba(255, 255, 255, 46); }
            /* 开关型按钮（实时字幕 / TRT 超分 / 降噪）：和主窗口的「画面增强」同一个观感，
               关着是半透明小胶囊，开着是品牌蓝底白字加粗 + 亮边——和「播放/暂停」一个色，
               一眼就能分辨开没开（绿底在深色底上偏灰，容易被当成没开）。 */
            QPushButton#SwitchButton {
                background: rgba(255, 255, 255, 26); color: #e6e8ee;
                border: 1px solid rgba(255, 255, 255, 42); border-radius: 7px;
                padding: 6px 12px;
            }
            QPushButton#SwitchButton:hover { background: rgba(255, 255, 255, 56); }
            QPushButton#SwitchButton:checked {
                background: #5865f2; border: 1px solid #9aa4ff;
                color: #ffffff; font-weight: bold;
            }
            QPushButton#SwitchButton:checked:hover { background: #6b77ff; }
            QLineEdit {
                background: #252934; border: 1px solid #2a2f3a;
                border-radius: 7px; padding: 6px 9px; color: #e6e8ee;
            }
            QLineEdit:focus { border-color: #5865f2; }
            QComboBox {
                background: #252934; border: 1px solid #2a2f3a;
                border-radius: 7px; padding: 5px 8px; color: #e6e8ee;
            }
            QComboBox:hover { border-color: #5865f2; }
            QComboBox QAbstractItemView {
                background: #1d212b; color: #e6e8ee;
                selection-background-color: #5865f2;
            }
            QPlainTextEdit#LogView {
                background: #15181f; border: 1px solid #2a2f3a;
                border-radius: 8px; font-size: 12px; color: #c7ccd8;
            }
            QSlider::groove:horizontal {
                height: 4px; background: #3a3f4d; border-radius: 2px;
            }
            QSlider::sub-page:horizontal { background: #5865f2; border-radius: 2px; }
            QSlider::handle:horizontal {
                width: 12px; margin: -5px 0; border-radius: 6px; background: #ffffff;
            }
        )"));
    }
    else
    {
        setStyleSheet(QStringLiteral(R"(
            QDialog { background: #0c0e13; }
            QLabel#Muted { color: #5c6270; font-size: 12px; }
            QLabel#MetaLine { color: #333947; font-size: 12px; }
            QWidget#MpvCaption { background: #f6f7fa; border-bottom: 1px solid #e5e8ef; }
            QLabel#MpvCaptionTitle { color: #30343d; font-size: 12px; }
            QPushButton#MpvCaptionButton {
                background: transparent; border: none; border-radius: 6px;
                color: #3d434f; font-size: 12px;
            }
            QPushButton#MpvCaptionButton:hover { background: rgba(0, 0, 0, 26); }
            QPushButton#MpvCaptionButton:pressed { background: rgba(0, 0, 0, 48); }
            QWidget#SourceBar {
                background: #ffffff;
                border-bottom: 1px solid #e5e8ef;
            }
            /* 浮在画面上的控制条：无论明暗主题都用深色半透明（网页播放器就是这个观感） */
            QWidget#BottomBar {
                background: rgba(10, 12, 18, 120);
                border-radius: 12px;
            }
            QWidget#BottomBar QLabel { color: #e8ebf2; }
            QWidget#BottomBar QPushButton#SecondaryButton {
                background: rgba(255, 255, 255, 26); color: #ffffff;
            }
            QWidget#BottomBar QPushButton#SecondaryButton:hover {
                background: rgba(255, 255, 255, 56);
            }
            QWidget#BottomBar QComboBox {
                background: rgba(255, 255, 255, 22); color: #ffffff;
                border: 1px solid rgba(255, 255, 255, 46);
            }
            QWidget#BottomBar QComboBox QAbstractItemView {
                background: #1d212b; color: #e6e8ee;
            }
            QWidget#BottomBar QSlider::groove:horizontal {
                background: rgba(255, 255, 255, 70);
            }
            QWidget#DetailPanel {
                background: rgba(255, 255, 255, 240);
                border: 1px solid #dfe3ea;
                border-radius: 12px;
            }
            QPushButton#PrimaryButton {
                background: #5865f2; color: #ffffff; border: none;
                border-radius: 7px; padding: 6px 14px; font-weight: bold;
            }
            QPushButton#PrimaryButton:hover { background: #6b77ff; }
            QPushButton#SecondaryButton {
                background: #eef0f5; color: #252936;
                border: none; border-radius: 7px; padding: 6px 12px;
            }
            QPushButton#SecondaryButton:hover { background: #e2e6ef; }
            /* 开关型按钮：浅色主题下和主窗口「画面增强」同一套品牌蓝 */
            QPushButton#SwitchButton {
                background: #eef0f5; color: #252936;
                border: 1px solid #dde2ec; border-radius: 7px; padding: 6px 12px;
            }
            QPushButton#SwitchButton:hover { background: #e2e6ef; }
            QPushButton#SwitchButton:checked {
                background: #4f5bd5; border: 1px solid #5865f2;
                color: #ffffff; font-weight: bold;
            }
            QPushButton#SwitchButton:checked:hover { background: #0f7a4d; }
            QLineEdit {
                background: #ffffff; border: 1px solid #dfe3ea;
                border-radius: 7px; padding: 6px 9px; color: #1f2430;
            }
            QLineEdit:focus { border-color: #5865f2; }
            QComboBox {
                background: #ffffff; border: 1px solid #dfe3ea;
                border-radius: 7px; padding: 5px 8px; color: #1f2430;
            }
            QComboBox:hover { border-color: #5865f2; }
            QComboBox QAbstractItemView {
                background: #ffffff; color: #1f2430;
                selection-background-color: #dfe4ff;
            }
            QPlainTextEdit#LogView {
                background: #ffffff; border: 1px solid #dfe3ea;
                border-radius: 8px; font-size: 12px; color: #333947;
            }
            QSlider::groove:horizontal {
                height: 4px; background: #d7dce6; border-radius: 2px;
            }
            QSlider::sub-page:horizontal { background: #5865f2; border-radius: 2px; }
            QSlider::handle:horizontal {
                width: 12px; margin: -5px 0; border-radius: 6px; background: #5865f2;
            }
        )"));
    }

    // 图标颜色跟着深浅主题走，换主题时必须重画。
    updateCaptionIcons();
}

void MpvPlayerWindow::setDarkTheme(bool dark)
{
    m_dark = dark;
    applyStyle();
    ThemeManager::applyDarkTitleBar(this, dark);
}

void MpvPlayerWindow::appendLog(const QString& text)
{
    m_logView->appendPlainText(text);

    // 同时落进统一日志（%TEMP%\mediahub.log，tag=[ui]），
    // 出问题时进程崩了也能事后看，不用再翻第二个文件。
    AppLog::write("ui", text);
}

QString MpvPlayerWindow::shaderRoot() const
{
    QStringList candidates;

    const QString fromEnv = qEnvironmentVariable("MEDIAHUB_SHADER_DIR");
    if (!fromEnv.isEmpty())
    {
        candidates << fromEnv;
    }

    const QString appDir = QCoreApplication::applicationDirPath();
    candidates << appDir + QStringLiteral("/shaders/anime4k");
    candidates << appDir + QStringLiteral("/assets/shaders/anime4k");

    QDir dir(appDir);
    for (int i = 0; i < 6; ++i)
    {
        candidates << dir.absolutePath() + QStringLiteral("/assets/shaders/anime4k");
        if (!dir.cdUp())
        {
            break;
        }
    }

    for (const QString& path : candidates)
    {
        if (QFileInfo::exists(path + QStringLiteral("/Anime4K_Clamp_Highlights.glsl")))
        {
            return path;
        }
    }

    return QString();
}

void MpvPlayerWindow::startEngineIfNeeded()
{
    if (m_started)
    {
        return;
    }

    const WId host = m_videoHost->winId();
    const QString vo = m_voIndex < m_voCandidates.size()
        ? m_voCandidates.at(m_voIndex)
        : QString();

    if (!m_player.start(host, vo))
    {
        appendLog(m_player.lastError());
        return;
    }

    m_started = true;
    m_noVoTicks = 0;
    m_player.setVolume(m_volumeSlider->value());
    applyShaderPreset();
}

void MpvPlayerWindow::switchToNextVo()
{
    if (m_voIndex + 1 >= m_voCandidates.size())
    {
        appendLog(QStringLiteral("gpu-next / gpu 都建不起视频窗口，"
                                 "这台机器上嵌入播放暂时不可用。"));
        m_noVoTicks = 0;
        return;
    }

    ++m_voIndex;
    appendLog(QStringLiteral("当前 VO 建不出画面，改用 %1 重试")
                  .arg(m_voCandidates.at(m_voIndex)));

    m_player.stop();
    m_started = false;
    m_noVoTicks = 0;

    startEngineIfNeeded();

    if (m_player.isRunning() && !m_pendingUrl.isEmpty())
    {
        // 换 VO 要重放同一个片源；音轨只带当前这条候选，
        // 否则 m_pendingAudioUrl 里的 '|' 会被当成 URL 的一部分。
        const QString audio = m_audioCandidates.isEmpty()
            ? QString()
            : m_audioCandidates.at(qBound(0, m_audioCursor, m_audioCandidates.size() - 1));
        m_player.play(m_pendingUrl, m_pendingReferer, audio, m_pendingCookie);
        m_noAudioTicks = 0;
    }
}

void MpvPlayerWindow::applyShaderPreset()
{
    if (!m_started)
    {
        return;
    }

    // TensorRT 超分模式下画面已经是 4 倍放大的真实超分结果，
    // 再叠 Anime4K 只会二次加工，直接清空 shader 链。
    if (m_trtActive)
    {
        setShaderChain({});
        m_player.setPropertyString(QStringLiteral("scale"), QStringLiteral("bilinear"));
        m_player.setPropertyString(QStringLiteral("correct-downscaling"), QStringLiteral("yes"));
        m_scaleNote = QStringLiteral("TensorRT ×4 超分");
        m_infoLabel->setText(QStringLiteral("TensorRT 超分中…"));
        return;
    }

    const QString preset = (m_compareButton && m_compareButton->isChecked())
        ? QStringLiteral("off")
        : m_shaderCombo->currentData().toString();
    const QString root = shaderRoot();

    // 真人实拍档：不用 Anime4K（它是给动画线条训练的，对实拍几乎无效），
    // 走 mpv / libplacebo 自带的 EWA Lanczos + 去色带 + 轻锐化。
    if (preset == QStringLiteral("live"))
    {
        setShaderChain({});
        m_player.setPropertyString(QStringLiteral("scale"),
                                   QStringLiteral("ewa_lanczossharp"));
        m_player.setPropertyString(QStringLiteral("cscale"),
                                   QStringLiteral("ewa_lanczossharp"));
        m_player.setPropertyString(QStringLiteral("dscale"),
                                   QStringLiteral("mitchell"));
        m_player.setPropertyString(QStringLiteral("deband"), QStringLiteral("yes"));
        m_player.setPropertyString(QStringLiteral("deband-iterations"),
                                   QStringLiteral("2"));
        m_player.setPropertyString(QStringLiteral("deband-threshold"),
                                   QStringLiteral("48"));
        m_player.setPropertyString(QStringLiteral("sharpen"),
                                   QStringLiteral("1.0"));
        // 窗口比视频小的时候（1080p 视频在 1080p 窗口里很常见）走的是"缩小"，
        // 这时上面的 scale 根本用不上，真正影响观感的是 correct-downscaling：
        // 在线性光下缩小，能明显减少细发丝/文字边缘发灰、发糊。
        m_player.setPropertyString(QStringLiteral("correct-downscaling"),
                                   QStringLiteral("yes"));
        m_appliedPreset = QStringLiteral("live");
        m_scaleNote = QStringLiteral("锐化 + 去色带（不放大）");
        appendLog(QStringLiteral("已切换：真人实拍（EWA Lanczos + 去色带 + 锐化 1.0）"));
        if (m_targetHeight > 0)
        {
            appendLog(QStringLiteral("注意：这一档用的是 mpv 自带缩放器，只跟窗口，"
                                     "不按你选的 %1P 走；要固定输出分辨率请选 Anime4K 档")
                          .arg(m_targetHeight));
        }
        appendLog(QStringLiteral("mpv scale=%1 deband=%2 sharpen=%3")
                      .arg(m_player.getString(QStringLiteral("scale")),
                           m_player.getString(QStringLiteral("deband")),
                           m_player.getString(QStringLiteral("sharpen"))));
        return;
    }

    // 从实拍档切回 AI 档时把缩放器和锐化恢复默认，否则两种效果会叠在一起。
    m_player.setPropertyString(QStringLiteral("scale"),
                               QStringLiteral("bilinear"));
    m_player.setPropertyString(QStringLiteral("cscale"),
                               QStringLiteral("bilinear"));
    m_player.setPropertyString(QStringLiteral("dscale"),
                               QStringLiteral("bilinear"));
    m_player.setPropertyString(QStringLiteral("sharpen"),
                               QStringLiteral("0"));
    m_player.setPropertyString(QStringLiteral("correct-downscaling"),
                               QStringLiteral("no"));

    if (preset == QStringLiteral("off"))
    {
        setShaderChain({});
        m_appliedPreset = QStringLiteral("off");
        m_scaleNote.clear();
        m_cnnLayers = 0;
        appendLog(QStringLiteral("已关闭 shader 增强"));
        return;
    }

    if (root.isEmpty())
    {
        appendLog(QStringLiteral("找不到 Anime4K shader 目录（assets/shaders/anime4k），"
                                 "本档位不可用。"));
        setShaderChain({});
        return;
    }

    QString suffix;
    if (preset == QStringLiteral("auto"))
    {
        suffix = QStringLiteral("M");
    }
    else if (preset == QStringLiteral("s"))
    {
        suffix = QStringLiteral("S");
    }
    else if (preset == QStringLiteral("vl"))
    {
        suffix = QStringLiteral("VL");
    }
    else
    {
        suffix = QStringLiteral("M");
    }

    // 放大层数：一级 Upscale_CNN_x2 只放 2 倍，剩下的倍数原本交给 mpv 的缩放器，
    // 360p 全屏（约 4 倍）就成了"CNN 放到 2 倍 + 双线性再拉 2 倍"，最后那半截发糊。
    // 所以倍率超过 2.2 倍时叠第二级 Upscale_CNN，把整段放大都走 CNN。
    // 放大倍率：优先用用户指定的目标分辨率，没指定才跟窗口。
    const bool srcKnown = m_srcWidth > 1.0 && m_srcHeight > 1.0;
    double ratio = 1.0;
    if (m_targetHeight > 0)
    {
        if (!srcKnown)
        {
            appendLog(QStringLiteral("输出目标设成了 %1P，但还没拿到片源分辨率，先按窗口算")
                          .arg(m_targetHeight));
        }
        else
        {
            ratio = m_targetHeight / m_srcHeight;
        }
    }
    else if (m_targetHeight < 0)
    {
        // 原尺寸：不做超分处理（画面仍由播放器按窗口铺开，只是不额外加工）
        ratio = 1.0;
    }
    else if (srcKnown && m_viewWidth > 1.0 && m_viewHeight > 1.0)
    {
        ratio = qMax(m_viewWidth / m_srcWidth, m_viewHeight / m_srcHeight);
    }

    // 合理性检查：不合理的组合直接说清楚，别闷头按错的倍率跑。
    if (m_targetHeight > 0 && srcKnown)
    {
        if (m_targetHeight <= m_srcHeight * 1.02)
        {
            appendLog(QStringLiteral("目标 %1P 不比源（%2×%3）高，没有放大空间："
                                     "改走「修线条 + 高质量缩小」")
                          .arg(m_targetHeight)
                          .arg(static_cast<int>(m_srcWidth))
                          .arg(static_cast<int>(m_srcHeight)));
        }
        else if (ratio > 4.2)
        {
            appendLog(QStringLiteral("目标 %1P 需要 %2× 放大，超过 CNN 的 4× 上限："
                                     "两级 CNN 放 4 倍，剩下的零头交给 EWA Lanczos")
                          .arg(m_targetHeight)
                          .arg(ratio, 0, 'f', 2));
        }

        if (ratio >= 2.0 && m_srcHeight >= 700.0)
        {
            appendLog(QStringLiteral("提醒：%1×%2 源超到 %3P，等于每帧按 %4×%5 渲染，"
                                     "5060 上 60fps 大概保不住；掉帧会自动降档")
                          .arg(static_cast<int>(m_srcWidth))
                          .arg(static_cast<int>(m_srcHeight))
                          .arg(m_targetHeight)
                          .arg(static_cast<int>(qRound(m_srcWidth * ratio)))
                          .arg(static_cast<int>(qRound(m_srcHeight * ratio))));
        }
    }

    const bool downPath = (ratio < 1.02);
    // 1.02–1.5 倍这一档：CNN 最小也是 2 倍放，等于"先放到 2 倍再缩回目标"，
    // 代价翻好几倍、肉眼几乎无差，改用 EWA Lanczos Sharp 直接放到目标。
    const bool lanczosOnly = (ratio >= 1.02 && ratio < 1.5);
    const int layers = (ratio > 2.0) ? 2 : 1;
    m_cnnLayers = layers;

    // Anime4K v4 的标准链条：
    //   Clamp_Highlights → Restore_CNN（修线条/噪点）→ Upscale_CNN_x2（放大）
    // 只挂 Upscale 也能用，但 Restore 决定了线条干不干净。
    QStringList chain;
    chain << root + QStringLiteral("/Anime4K_Clamp_Highlights.glsl");

    if (preset == QStringLiteral("upscale_m"))
    {
        chain << root + QStringLiteral("/Anime4K_Upscale_CNN_x2_M.glsl");
        chain << root + QStringLiteral("/Anime4K_AutoDownscalePre_x2.glsl");
        setShaderChain(chain);
        m_appliedPreset = QStringLiteral("upscale_m");
        m_scaleNote = QStringLiteral("只放大 2×（CNN）");
        appendLog(QStringLiteral("已启用 Anime4K 只放大（%1 个 shader）")
                      .arg(chain.size() + (m_denoiseOn ? 1 : 0)));
        return;
    }

    if (preset == QStringLiteral("restore_m"))
    {
        chain << root + QStringLiteral("/Anime4K_Restore_CNN_M.glsl");
        setShaderChain(chain);
        m_appliedPreset = QStringLiteral("restore_m");
        m_scaleNote = QStringLiteral("只修线条不放大");
        appendLog(QStringLiteral("已启用 Anime4K 只修线条（%1 个 shader）")
                      .arg(chain.size() + (m_denoiseOn ? 1 : 0)));
        return;
    }

    chain << root + QStringLiteral("/Anime4K_Restore_CNN_%1.glsl").arg(suffix);

    // 尺寸守卫：源分辨率不小于窗口时，Upscale + AutoDownscalePre 等于
    // "先放大到 4K 再缩回窗口"，白烧 GPU 还看不出区别（这正是之前
    // "1080p 源在 720p 窗口里 Anime4K 没效果"的根因）。
    // 这种情况不放大，改走"修线条 + 线性光缩小 + 轻锐化"——1080p 缩进
    // 1080p 窗口时，真正影响观感的是缩小的锐度，而不是放大。
    // 尺寸守卫：只有「自动（跟窗口）」模式才看窗口。
    // 用户明确指定了目标分辨率时，按目标算，不管窗口多大。
    const bool windowGuard = (m_targetHeight == 0) && m_sourceGuard;
    if (windowGuard || downPath || lanczosOnly)
    {
        m_player.setPropertyString(QStringLiteral("scale"),
                                   QStringLiteral("ewa_lanczossharp"));
        m_player.setPropertyString(QStringLiteral("cscale"),
                                   QStringLiteral("ewa_lanczossharp"));
        m_player.setPropertyString(QStringLiteral("dscale"),
                                   QStringLiteral("mitchell"));
        m_player.setPropertyString(QStringLiteral("correct-downscaling"),
                                   QStringLiteral("yes"));
        m_player.setPropertyString(QStringLiteral("sharpen"),
                                   QStringLiteral("0.5"));
        setShaderChain(chain);

        if (windowGuard)
        {
            m_appliedPreset = preset + QStringLiteral("/down");
            m_scaleNote = QStringLiteral("1.0× 无需放大");
            appendLog(QStringLiteral("源分辨率≥窗口：跳过 Anime4K 放大，"
                                     "只保留 Restore 修线条 + 线性光缩小 + 锐化 0.5"));
        }
        else if (m_targetHeight > 0)
        {
            m_appliedPreset = preset;
            m_scaleNote = QStringLiteral("目标 %1P · %2× EWA 缩放")
                              .arg(m_targetHeight)
                              .arg(ratio, 0, 'f', 2);
            appendLog(QStringLiteral("按目标 %1P：倍率 %2×，跳过 CNN（2 倍放再缩回不划算），"
                                     "走 Restore 修线 + EWA Lanczos + 锐化 0.5")
                          .arg(m_targetHeight)
                          .arg(ratio, 0, 'f', 2));
        }
        else
        {
            m_appliedPreset = preset;
            m_scaleNote = QStringLiteral("原尺寸（不做超分）");
            appendLog(QStringLiteral("输出选了原尺寸：不放大、不超分，"
                                     "只保留 Restore 修线 + 锐化"));
        }
        return;
    }

    for (int i = 0; i < layers; ++i)
    {
        chain << root + QStringLiteral("/Anime4K_Upscale_CNN_x2_%1.glsl").arg(suffix);
    }

    // 源分辨率高于输出（例如 1080p 源在 1080p 窗口里播放）时，
    // 直接放大反而会先变成 4K 再缩回来。AutoDownscalePre 负责先降一档。
    chain << root + QStringLiteral("/Anime4K_AutoDownscalePre_x2.glsl");

    // 剩下没被 2 的幂覆盖的零头（例如 3.0 倍时 CNN 放 4 倍再缩回）
    // 交给 EWA Lanczos，不要用双线性，否则 CNN 修好的边会被糊回去。
    m_player.setPropertyString(QStringLiteral("scale"),
                               QStringLiteral("ewa_lanczossharp"));
    m_player.setPropertyString(QStringLiteral("cscale"),
                               QStringLiteral("ewa_lanczossharp"));
    m_player.setPropertyString(QStringLiteral("dscale"),
                               QStringLiteral("mitchell"));
    m_player.setPropertyString(QStringLiteral("correct-downscaling"),
                               QStringLiteral("yes"));

    setShaderChain(chain);
    m_appliedPreset = preset;
    m_scaleNote = QStringLiteral("放大 %1×（CNN×%2 层）")
                      .arg(ratio, 0, 'f', 1)
                      .arg(layers);
    appendLog(QStringLiteral("已启用 Anime4K %1 档（%2 个 shader，放大 %3× / %4 层）")
                  .arg(suffix,
                       QString::number(chain.size() + (m_denoiseOn ? 1 : 0)),
                       QString::number(ratio, 'f', 2),
                       QString::number(layers)));
    appendLog(QStringLiteral("mpv glsl-shaders = %1")
                  .arg(m_player.getString(QStringLiteral("glsl-shaders"))));
}

void MpvPlayerWindow::updateSourceGuard(double sourceWidth, double sourceHeight)
{
    if (!m_videoHost || sourceWidth < 2.0 || sourceHeight < 2.0)
    {
        return;
    }

    // 用画面区的实际尺寸比较（全屏时画面变大，判定跟着变）。
    // 必须换成物理像素：Qt 的 width() 是逻辑像素，系统缩放 125% 时
    // 2048 逻辑宽其实对应 2560 物理像素。拿逻辑像素和 1920 的片源比，
    // 会得出"源比窗口大"的错误结论——1080p 片源在 2K 屏上就永远不放大。
    const double dpr = m_videoHost->devicePixelRatioF() > 0.0
        ? m_videoHost->devicePixelRatioF()
        : 1.0;
    const double viewWidth = m_videoHost->width() * dpr;
    const double viewHeight = m_videoHost->height() * dpr;
    if (viewWidth < 2.0 || viewHeight < 2.0)
    {
        return;
    }

    // 记下这轮的源尺寸和画面区尺寸，applyShaderPreset 用它算"要放大几倍"，
    // 从而决定叠一级还是两级 CNN 放大。
    m_srcWidth = sourceWidth;
    m_srcHeight = sourceHeight;
    m_viewWidth = viewWidth;
    m_viewHeight = viewHeight;

    // 迟滞：进入用 0.99，退出用 0.90，避免拖窗口时在边界反复重挂 shader。
    const bool want = m_sourceGuard
        ? (sourceWidth >= viewWidth * 0.90 && sourceHeight >= viewHeight * 0.90)
        : (sourceWidth >= viewWidth * 0.99 && sourceHeight >= viewHeight * 0.99);

    if (want == m_sourceGuard)
    {
        return;
    }

    m_sourceGuard = want;
    appendLog(want
                  ? QStringLiteral("画面不需要放大（%1×%2 源 / %3×%4 窗口），已切到缩小路径")
                        .arg(static_cast<int>(sourceWidth))
                        .arg(static_cast<int>(sourceHeight))
                        .arg(static_cast<int>(viewWidth))
                        .arg(static_cast<int>(viewHeight))
                  : QStringLiteral("窗口大于片源，恢复 Anime4K 放大"));
    applyShaderPreset();
}

void MpvPlayerWindow::checkAutoDowngrade(double dropped)
{
    // 250ms 一轮轮询，12 轮 ≈ 3 秒一个统计窗口。
    if (m_dropBaseline < 0.0 || dropped < m_dropBaseline)
    {
        m_dropBaseline = dropped;
        m_dropTicks = 0;
        return;
    }

    if (++m_dropTicks < 12)
    {
        return;
    }

    const double delta = dropped - m_dropBaseline;
    m_dropBaseline = dropped;
    m_dropTicks = 0;

    // 3 秒内丢 15 帧以上（≈5 帧/秒）才算真掉帧，不看单帧抖动。
    if (delta < 15.0 || m_downgradeCount >= 2 || !m_shaderCombo)
    {
        return;
    }

    const QString preset = m_shaderCombo->currentData().toString();
    QString next;
    if (preset == QStringLiteral("auto") || preset == QStringLiteral("vl"))
    {
        next = QStringLiteral("m");
    }
    else if (preset == QStringLiteral("m"))
    {
        next = QStringLiteral("s");
    }
    else if (preset == QStringLiteral("s"))
    {
        next = QStringLiteral("live");
    }
    else
    {
        return;   // 真人实拍 / 关闭 / 只放大：降无可降
    }

    const int index = m_shaderCombo->findData(next);
    if (index < 0)
    {
        return;
    }

    ++m_downgradeCount;
    m_autoDowngraded = true;
    appendLog(QStringLiteral("持续掉帧（3 秒 %1 帧），自动降档 %2 → %3")
                  .arg(static_cast<int>(delta))
                  .arg(preset, next));
    m_shaderCombo->setCurrentIndex(index);   // 走 currentIndexChanged → applyShaderPreset
}

void MpvPlayerWindow::updateInfoBar(double width,
                                    double height,
                                    double fps,
                                    double dropped)
{
    if (!m_infoLabel)
    {
        return;
    }

    bool downOnly = false;
    QString preset = m_appliedPreset;
    if (preset.endsWith(QStringLiteral("/down")))
    {
        downOnly = true;
        preset.chop(5);
    }

    QString presetText;
    if (preset == QStringLiteral("live"))
    {
        presetText = QStringLiteral("真人实拍");
    }
    else if (preset == QStringLiteral("s"))
    {
        presetText = QStringLiteral("Anime4K S");
    }
    else if (preset == QStringLiteral("auto"))
    {
        presetText = QStringLiteral("自动放大");
    }
    else if (preset == QStringLiteral("vl"))
    {
        presetText = QStringLiteral("Anime4K VL");
    }
    else if (preset == QStringLiteral("upscale_m"))
    {
        presetText = QStringLiteral("Anime4K 只放大");
    }
    else if (preset == QStringLiteral("restore_m"))
    {
        presetText = QStringLiteral("Anime4K 只修线");
    }
    else if (preset == QStringLiteral("m"))
    {
        presetText = QStringLiteral("Anime4K M");
    }
    else
    {
        presetText = QStringLiteral("关闭");
    }

    QString text = QStringLiteral("%1×%2 · %3 fps · %4 · 丢帧 %5")
                       .arg(static_cast<int>(width))
                       .arg(static_cast<int>(height))
                       .arg(fps, 0, 'f', 1)
                       .arg(presetText)
                       .arg(static_cast<int>(dropped));

    if (downOnly)
    {
        text += QStringLiteral(" · 源≥窗口未放大");
    }
    else if (!m_scaleNote.isEmpty())
    {
        text += QStringLiteral(" · ") + m_scaleNote;
    }
    if (m_autoDowngraded)
    {
        text += QStringLiteral(" · 已自动降档");
    }

    m_infoLabel->setText(text);
}

void MpvPlayerWindow::playSource(const QString& url,
                                 const QString& referer,
                                 const QString& title,
                                 const QString& audioUrl,
                                 const QString& cookie,
                                 const QString& videoCandidates)
{
    const QString trimmed = url.trimmed();
    if (trimmed.isEmpty())
    {
        appendLog(QStringLiteral("片源地址为空。"));
        return;
    }

    // 换片源时先收掉 TRT 超分子进程，避免它继续往旧流里写帧。
    if (m_trtActive && trimmed != m_trtFile)
    {
        stopTrtUpscale();
    }

    if (trimmed.startsWith(QStringLiteral("blob:"), Qt::CaseInsensitive))
    {        appendLog(QStringLiteral("这是网页播放器内部的 MSE 流（blob:），"
                                 "只有浏览器自己认识，mpv 无法直接打开。"));
        m_titleLabel->setText(QStringLiteral("该视频使用 blob: 流，无法交给 mpv"));
        return;
    }

    m_urlEdit->setText(trimmed);
    m_titleLabel->setText(title.isEmpty() ? trimmed : title);

    // 新片源从 0 开始：上一个文件的进度条残值不要留在界面上。
    m_seeking = false;
    if (m_resumePosition <= 0.0)
    {
        // 用户主动换了片源（不是自动重连），卡顿计数清零。
        m_recoverAttempts = 0;
        m_stallTicks = 0;
        m_lastPosition = -1.0;

        // 换片源：降档计数与丢帧基线重新开始，别把上一部片子的结论算到新片源上。
        m_dropBaseline = -1.0;
        m_dropTicks = 0;
        m_downgradeCount = 0;
        m_autoDowngraded = false;
    }
    if (m_seekSlider)
    {
        m_seekSlider->setValue(0);
    }

    // 换片源时在日志里划一道线，避免上一次的日志看得人糊涂。
    if (m_logView && !m_logView->toPlainText().trimmed().isEmpty())
    {
        appendLog(QStringLiteral("───── 新片源 ─────"));
    }

    startEngineIfNeeded();
    if (!m_player.isRunning())
    {
        return;
    }

    // 本地文件转成 file:// 交给 mpv。
    QString target = trimmed;
    if (QFileInfo(trimmed).exists() && QFileInfo(trimmed).isAbsolute())
    {
        target = QUrl::fromLocalFile(trimmed).toString(QUrl::FullyEncoded);
    }

    // 音轨候选：主窗口把 baseUrl / backup_url 用 '|' 拼好传进来。
    // 必须先拆开再交给 mpv：loadfile 的 audio-file= 是文件级选项，
    // 里面混进 '|' 会被选项解析器判成 invalid parameter，整个片源都加载不了。
    m_audioCandidates = audioUrl.split(QLatin1Char('|'), Qt::SkipEmptyParts);
    for (QString& item : m_audioCandidates)
    {
        item = item.trimmed();
    }
    m_audioCandidates.removeAll(QString());
    m_audioCursor = 0;
    m_noAudioTicks = 0;

    m_isLive = target.contains(QStringLiteral("live-bvc"), Qt::CaseInsensitive)
        || target.contains(QStringLiteral("live_"), Qt::CaseInsensitive)
        || target.contains(QStringLiteral("/live/"), Qt::CaseInsensitive)
        || target.endsWith(QStringLiteral(".flv"), Qt::CaseInsensitive)
        || target.contains(QStringLiteral(".m3u8"), Qt::CaseInsensitive);

    if (m_seekSlider)
    {
        m_seekSlider->setEnabled(!m_isLive);
        if (m_isLive)
        {
            m_seekSlider->setValue(0);
        }
    }

    // 断点续播：只有"用户换了片源"才重置状态；
    // 自动重连（m_resumePosition > 0）不能把续播再触发一遍。
    if (m_resumePosition <= 0.0)
    {
        m_resumeUrl = trimmed;
        m_resumeApplied = false;
        m_resumeTicks = 0;
    }

    m_player.play(target, referer,
                  m_audioCandidates.isEmpty() ? QString() : m_audioCandidates.first(),
                  cookie);
    m_player.setVolume(m_volumeSlider->value());

    // 换片源后 mpv 的字幕轨会被清空，把用户手动挂过的字幕再补一次。
    if (!m_manualSubs.isEmpty())
    {
        const QStringList subs = m_manualSubs;
        QTimer::singleShot(1500, this, [this, subs]()
        {
            if (!m_player.isRunning() || !m_player.hasLoadedFile())
            {
                return;
            }

            for (const QString& sub : subs)
            {
                if (QFileInfo::exists(sub))
                {
                    m_player.command({ QStringLiteral("sub-add"), sub, QStringLiteral("select") });
                }
            }
        });
    }

    // 实时字幕是外部挂的字幕轨，换源后同样会被清空，补一次。
    if (m_liveSubProc)
    {
        QTimer::singleShot(1800, this, [this]()
        {
            if (m_liveSubProc && m_player.isRunning() && m_player.hasLoadedFile())
            {
                // 换源会把外挂字幕轨清掉，这里只把状态复位，真正挂载交给下面的轮询，
                // 否则轮询那边会再挂一次，画面上会出现两层同样的字。
                m_liveSubStamp.clear();
                m_liveSubAttached = false;
            }
        });
    }

    // 视频换源候选：第一条已经交给 mpv 了，剩下的按顺序备用。    m_videoCandidates.clear();
    m_videoCursor = 0;
    for (const QString& item : videoCandidates.split(QLatin1Char('|'), Qt::SkipEmptyParts))
    {
        const QString trimmedItem = item.trimmed();
        if (!trimmedItem.isEmpty() && !m_videoCandidates.contains(trimmedItem))
        {
            m_videoCandidates << trimmedItem;
        }
    }
    if (!m_videoCandidates.isEmpty())
    {
        appendLog(QStringLiteral("视频源候选 %1 条（主地址 + CDN 备用 + 同档其它编码）")
                      .arg(m_videoCandidates.size()));
        armLoadWatchdog();
    }

    // 把焦点从地址栏拿走，否则空格 / ←→ 会被输入框吃掉（表现为快捷键没反应）。
    if (m_videoHost)
    {
        m_videoHost->setFocus(Qt::OtherFocusReason);
    }

    // 记下来：VO 切换后要重新加载同一个片源。
    m_pendingUrl = target;
    m_pendingReferer = referer;
    m_pendingTitle = title;
    m_pendingAudioUrl = audioUrl;
    m_pendingCookie = cookie;
}

QString MpvPlayerWindow::currentSource() const
{
    return m_urlEdit->text().trimmed();
}

QString MpvPlayerWindow::infoSnapshot() const
{
    return m_infoLabel ? m_infoLabel->text() : QString();
}

QString MpvPlayerWindow::statisticsSnapshot() const
{
    return m_statLabel ? m_statLabel->text() : QString();
}

void MpvPlayerWindow::setShaderPreset(int index)
{
    if (m_shaderCombo && index >= 0 && index < m_shaderCombo->count())
    {
        m_shaderCombo->setCurrentIndex(index);
    }
}

void MpvPlayerWindow::setTargetHeight(int height)
{
    if (!m_targetCombo)
    {
        return;
    }
    for (int i = 0; i < m_targetCombo->count(); ++i)
    {
        if (m_targetCombo->itemData(i).toInt() == height)
        {
            m_targetCombo->setCurrentIndex(i);   // 走信号 → applyShaderPreset
            return;
        }
    }
}

void MpvPlayerWindow::togglePlayPause()
{
    startEngineIfNeeded();
    m_player.togglePause();
}

void MpvPlayerWindow::saveResumePosition()
{
    if (m_isLive || m_resumeUrl.isEmpty() || !m_player.hasLoadedFile())
    {
        return;
    }

    const double position = m_player.getDouble(QStringLiteral("time-pos"));
    const double duration = m_player.getDouble(QStringLiteral("duration"));
    if (position > 0.0 && duration > 0.0)
    {
        ResumeStore::instance().save(m_resumeUrl, position, duration, m_pendingTitle);
    }
}

void MpvPlayerWindow::stopPlayback()
{
    // 停止前把当前位置记下来，下次打开才能接着看。
    saveResumePosition();

    stopTrtUpscale();
    m_player.stopPlayback();
    m_titleLabel->setText(QStringLiteral("已停止"));

    m_audioCandidates.clear();
    m_audioCursor = 0;
    m_noAudioTicks = 0;

    if (m_loadWatchdog)
    {
        m_loadWatchdog->stop();
    }
    m_videoCandidates.clear();
    m_videoCursor = 0;

    if (m_seekSlider)
    {
        m_seekSlider->setValue(0);
    }
    if (m_timeLabel)
    {
        m_timeLabel->setText(QStringLiteral("00:00 / 00:00"));
    }
}

void MpvPlayerWindow::seekToSeconds(double seconds)
{
    // 直播流没有可 seek 的时间轴，滑块已禁用，这里也直接忽略。
    if (!m_player.isRunning() || !m_player.hasLoadedFile() || m_isLive)
    {
        return;
    }

    m_player.seekAbsolute(seconds);
    updateStatistics();
}

bool MpvPlayerWindow::saveFrameTo(const QString& path)
{
    if (!m_player.isRunning() || !m_player.hasLoadedFile())
    {
        return false;
    }

    QFile::remove(path);
    // 必须是 "window" 而不是 "video"：
    //   video  = 按视频原始分辨率出图，缩放和输出阶段的处理都看不到；
    //   window = 按窗口里真正显示的样子出图，才反映"放大到屏幕后"的效果。
    m_player.command({ QStringLiteral("screenshot-to-file"),
                       path,
                       QStringLiteral("window") });
    return true;
}

void MpvPlayerWindow::cycleAudioTrack()
{
    if (!m_player.isRunning() || !m_player.hasLoadedFile())
    {
        appendLog(QStringLiteral("还没有播放中的文件，无法切换音轨。"));
        return;
    }

    m_player.command({ QStringLiteral("cycle"), QStringLiteral("aid") });

    const QString aid = m_player.getString(QStringLiteral("aid"));
    const QString codec = m_player.getString(QStringLiteral("audio-codec-name"));
    appendLog(QStringLiteral("切换音轨 → %1（%2）")
                  .arg(aid.isEmpty() ? QStringLiteral("无") : QStringLiteral("#") + aid,
                       codec.isEmpty() ? QStringLiteral("无音轨") : codec));
}

// ---- 字幕 ----

bool MpvPlayerWindow::liveSubtitleOn() const
{
    return m_liveSubProc != nullptr;
}

void MpvPlayerWindow::restartLiveSubtitleIfRunning()
{
    if (!m_liveSubProc)
    {
        return;
    }
    // toggle 的关闭分支是同步的（kill + waitForFinished），所以关完能立刻再开。
    toggleLiveSubtitle();
    toggleLiveSubtitle();
    appendLog(QStringLiteral("实时字幕：样式已更新，识别助手已按新样式重启"));
}

// 字幕助手进程和模型都按 exe 相对路径找，开发目录/打包目录都能命中
static QString resDirCandidates(const QString& rel)
{
    QStringList roots;
    const QString appDir = QCoreApplication::applicationDirPath();
    roots << appDir;
    // 一路往上找 6 级：ninja 的 exe 在 out/build/ninja-rel/MediaHub，
    // VS 的 exe 在 out/build/x64-debug/MediaHub/Debug（深一层），
    // 模型（models/asr）只放在仓库根一份，所以必须够深。
    QString up = appDir;
    for (int i = 0; i < 6; ++i)
    {
        up += QStringLiteral("/..");
        roots << up;
    }
    for (const QString& r : roots)
    {
        const QString p = QDir::cleanPath(r + QLatin1Char('/') + rel);
        if (QFileInfo::exists(p))
        {
            return p;
        }
    }
    return QString();
}

void MpvPlayerWindow::toggleLiveSubtitle()
{
    if (m_liveSubProc)
    {
        if (m_liveSubReload)
        {
            m_liveSubReload->stop();
        }
        // 先把指针挪走再收进程：waitForFinished 会回来跑 finished 回调，
        // 那边如果还按"正常退出"处理，会跟这里的清理打架（实测表现为关窗后进程不退出）。
        QProcess* proc = m_liveSubProc;
        m_liveSubProc = nullptr;
        proc->disconnect(this);
        proc->kill();
        proc->waitForFinished(1500);
        proc->deleteLater();
        if (m_player.isRunning())
        {
            m_player.command({ QStringLiteral("sub-remove") });
        }
        if (m_liveSubButton)
        {
            m_liveSubButton->setChecked(false);
        }
        appendLog(QStringLiteral("实时字幕：已关闭"));
        return;
    }

    const QString helper = resDirCandidates(QStringLiteral("asr/MediaHubAsr.exe"));
    if (helper.isEmpty())
    {
        appendLog(QStringLiteral("实时字幕：找不到 MediaHubAsr.exe（应和 MediaHub.exe 放在一起）"));
        if (m_liveSubButton)
        {
            m_liveSubButton->setChecked(false);
        }
        return;
    }
    const QString model = resDirCandidates(QStringLiteral("models/asr/streaming-zipformer-zh-int8-2025-06-30"));
    if (model.isEmpty())
    {
        appendLog(QStringLiteral("实时字幕：找不到语音模型 models/asr/streaming-zipformer-zh-int8-2025-06-30"));
        if (m_liveSubButton)
        {
            m_liveSubButton->setChecked(false);
        }
        return;
    }

    // 标点模型（可选）：有就交给助手给每句补「，。？！」，没有就退回只补句号。
    // 优先用 int8（72MB，CPU 推理约几十毫秒），没有再找 fp32 那份。
    QString punctModel;
    for (const QString& rel : { QStringLiteral("models/punct/sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8/model.int8.onnx"),
                                QStringLiteral("models/punct/sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12/model.onnx") })
    {
        punctModel = resDirCandidates(rel);
        if (!punctModel.isEmpty())
        {
            break;
        }
    }

    m_liveSubAss = QDir::tempPath() + QStringLiteral("/mediahub_live_sub.ass");
    QFile::remove(m_liveSubAss);
    m_liveSubStamp.clear();

    m_liveSubProc = new QProcess(this);
    m_liveSubProc->setProgram(helper);
    // --pid 传自己的 PID：识别进程只抓本进程树（libmpv 在同一进程里渲染音频），
    // 系统其它声音不会被识别进去。老系统上不支持进程环回时它会自己回落到设备环回。
    m_liveSubProc->setArguments({ QStringLiteral("--model"), model,
                                  QStringLiteral("--ass"), m_liveSubAss,
                                  QStringLiteral("--subfont"), AppSettings::instance().liveSubtitleFont(),
                                  QStringLiteral("--subsize"),
                                  QString::number(AppSettings::instance().liveSubtitleFontSize()),
                                  QStringLiteral("--submargin"),
                                  QString::number(AppSettings::instance().liveSubtitleMarginBottom()),
                                  QStringLiteral("--pid"),
                                  QString::number(QCoreApplication::applicationPid()) });
    if (!punctModel.isEmpty())
    {
        m_liveSubProc->setArguments(m_liveSubProc->arguments()
                                    << QStringLiteral("--punct") << punctModel);
        appendLog(QStringLiteral("实时字幕：标点模型 ") + QFileInfo(punctModel).fileName());
    }
    else
    {
        appendLog(QStringLiteral("实时字幕：没找到标点模型，字幕只补句号（models/punct）"));
    }
    m_liveSubProc->setWorkingDirectory(QFileInfo(helper).absolutePath());
    QObject::connect(m_liveSubProc, &QProcess::readyReadStandardOutput, this,
                     [this]()
                     {
                         const QString out = QString::fromUtf8(m_liveSubProc->readAllStandardOutput());
                         for (const QString& line : out.split(QLatin1Char('\n')))
                         {
                             const QString trimmed = line.trimmed();
                             if (trimmed.isEmpty())
                             {
                                 continue;
                             }
                             appendLog(QStringLiteral("[asr] ") + trimmed);

                             // 峰值一直是 0 = 根本没抓到声音：多半是输出设备音量为 0 / 静音，
                             // 或者声音走的是耳机、HDMI 这些别的设备。不提示的话用户只会觉得"字幕坏了"。
                             if (trimmed.contains(QStringLiteral("[状态]")))
                             {
                                 if (trimmed.contains(QStringLiteral("峰值 0.000")))
                                 {
                                     if (++m_liveSubSilentChecks == 2)
                                     {
                                         appendLog(QStringLiteral(
                                             "实时字幕：没听到声音。检查系统输出设备的音量和静音状态，"
                                             "或确认声音是从默认设备放出来的。"));
                                     }
                                 }
                                 else
                                 {
                                     m_liveSubSilentChecks = 0;
                                 }
                             }
                         }
                     });
    QObject::connect(m_liveSubProc, &QProcess::finished, this,
                     [this](int code, QProcess::ExitStatus st)
                     {
                         appendLog(QStringLiteral("实时字幕：识别进程退出 code=%1 status=%2")
                                       .arg(code).arg(int(st)));
                         if (m_liveSubReload)
                         {
                             m_liveSubReload->stop();
                         }
                         if (m_liveSubButton)
                         {
                             m_liveSubButton->setChecked(false);
                         }
                         if (m_liveSubProc)
                         {
                             m_liveSubProc->deleteLater();
                             m_liveSubProc = nullptr;
                         }
                     });
    m_liveSubProc->start();
    if (!m_liveSubProc->waitForStarted(3000))
    {
        appendLog(QStringLiteral("实时字幕：识别进程启动失败（%1）").arg(m_liveSubProc->errorString()));
        delete m_liveSubProc;
        m_liveSubProc = nullptr;
        if (m_liveSubButton)
        {
            m_liveSubButton->setChecked(false);
        }
        return;
    }

    // ASS 文件由子进程写，靠文件变化驱动 sub-reload
    if (!m_liveSubReload)
    {
        m_liveSubReload = new QTimer(this);
        m_liveSubReload->setInterval(150);
        QObject::connect(m_liveSubReload, &QTimer::timeout, this,
                         [this]()
                         {
                             QFile f(m_liveSubAss);
                             if (!f.exists())
                             {
                                 return;
                             }
                             const QDateTime mt = QFileInfo(m_liveSubAss).lastModified();
                             if (mt.toMSecsSinceEpoch() < 1)
                             {
                                 return;
                             }
                             const QByteArray stamp = QByteArray::number(qint64(f.size()))
                                 + ':' + QByteArray::number(mt.toMSecsSinceEpoch());
                             if (stamp == m_liveSubStamp)
                             {
                                 return;
                             }
                             m_liveSubStamp = stamp;
                             if (m_player.isRunning())
                             {
                                 if (!m_liveSubAttached)
                                 {
                                     m_player.command({ QStringLiteral("sub-add"), m_liveSubAss,
                                                        QStringLiteral("select"),
                                                        QStringLiteral("实时字幕") });
                                     m_liveSubAttached = true;
                                 }
                                 else
                                 {
                                     m_player.command({ QStringLiteral("sub-reload") });
                                 }
                             }
                         });
    }
    m_liveSubReload->start();

    m_liveSubButton->setChecked(true);
    appendLog(QStringLiteral("实时字幕：已开启（进程 %1，模型 %2）")
                  .arg(QFileInfo(helper).fileName(), QFileInfo(model).fileName()));
}
void MpvPlayerWindow::openSubtitleFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("选择字幕文件"),
        QString(),
        QStringLiteral("字幕文件 (*.srt *.ass *.ssa *.vtt *.sub *.lrc);;所有文件 (*)"));

    if (path.isEmpty())
    {
        return;
    }

    addSubtitle(path);
}

void MpvPlayerWindow::addSubtitle(const QString& path)
{
    if (path.isEmpty() || !QFileInfo::exists(path))
    {
        return;
    }

    const QString native = QDir::toNativeSeparators(path);

    if (!m_player.isRunning() || !m_player.hasLoadedFile())
    {
        if (!m_manualSubs.contains(native))
        {
            m_manualSubs.append(native);
        }

        appendLog(QStringLiteral("字幕已记下（%1），开始播放后自动挂上。")
                      .arg(QFileInfo(path).fileName()));
        return;
    }

    // sub-add 的第 3 个参数：select = 立刻选中这条字幕。
    m_player.command({ QStringLiteral("sub-add"), native, QStringLiteral("select") });

    if (!m_manualSubs.contains(native))
    {
        m_manualSubs.append(native);
    }

    appendLog(QStringLiteral("已挂字幕：%1").arg(QFileInfo(path).fileName()));
}

void MpvPlayerWindow::cycleSubtitleTrack()
{
    if (!m_player.isRunning() || !m_player.hasLoadedFile())
    {
        appendLog(QStringLiteral("还没有播放中的文件，无法切换字幕。"));
        return;
    }

    // cycle sid 会在「所有字幕轨 → no（关闭）」之间循环，正是想要的行为。
    m_player.command({ QStringLiteral("cycle"), QStringLiteral("sid") });

    const QString sid = m_player.getString(QStringLiteral("sid"));
    const QString title = m_player.getString(QStringLiteral("current-tracks/sub/title"));

    if (sid.isEmpty() || sid == QStringLiteral("no"))
    {
        appendLog(QStringLiteral("字幕：已关闭"));
        return;
    }

    appendLog(QStringLiteral("字幕 → 轨道 #%1%2")
                  .arg(sid,
                       title.isEmpty() ? QString() : QStringLiteral("（") + title + QStringLiteral("）")));
}

// ---- 倍速 ----

void MpvPlayerWindow::setPlaybackSpeed(double speed)
{
    if (speed <= 0.0)
    {
        return;
    }

    m_speed = speed;

    if (m_player.isRunning())
    {
        m_player.setPropertyString(QStringLiteral("speed"), QString::number(speed, 'g', 3));
    }

    appendLog(QStringLiteral("倍速：%1×").arg(speed, 0, 'g', 3));

    // 自检：把 mpv 真正存下来的值打回日志文件，便于排查"拖了但没生效"。
    if (m_player.isRunning())
    {
        m_player.command({ QStringLiteral("print-text"),
                           QStringLiteral("MEDIAHUB_SPEED=")
                               + m_player.getString(QStringLiteral("speed")) });
    }

    if (m_speedCombo)
    {
        // 快捷键改的速度也要反映到下拉框上（找不到就临时插一条）。
        int index = -1;
        for (int i = 0; i < m_speedCombo->count(); ++i)
        {
            if (qFuzzyCompare(m_speedCombo->itemData(i).toDouble(), speed))
            {
                index = i;
                break;
            }
        }

        QSignalBlocker blocker(m_speedCombo);

        if (index < 0)
        {
            m_speedCombo->addItem(QStringLiteral("%1×").arg(speed, 0, 'g', 3), speed);
            index = m_speedCombo->count() - 1;
        }

        m_speedCombo->setCurrentIndex(index);
    }

    appendLog(QStringLiteral("播放速度：%1×").arg(speed, 0, 'g', 3));
}

// 主音轨地址被 CDN 节点拒掉时（B 站音频常和视频不在同一个 mcdn 节点），
// 依次用 audio-add 挂候选里的下一条，用户不用重新点一遍「高画质」。
void MpvPlayerWindow::tryNextAudioCandidate()
{
    if (m_audioCursor + 1 >= m_audioCandidates.size())
    {
        appendLog(QStringLiteral("所有音轨候选都试过了，仍然没声音"
                                 "（节点全被拒，稍后重新解析一次通常就好）。"));
        return;
    }

    ++m_audioCursor;
    m_noAudioTicks = 0;
    const QString url = m_audioCandidates.at(m_audioCursor);

    appendLog(QStringLiteral("音轨没加载上，改用候选 %1/%2")
                  .arg(m_audioCursor + 1)
                  .arg(m_audioCandidates.size()));

    // 第二个参数 select：挂上以后立刻切到这条轨。
    m_player.command({ QStringLiteral("audio-add"), url, QStringLiteral("select") });
}

// 换源：B 站同一条流有好几个 CDN 节点，主地址被拒（403 / TLS 断流）或
// 这个编码本机解不出来时，7 秒内没有 "文件已加载" 就自动换下一条候选。
void MpvPlayerWindow::armLoadWatchdog()
{
    if (!m_loadWatchdog)
    {
        m_loadWatchdog = new QTimer(this);
        m_loadWatchdog->setSingleShot(true);
        m_loadWatchdog->setInterval(7000);
        QObject::connect(m_loadWatchdog, &QTimer::timeout, this, [this]() {
            if (!m_player.isRunning() || m_player.hasLoadedFile())
            {
                return;
            }
            appendLog(QStringLiteral("主地址 7 秒没加载上，自动换源…"));
            tryNextVideoCandidate();
        });
    }
    m_loadWatchdog->start();
}

void MpvPlayerWindow::tryNextVideoCandidate()
{
    if (m_videoCursor + 1 >= m_videoCandidates.size())
    {
        appendLog(QStringLiteral("所有视频源候选都试过了，仍然播不了"
                                 "（可能是登录态过期或画质受限，回到网页刷新一次再点「高画质」）。"));
        return;
    }

    ++m_videoCursor;
    const QString next = m_videoCandidates.at(m_videoCursor);
    appendLog(QStringLiteral("换源 → 候选 %1/%2")
                  .arg(m_videoCursor + 1)
                  .arg(m_videoCandidates.size()));

    m_pendingUrl = next;
    if (m_urlEdit)
    {
        m_urlEdit->setText(next);
    }

    m_player.play(next, m_pendingReferer,
                  m_audioCandidates.isEmpty() ? QString() : m_audioCandidates.first(),
                  m_pendingCookie);
    m_player.setVolume(m_volumeSlider->value());
    armLoadWatchdog();
}

long long MpvPlayerWindow::trtReadCb(void* cookie, char* buf, unsigned long long nbytes)
{
    auto* self = static_cast<MpvPlayerWindow*>(cookie);
    if (!self || !self->m_trtStream)
    {
        return 0;
    }
    return self->m_trtStream->read(buf, nbytes);
}

void MpvPlayerWindow::trtCloseCb(void* /*cookie*/)
{
    // 进程由 stopTrtUpscale() 统一收尾，这里不需要额外动作。
}

bool MpvPlayerWindow::probeLocalVideo(const QString& path, int* outW, int* outH, double* outFps,
                                      const QString& referer, const QString& cookie) const
{
    QStringList candidates;
    const QString appDir = QCoreApplication::applicationDirPath();
    candidates << appDir + QStringLiteral("/ffprobe.exe");
    QDir dir(appDir);
    for (int i = 0; i < 6; ++i)
    {
        candidates << dir.absolutePath() + QStringLiteral("/third_party/ffmpeg/ffprobe.exe");
        if (!dir.cdUp())
        {
            break;
        }
    }

    QString probe;
    for (const QString& c : candidates)
    {
        if (QFileInfo::exists(c))
        {
            probe = c;
            break;
        }
    }
    if (probe.isEmpty())
    {
        return false;
    }

    QProcess p;
    QStringList probeArgs;
    probeArgs << QStringLiteral("-v") << QStringLiteral("error");
    const bool remote = path.startsWith(QStringLiteral("http"), Qt::CaseInsensitive);
    if (remote)
    {
        // 在线源：ffprobe 也得带 Referer / Cookie，否则 CDN 直接 403，
        // 表现为"拿不到分辨率"而不是真实的网络问题。
        QStringList headerLines;
        if (!referer.isEmpty())
        {
            headerLines << QStringLiteral("Referer: ") + referer;
        }
        if (!cookie.isEmpty())
        {
            headerLines << QStringLiteral("Cookie: ") + cookie;
        }
        if (!headerLines.isEmpty())
        {
            probeArgs << QStringLiteral("-headers")
                      << headerLines.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
        }
        if (!referer.isEmpty())
        {
            probeArgs << QStringLiteral("-referer") << referer;
        }
        probeArgs << QStringLiteral("-user_agent")
                  << QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) MediaHub");
    }
    probeArgs << QStringLiteral("-select_streams") << QStringLiteral("v:0")
              << QStringLiteral("-show_entries") << QStringLiteral("stream=width,height,r_frame_rate")
              << QStringLiteral("-of") << QStringLiteral("csv=p=0:s=,")
              << path;

    p.start(probe, probeArgs);
    if (!p.waitForFinished(remote ? 20000 : 8000))
    {
        p.kill();
        return false;
    }

    const QString out = QString::fromLocal8Bit(p.readAllStandardOutput()).trimmed();
    const QStringList parts = out.split(QLatin1Char(','));
    if (parts.size() < 3)
    {
        return false;
    }

    const int w = parts.at(0).toInt();
    const int h = parts.at(1).toInt();
    const QStringList rate = parts.at(2).split(QLatin1Char('/'));
    double fps = 30.0;
    if (rate.size() == 2 && rate.at(1).toDouble() > 0.0)
    {
        fps = rate.at(0).toDouble() / rate.at(1).toDouble();
    }
    if (w <= 0 || h <= 0)
    {
        return false;
    }

    if (outW)
    {
        *outW = w;
    }
    if (outH)
    {
        *outH = h;
    }
    if (outFps)
    {
        *outFps = (fps > 1.0 && fps < 240.0) ? fps : 30.0;
    }
    return true;
}

QString MpvPlayerWindow::trtModelPath() const
{
    const QString fromEnv = qEnvironmentVariable("MEDIAHUB_TRT_MODEL");
    if (!fromEnv.isEmpty() && QFileInfo::exists(fromEnv))
    {
        return fromEnv;
    }

    const QString appDir = QCoreApplication::applicationDirPath();
    QStringList candidates;
    candidates << appDir + QStringLiteral("/Models/RealESR-AnimeVideo-v3_x4.onnx");
    QDir dir(appDir);
    for (int i = 0; i < 7; ++i)
    {
        candidates << dir.absolutePath() + QStringLiteral("/Models/RealESR-AnimeVideo-v3_x4.onnx");
        candidates << dir.absolutePath() + QStringLiteral("/MediaHub/Models/RealESR-AnimeVideo-v3_x4.onnx");
        if (!dir.cdUp())
        {
            break;
        }
    }
    for (const QString& c : candidates)
    {
        if (QFileInfo::exists(c))
        {
            return QDir::cleanPath(c);
        }
    }
    return QString();
}

void MpvPlayerWindow::toggleTrtUpscale()
{
    if (m_trtActive)
    {
        const QString file = m_trtFile;
        const QString referer = m_pendingReferer;
        const QString cookie = m_pendingCookie;
        const QString title = m_pendingTitle;
        const QStringList audios = m_audioCandidates;
        stopTrtUpscale();
        m_player.stopPlayback();
        if (!file.isEmpty())
        {
            playSource(file, referer, title, audios.join(QLatin1Char('|')), cookie,
                       m_videoCandidates.join(QLatin1Char('|')));
        }
        return;
    }

    const QString src = currentSource();
    if (src.isEmpty())
    {
        appendLog(QStringLiteral("TRT 超分：当前没有片源"));
        if (m_trtButton)
        {
            m_trtButton->setChecked(false);
        }
        return;
    }

    startTrtUpscale(0.0);
}

void MpvPlayerWindow::startTrtUpscale(double startSeconds)
{
    const QString file = currentSource();
    if (file.isEmpty())
    {
        appendLog(QStringLiteral("TRT：当前没有片源"));
        return;
    }

    int w = 0;
    int h = 0;
    double fps = 30.0;
    const bool remote = file.startsWith(QStringLiteral("http"), Qt::CaseInsensitive);
    if (!probeLocalVideo(file, &w, &h, &fps,
                         remote ? m_pendingReferer : QString(),
                         remote ? m_pendingCookie : QString()))
    {
        appendLog(remote
                      ? QStringLiteral("TRT：ffprobe 取不到这个在线源的分辨率"
                                       "（多半是 CDN 403 / 登录态过期，先确认原片能播）")
                      : QStringLiteral("TRT：ffprobe 拿不到分辨率，放弃"));
        if (m_trtButton)
        {
            m_trtButton->setChecked(false);
        }
        return;
    }

    // ×4 的代价是面积 16 倍：720p 出来是 2880×1620（还能跑），
    // 1080p 出来直接 7680×4320，8 GB 显存放不下，也没有实时余量。
    const int baseW = w / 8 * 8;
    const int baseH = h / 8 * 8;
    const int upW = baseW * 4;
    const int upH = baseH * 4;

    // 「输出」也管 TRT：选了固定高度就让助手把 ×4 的结果缩到那个高度，
    // 不选则保持 ×4（TRT 引擎本身是固定的 x4，缩放放在助手里做）。
    int trtH = upH;
    int trtW = upW;
    if (m_targetHeight > 0 && m_targetHeight != upH)
    {
        trtH = m_targetHeight;
        trtW = qMax(8, static_cast<int>(std::lround(double(upW) * trtH / upH / 8.0)) * 8);

        if (trtH < baseH)
        {
            appendLog(QStringLiteral("TRT：目标 %1p 比源 %2p 还小，放大就没意义了——"
                                     "本次仍按 ×4 输出（%3x%4）")
                          .arg(trtH).arg(baseH).arg(upW).arg(upH));
            trtH = upH;
            trtW = upW;
        }
    }

    const long long outPixels = static_cast<long long>(trtW) * trtH;
    if (outPixels > 3840LL * 2160LL)
    {
        appendLog(QStringLiteral("TRT：源 %1x%2 → 输出 %3x%4，超出 4K 上限，"
                                 "显存和实时都撑不住——这个源请用 Anime4K（GPU 内放大）")
                      .arg(w).arg(h).arg(trtW).arg(trtH));
        if (m_trtButton)
        {
            m_trtButton->setChecked(false);
        }
        return;
    }

    const QString model = trtModelPath();
    if (model.isEmpty())
    {
        appendLog(QStringLiteral("TRT：找不到 Models/RealESR-AnimeVideo-v3_x4.onnx"));
        if (m_trtButton)
        {
            m_trtButton->setChecked(false);
        }
        return;
    }

    m_trtOutW = trtW;
    m_trtOutH = trtH;
    m_trtFps = fps;
    m_trtFile = file;

    if (!m_trtStream)
    {
        m_trtStream = new TrtStream([this](const QString& t) { appendLog(t); });
    }

    appendLog(QStringLiteral("TRT：源 %1x%2@%3fps → 输出 %4x%5")
                  .arg(w).arg(h).arg(fps, 0, 'f', 2).arg(m_trtOutW).arg(m_trtOutH));

    if (!m_trtStream->start(file, model, startSeconds,
                            remote ? m_pendingReferer : QString(),
                            remote ? m_pendingCookie : QString(),
                            m_trtOutH))
    {
        if (m_trtButton)
        {
            m_trtButton->setChecked(false);
        }
        return;
    }

    if (!m_player.addReadStreamProtocol(QString::fromLatin1(TrtStream::protocol()),
                                        this, &MpvPlayerWindow::trtReadCb,
                                        &MpvPlayerWindow::trtCloseCb))
    {
        appendLog(QStringLiteral("TRT：注册 mpv 自定义流失败：%1").arg(m_player.lastError()));
        m_trtStream->stop();
        if (m_trtButton)
        {
            m_trtButton->setChecked(false);
        }
        return;
    }

    m_trtActive = true;
    if (m_trtButton)
    {
        m_trtButton->setChecked(true);
    }

    const QString url = QString::fromLatin1(TrtStream::protocol()) + QStringLiteral("://stream");
    // 音轨：B 站这种音视频分离的源直接用音频候选（省得再拉一遍视频）；
    // 普通的 http mp4 / 本地文件就把源自己挂成音轨。
    const QString audioSrc = !m_audioCandidates.isEmpty() ? m_audioCandidates.first() : file;
    appendLog(QStringLiteral("TRT：音轨来自 %1")
                  .arg(m_audioCandidates.isEmpty() ? QStringLiteral("源本身")
                                                   : QStringLiteral("音频候选")));
    m_player.playRawStream(url, m_trtOutW, m_trtOutH, m_trtFps, audioSrc);
    applyShaderPreset();
}

void MpvPlayerWindow::toggleDenoise()
{
    setDenoise(m_denoiseButton && m_denoiseButton->isChecked());
}

void MpvPlayerWindow::setDenoise(bool on)
{
    m_denoiseOn = on;
    if (m_denoiseButton)
    {
        m_denoiseButton->setChecked(on);
    }

    if (!m_started)
    {
        return;
    }

    appendLog(on ? QStringLiteral("已开启降噪：Anime4K Denoise（GPU，插在 shader 链最前）")
                 : QStringLiteral("已关闭降噪"));

    // 降噪是 shader 链的一部分，开关后直接按当前档位重建一次链。
    applyShaderPreset();
}

void MpvPlayerWindow::setShaderChain(const QStringList& files)
{
    QStringList chain = files;
    if (m_denoiseOn)
    {
        // 降噪必须在放大/修线之前做：先把压缩噪点和块状脏边压掉，
        // 后面的 CNN 才不会把噪点当成"细节"一起放大。
        const QString denoise =
            QDir(shaderRoot()).filePath(QStringLiteral("Anime4K_Denoise_Bilateral_Median.glsl"));
        if (QFileInfo::exists(denoise))
        {
            chain.prepend(denoise);
        }
        else
        {
            appendLog(QStringLiteral("降噪 shader 缺失：%1").arg(denoise));
        }
    }
    m_player.applyShaderChain(chain);
}

void MpvPlayerWindow::stopTrtUpscale()
{
    if (m_trtStream)
    {
        m_trtStream->stop();
    }
    if (m_trtActive)
    {
        // 把 rawvideo 专用的解码选项还原，否则下一次普通片源也会被当裸流打开。
        m_player.setPropertyString(QStringLiteral("demuxer"), QStringLiteral("auto"));
        m_player.setPropertyString(QStringLiteral("demuxer-lavf-o"), QString());
    }
    m_trtActive = false;
    m_scaleNote.clear();
    if (m_trtButton)
    {
        m_trtButton->setChecked(false);
    }
}

void MpvPlayerWindow::setTrtUpscale(bool on)
{
    if (on == m_trtActive)
    {
        return;
    }
    toggleTrtUpscale();
}

void MpvPlayerWindow::pickFile()
{
    // 记住上次打开的目录，连着测几个片子时省事。
    static QString lastDir;

    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("选择视频文件"),
        lastDir,
        QStringLiteral("视频文件 (*.mp4 *.mkv *.webm *.flv *.ts *.m3u8 *.mov *.avi);;所有文件 (*.*)"));

    if (path.isEmpty())
    {
        return;
    }

    lastDir = QFileInfo(path).absolutePath();
    playSource(path, QString(), QFileInfo(path).fileName());
}

// 播放器快捷键：全部键位来自 ShortcutRegistry（设置页里可以改）。
// 地址栏正在输入时把按键让给输入框，否则空格会变成暂停而不是空格字符。
void MpvPlayerWindow::keyPressEvent(QKeyEvent* event)
{
    if (m_urlEdit && m_urlEdit->hasFocus())
    {
        QDialog::keyPressEvent(event);
        return;
    }

    using namespace Shortcuts;

    const auto seekRelative = [this](double delta)
    {
        const double duration = m_player.getDouble(QStringLiteral("duration"));
        const double position = m_player.getDouble(QStringLiteral("time-pos"));
        if (duration > 0.0 && position >= 0.0)
        {
            seekToSeconds(qBound(0.0, position + delta, duration));
        }
    };

    if (matches(QStringLiteral("player.playPause"), event))
    {
        togglePlayPause();
        event->accept();
        return;
    }

    if (matches(QStringLiteral("player.seekBack"), event))
    {
        seekRelative(-5.0);
        event->accept();
        return;
    }

    if (matches(QStringLiteral("player.seekForward"), event))
    {
        seekRelative(5.0);
        event->accept();
        return;
    }

    if (matches(QStringLiteral("player.seekBackBig"), event))
    {
        seekRelative(-30.0);
        event->accept();
        return;
    }

    if (matches(QStringLiteral("player.seekForwardBig"), event))
    {
        seekRelative(30.0);
        event->accept();
        return;
    }

    if (matches(QStringLiteral("player.mute"), event))
    {
        if (m_volumeSlider)
        {
            const int target = m_volumeSlider->value() > 0 ? 0 : 80;
            m_volumeSlider->setValue(target);
        }
        event->accept();
        return;
    }

    if (matches(QStringLiteral("player.speedDown"), event)
        || matches(QStringLiteral("player.speedUp"), event))
    {
        // 倍速按预设档位走一格，和下拉框一致。
        static const double steps[] = { 0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 3.0 };
        double current = m_speed;
        int index = 2;

        for (int i = 0; i < 7; ++i)
        {
            if (qFuzzyCompare(steps[i], current))
            {
                index = i;
                break;
            }
        }

        index += matches(QStringLiteral("player.speedUp"), event) ? 1 : -1;
        index = qBound(0, index, 6);
        setPlaybackSpeed(steps[index]);
        event->accept();
        return;
    }

    if (matches(QStringLiteral("player.subtitle"), event))
    {
        cycleSubtitleTrack();
        event->accept();
        return;
    }

    if (matches(QStringLiteral("player.volumeUp"), event)
        || matches(QStringLiteral("player.volumeDown"), event))
    {
        if (m_volumeSlider)
        {
            const int delta = matches(QStringLiteral("player.volumeUp"), event) ? 5 : -5;
            m_volumeSlider->setValue(qBound(0, m_volumeSlider->value() + delta, 100));
        }
        event->accept();
        return;
    }

    if (matches(QStringLiteral("player.fullscreen"), event))
    {
        setFullscreenMode(!isFullScreen());
        event->accept();
        return;
    }

    if (matches(QStringLiteral("player.exitFullscreen"), event) && isFullScreen())
    {
        setFullscreenMode(false);
        event->accept();
        return;
    }

    QDialog::keyPressEvent(event);
}

void MpvPlayerWindow::checkStreamStall(double position)
{
    // 直播的时长/进度本来就不可信，本地文件卡住也不是重连能解决的。
    const bool network = m_pendingUrl.startsWith(QStringLiteral("http"), Qt::CaseInsensitive);
    if (!network || m_isLive || position < 0.0 || m_player.isPaused())
    {
        m_stallTicks = 0;
        m_lastPosition = position;
        return;
    }

    if (m_lastPosition >= 0.0 && qAbs(position - m_lastPosition) < 0.05)
    {
        ++m_stallTicks;
    }
    else
    {
        m_stallTicks = 0;
        // 正常播放超过 10 秒说明这条连接是好的，允许下次再自动重连。
        if (m_lastPosition >= 0.0 && position - m_lastPosition > 10.0)
        {
            m_recoverAttempts = 0;
        }
    }

    m_lastPosition = position;

    // 250 ms 一次轮询，40 次约 10 秒。10 秒没有新画面基本可以判定连接死了。
    if (m_stallTicks >= 40)
    {
        m_stallTicks = 0;
        recoverStalledStream(position);
    }
}

void MpvPlayerWindow::recoverStalledStream(double position)
{
    if (m_recoverAttempts >= 2)
    {
        appendLog(QStringLiteral("片源连接中断，自动重连两次都没恢复。"));
        appendLog(QStringLiteral("B 站直链有时效，请回网页重新点一次「⛶ 高画质」。"));
        m_titleLabel->setText(QStringLiteral("片源连接中断（请重新点高画质）"));
        return;
    }

    ++m_recoverAttempts;
    appendLog(QStringLiteral("画面卡住约 10 秒，第 %1 次自动重连…")
                  .arg(m_recoverAttempts));

    // 记下进度，等重新加载出第一帧后跳回去。
    m_resumePosition = position;
    m_lastPosition = -1.0;
    m_stallTicks = 0;

    playSource(m_pendingUrl, m_pendingReferer, m_pendingTitle,
               m_pendingAudioUrl, m_pendingCookie);
}

void MpvPlayerWindow::updateStatistics()
{
    if (!m_player.isRunning())
    {
        m_statLabel->setText(QStringLiteral("等待片源"));
        if (m_infoLabel)
        {
            m_infoLabel->setText(QStringLiteral("—"));
        }
        return;
    }

    if (!m_player.hasLoadedFile())
    {
        m_statLabel->setText(QStringLiteral("正在加载…"));
        if (m_infoLabel)
        {
            m_infoLabel->setText(QStringLiteral("正在加载…"));
        }
        return;
    }

    // 文件已经加载，但 VO 一直建不起来 → 换下一个 VO 重试。
    // 250ms 一次轮询，8 次约 2 秒，足够正常 VO 初始化完。
    if (!m_player.getFlag(QStringLiteral("vo-configured")))
    {
        ++m_noVoTicks;
        if (m_noVoTicks >= 8)
        {
            switchToNextVo();
            return;
        }
    }
    else
    {
        m_noVoTicks = 0;
    }

    const double width = m_player.getDouble(QStringLiteral("video-params/w"));
    const double height = m_player.getDouble(QStringLiteral("video-params/h"));
    const double fps = m_player.getDouble(QStringLiteral("estimated-vf-fps"),
                                          m_player.getDouble(QStringLiteral("container-fps")));
    const double dropped = m_player.getDouble(QStringLiteral("frame-drop-count"));
    const double decoderDropped =
        m_player.getDouble(QStringLiteral("decoder-frame-drop-count"));
    const QString hwdec = m_player.getString(QStringLiteral("hwdec-current"));
    const QString pixelFormat = m_player.getString(QStringLiteral("video-params/pixelformat"));
    const QString paused = m_player.isPaused() ? QStringLiteral("（已暂停）") : QString();

    // 诊断用：VO 有没有真的建起来。vo-configured = no 基本等于"解码了但没画出来"。
    const bool voConfigured = m_player.getFlag(QStringLiteral("vo-configured"));
    const QString currentVo = m_player.getString(QStringLiteral("current-vo"));
    const QString videoFormat = m_player.getString(QStringLiteral("video-format"));
    const QString audioCodec = m_player.getString(QStringLiteral("audio-codec-name"));

    // 当前挂了几条 shader，方便一眼确认增强到底生效没有。
    const QString shaderList = m_player.getString(QStringLiteral("glsl-shaders"));
    const int shaderCount = shaderList.trimmed().isEmpty()
        ? 0
        : shaderList.split(QLatin1Char(';'), Qt::SkipEmptyParts).size();

    // ---- 进度条 ----
    // 只在「VO 已建立 + 已经真的开始走时间」之后才读 time-pos / duration / aid。
    // 刚 FILE_LOADED 的那一刻 mpv 还在初始化解复用器，这时连续读这几个属性
    // 容易和播放线程抢状态（表现为偶发 0xc0000374 堆损坏），等第一帧出来再读最稳。
    if (voConfigured)
    {
        const double position = m_player.getDouble(QStringLiteral("time-pos"));
        const double duration = m_player.getDouble(QStringLiteral("duration"));

        // 重连后回到原来的进度（等第一帧时间轴走起来再跳）。
        if (m_resumePosition > 0.5 && position >= 0.0 && position < m_resumePosition - 1.0)
        {
            appendLog(QStringLiteral("已重连，跳回 %1").arg(formatClock(m_resumePosition)));
            m_player.seekAbsolute(m_resumePosition);
            m_resumePosition = 0.0;
            m_lastPosition = -1.0;
        }

        checkStreamStall(position);

        // ---- 断点续播 ----
        // 第一帧出来、time-pos 真正开始走之后才跳，太早 seek 会丢掉首帧。
        if (!m_isLive && !m_resumeApplied && duration > 120.0 && position >= 0.0)
        {
            m_resumeApplied = true;

            const double saved = ResumeStore::instance().positionFor(m_resumeUrl, duration);
            if (saved > 0.0)
            {
                m_player.seekAbsolute(saved);
                m_lastPosition = -1.0;
                appendLog(QStringLiteral("断点续播：跳到 %1").arg(formatClock(saved)));
                if (m_infoLabel)
                {
                    m_infoLabel->setText(
                        QStringLiteral("已续播到 %1").arg(formatClock(saved)));
                }
            }
        }

        // 每 2 秒（8 次轮询）记一次进度，异常退出最多丢 2 秒。
        if (!m_isLive && duration > 120.0 && position > 0.0 && ++m_resumeTicks >= 8)
        {
            m_resumeTicks = 0;
            ResumeStore::instance().save(m_resumeUrl, position, duration, m_pendingTitle);
        }

        if (m_timeLabel)
        {
            if (m_isLive)
            {
                // 直播的时间轴不可信（flv 的 duration 是个假值），只显示 LIVE。
                m_timeLabel->setText(QStringLiteral("LIVE"));
            }
            else
            {
                m_timeLabel->setText(QStringLiteral("%1 / %2")
                                         .arg(formatClock(position),
                                              formatClock(duration > 0.0 ? duration : -1.0)));
            }
        }

        // 用户正在拖的时候不要回写，否则滑块会被 250ms 的轮询拽回去。
        if (m_seekSlider && !m_seeking && !m_isLive && duration > 0.0 && position >= 0.0)
        {
            const int permille = static_cast<int>(
                qBound(0.0, position / duration * 1000.0, 1000.0));
            m_seekSlider->setValue(permille);
        }
    }

    const QString aid = voConfigured ? m_player.getString(QStringLiteral("aid")) : QString();

    // 音轨没挂上（aid 是 no 或空）且还有备用节点：3 秒后自动补一条。
    // 250ms 一轮，12 轮≈3 秒，够主地址把 TLS 连接失败报回来。
    if (voConfigured && m_audioCandidates.size() > 1
        && (aid.isEmpty() || aid == QStringLiteral("no")))
    {
        ++m_noAudioTicks;
        if (m_noAudioTicks >= 12)
        {
            tryNextAudioCandidate();
        }
    }
    else if (!aid.isEmpty() && aid != QStringLiteral("no"))
    {
        m_noAudioTicks = 0;
    }
    const QString audioTrack = aid.isEmpty()
        ? QStringLiteral("无")
        : QStringLiteral("#%1 %2").arg(aid, audioCodec.isEmpty()
                                              ? QStringLiteral("未知")
                                              : audioCodec);

    // 增强自动决策：先用源/窗口尺寸决定要不要放大，再看有没有持续掉帧。
    // 两件事都只在 VO 真正建起来之后才有意义（之前 video-params 还是空值）。
    if (voConfigured)
    {
        updateSourceGuard(width, height);
        checkAutoDowngrade(dropped);
    }
    updateInfoBar(width, height, fps, dropped);

    m_statLabel->setText(
        QStringLiteral("%1 × %2 · %3 fps · 解码 %4 · %5 · 丢帧 %6 / 解码丢帧 %7%8\n"
                       "VO %9（%10）· 视频 %11 · 音轨 %12 · shader %13 条")
            .arg(static_cast<int>(width))
            .arg(static_cast<int>(height))
            .arg(fps, 0, 'f', 1)
            .arg(hwdec.isEmpty() ? QStringLiteral("未知") : hwdec)
            .arg(pixelFormat.isEmpty() ? QStringLiteral("格式未知") : pixelFormat)
            .arg(static_cast<int>(dropped))
            .arg(static_cast<int>(decoderDropped))
            .arg(paused)
            .arg(voConfigured ? QStringLiteral("已建立") : QStringLiteral("未建立"))
            .arg(currentVo.isEmpty() ? QStringLiteral("无") : currentVo)
            .arg(videoFormat.isEmpty() ? QStringLiteral("未知") : videoFormat)
            .arg(audioTrack)
            .arg(shaderCount));
}

bool MpvPlayerWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result)
{
    // 无边框窗口默认没有缩放边，这里把四条边和四个角补回来（拖动/最大化交给标题栏）。
    if (eventType == QByteArrayLiteral("windows_generic_MSG") && message)
    {
        MSG* msg = static_cast<MSG*>(message);
        if (msg->message == WM_NCHITTEST && !isFullScreen() && !isMaximized())
        {
            RECT rect{};
            if (GetWindowRect(msg->hwnd, &rect))
            {
                const int x = GET_X_LPARAM(msg->lParam);
                const int y = GET_Y_LPARAM(msg->lParam);
                const int dpr = qMax(1, qRound(devicePixelRatioF()));
                const int border = 6 * dpr;

                const bool leftEdge = x < rect.left + border;
                const bool rightEdge = x >= rect.right - border;
                const bool topEdge = y < rect.top + border;
                const bool bottomEdge = y >= rect.bottom - border;

                if (topEdge || bottomEdge || leftEdge || rightEdge)
                {
                    *result = topEdge && leftEdge     ? HTTOPLEFT
                        : topEdge && rightEdge        ? HTTOPRIGHT
                        : bottomEdge && leftEdge      ? HTBOTTOMLEFT
                        : bottomEdge && rightEdge     ? HTBOTTOMRIGHT
                        : topEdge                     ? HTTOP
                        : bottomEdge                  ? HTBOTTOM
                        : leftEdge                    ? HTLEFT
                                                      : HTRIGHT;
                    return true;
                }
            }
        }
    }

    return QDialog::nativeEvent(eventType, message, result);
}

void MpvPlayerWindow::resizeEvent(QResizeEvent* event)
{
    QDialog::resizeEvent(event);
    layoutOverlays();
    if (m_videoHost)
    {
        resizeMpvChildren(reinterpret_cast<HWND>(m_videoHost->winId()));
    }
}

// 最大化 / 还原 / 全屏的状态可能是系统改的（双击标题、Win+↑、拖到屏幕顶端吸附），
// 图标要跟着变，否则按钮永远显示"最大化"那一个方框。
void MpvPlayerWindow::changeEvent(QEvent* event)
{
    QDialog::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange)
    {
        QTimer::singleShot(0, this, [this]()
        {
            updateCaptionIcons();
            layoutOverlays();
        });
    }
}

void MpvPlayerWindow::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    showChrome();

    // 标题栏颜色要在窗口真正显示后再刷一次：创建期调用时 DWM 还没画过这一帧，
    // 部分系统会沿用浅色（表现为"深色模式下高画质窗口顶部一条白的"）。
    ThemeManager::applyDarkTitleBar(this, m_dark);
}

void MpvPlayerWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
    {
        event->acceptProposedAction();
    }
}

void MpvPlayerWindow::dropEvent(QDropEvent* event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    if (urls.isEmpty())
    {
        return;
    }

    const QUrl url = urls.first();
    if (url.isLocalFile())
    {
        const QString path = url.toLocalFile();
        const QString suffix = QFileInfo(path).suffix().toLower();

        // 拖字幕进来 = 挂字幕，而不是换片源（这是用户最直觉的期待）。
        if (suffix == QStringLiteral("srt") || suffix == QStringLiteral("ass") ||
            suffix == QStringLiteral("ssa") || suffix == QStringLiteral("vtt") ||
            suffix == QStringLiteral("sub") || suffix == QStringLiteral("lrc"))
        {
            addSubtitle(path);
            event->acceptProposedAction();
            return;
        }

        playSource(path, QString(), QFileInfo(path).fileName());
    }
    else
    {
        playSource(url.toString(), QString(), url.toString());
    }
    event->acceptProposedAction();
}

void MpvPlayerWindow::closeAndStop()
{
    saveResumePosition();
    if (m_liveSubProc)
    {
        toggleLiveSubtitle();  // 窗口藏起来就别再抓声音识别了
    }
    m_player.stopPlayback();
    hide();
    if (onDismissed)
    {
        onDismissed();
    }
}

void MpvPlayerWindow::closeEvent(QCloseEvent* event)
{
    // 关窗口就把 mpv 停掉，避免后台还在解码；顺手把进度记下来。
    saveResumePosition();
    if (m_liveSubProc)
    {
        toggleLiveSubtitle();
    }
    m_player.stop();
    m_started = false;
    QDialog::closeEvent(event);
    // 先让关闭走完再通知主窗口，避免主窗口在这里又去操作本窗口。
    if (onDismissed)
    {
        onDismissed();
    }
}
