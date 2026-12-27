#include "VideoEnhancePage.h"

#include "../Enhancement/Core/EnhancementLog.h"
#include "../Enhancement/Models/ModelCatalog.h"
#include "../Enhancement/Offline/FfmpegEncoders.h"
#include "../Enhancement/Offline/FfmpegLocator.h"
#include "../Enhancement/Offline/OfflineVideoEnhancer.h"
#include "../Enhancement/Offline/VideoProbe.h"

#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QThread>
#include <QTimer>
#include <QThreadPool>
#include <QVBoxLayout>

#include <atomic>
#include <thread>

namespace
{
    using namespace MediaHub::Enhancement;

    // 后台线程向界面线程汇报进度用的自定义事件。
    //
    // 这里刻意不用 Q_OBJECT + 信号：
    // 本项目其余控件都是无 moc 的普通 QWidget，
    // 用 postEvent 可以保持一致的构建方式。
    enum class VideoEventKind
    {
        Progress,
        Log,
        Finished,
        Failed,
        Canceled
    };

    class VideoEvent : public QEvent
    {
    public:
        static QEvent::Type typeId()
        {
            static const QEvent::Type type =
                static_cast<QEvent::Type>(QEvent::registerEventType());

            return type;
        }

        VideoEvent(VideoEventKind kind,
                   int processed,
                   int total,
                   double averageFrameMs,
                   double remainingSeconds,
                   QString text,
                   int runId)
            : QEvent(typeId())
            , m_kind(kind)
            , m_processed(processed)
            , m_total(total)
            , m_averageFrameMs(averageFrameMs)
            , m_remainingSeconds(remainingSeconds)
            , m_text(std::move(text))
            , m_runId(runId)
        {
        }

        VideoEventKind kind() const { return m_kind; }
        int processed() const { return m_processed; }
        int total() const { return m_total; }
        double averageFrameMs() const { return m_averageFrameMs; }
        double remainingSeconds() const { return m_remainingSeconds; }
        const QString& text() const { return m_text; }
        int runId() const { return m_runId; }

    private:
        VideoEventKind m_kind;
        int m_processed;
        int m_total;
        double m_averageFrameMs;
        double m_remainingSeconds;
        QString m_text;
        int m_runId;
    };

    QString formatDuration(double seconds)
    {
        if (seconds < 0.0)
            return QStringLiteral("—");

        const int total = static_cast<int>(seconds + 0.5);

        if (total >= 3600)
        {
            return QStringLiteral("%1:%2:%3")
                .arg(total / 3600)
                .arg((total % 3600) / 60, 2, 10, QLatin1Char('0'))
                .arg(total % 60, 2, 10, QLatin1Char('0'));
        }

        return QStringLiteral("%1:%2")
            .arg(total / 60)
            .arg(total % 60, 2, 10, QLatin1Char('0'));
    }
}

VideoEnhancePage::VideoEnhancePage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("VideoEnhancePage"));

    buildUi();
    applyStyle();

    resetVideoInfo();
    refreshButtons();
}

VideoEnhancePage::~VideoEnhancePage()
{
    // 退出时通知后台线程停止，并等它收尾，避免进程在写文件时被强行结束。
    if (m_cancelFlag)
        m_cancelFlag->store(true);

    // 给后台线程一点时间把输出文件收尾（删除半成品）。
    if (m_busy)
    {
        for (int i = 0; i < 100 && m_busy; ++i)
            QThread::msleep(50);
    }
}

// ---------------------------------------------------------------------------
// 界面构建
// ---------------------------------------------------------------------------

void VideoEnhancePage::buildUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 18, 22, 12);
    root->setSpacing(12);

    m_title = new QLabel(QStringLiteral("AI 视频增强"), this);
    m_title->setObjectName(QStringLiteral("PageTitle"));

    m_subtitle = new QLabel(
        QStringLiteral("把本地视频逐帧放大到更高的分辨率。成品保存在原视频所在文件夹里，"
            "文件名追加倍数后缀，例如 video.mp4 的成品是 video_4x.mp4。"),
        this);
    m_subtitle->setObjectName(QStringLiteral("Muted"));
    m_subtitle->setWordWrap(true);

    root->addWidget(m_title);
    root->addWidget(m_subtitle);

    // ---- 视频选择 ----
    auto* fileRow = new QHBoxLayout();
    fileRow->setSpacing(8);

    m_videoPathEdit = new QLineEdit(this);
    m_videoPathEdit->setPlaceholderText(
        QStringLiteral("选择视频文件，或把视频拖到窗口里…"));
    m_videoPathEdit->setReadOnly(true);

    m_browseButton = new QPushButton(QStringLiteral("选择视频…"), this);
    m_browseButton->setObjectName(QStringLiteral("SecondaryButton"));

    m_batchButton = new QPushButton(QStringLiteral("批量加入…"), this);
    m_batchButton->setObjectName(QStringLiteral("SecondaryButton"));
    m_batchButton->setToolTip(
        QStringLiteral("一次选多个视频，按顺序自动增强；单个失败会跳过，继续下一个。"));

    fileRow->addWidget(m_videoPathEdit, 1);
    fileRow->addWidget(m_browseButton);
    fileRow->addWidget(m_batchButton);

    root->addLayout(fileRow);

    m_queueLabel = new QLabel(QStringLiteral("队列：空"), this);
    m_queueLabel->setObjectName(QStringLiteral("Muted"));
    root->addWidget(m_queueLabel);

    m_infoLabel = new QLabel(QStringLiteral("尚未选择视频。"), this);
    m_infoLabel->setObjectName(QStringLiteral("Muted"));
    m_infoLabel->setWordWrap(true);

    m_outputLabel = new QLabel(QStringLiteral("输出路径：—"), this);
    m_outputLabel->setObjectName(QStringLiteral("Muted"));
    m_outputLabel->setWordWrap(true);

    root->addWidget(m_infoLabel);
    root->addWidget(m_outputLabel);

    // ---- 参数 ----
    auto* paramFrame = new QFrame(this);
    paramFrame->setObjectName(QStringLiteral("ParamBox"));

    auto* paramRow = new QHBoxLayout(paramFrame);
    paramRow->setContentsMargins(14, 10, 14, 10);
    paramRow->setSpacing(14);

    paramRow->addWidget(new QLabel(QStringLiteral("模型："), paramFrame));

    m_modelCombo = new QComboBox(paramFrame);
    m_modelCombo->setMinimumWidth(240);

    for (const ModelDescriptor& model : ModelCatalog::available())
    {
        const QString label = QStringLiteral("%1（%2x）")
            .arg(model.displayName)
            .arg(model.declaredScale);

        m_modelCombo->addItem(label, model.id);

        if (model.id == QStringLiteral("realesr-animevideov3-x4"))
            m_modelCombo->setCurrentIndex(m_modelCombo->count() - 1);
    }

    m_modelCombo->setToolTip(
        QStringLiteral("动画用 AnimeVideo v3（快、线条干净）；实拍用 x4plus（细节最强但慢）。"));

    paramRow->addWidget(m_modelCombo);

    paramRow->addSpacing(8);
    paramRow->addWidget(new QLabel(QStringLiteral("推理设备："), paramFrame));

    m_deviceCombo = new QComboBox(paramFrame);
    m_deviceCombo->addItem(QStringLiteral("自动（有显卡用显卡）"), QStringLiteral("auto"));
    m_deviceCombo->addItem(QStringLiteral("仅 CPU"), QStringLiteral("cpu"));
    m_deviceCombo->setToolTip(
        QStringLiteral("自动模式会在显卡不可用时回退到 CPU。"));
    paramRow->addWidget(m_deviceCombo);

    paramRow->addSpacing(8);
    paramRow->addWidget(new QLabel(QStringLiteral("输出高度上限："), paramFrame));

    m_maxHeightSpin = new QSpinBox(paramFrame);
    m_maxHeightSpin->setRange(0, 2160);
    m_maxHeightSpin->setSingleStep(120);
    m_maxHeightSpin->setValue(1440);
    m_maxHeightSpin->setSuffix(QStringLiteral(" px"));
    m_maxHeightSpin->setSpecialValueText(QStringLiteral("不限制"));
    m_maxHeightSpin->setToolTip(
        QStringLiteral(
            "0 表示按模型倍数原样输出（4x 模型把 720p 变成 2880p，文件很大）。\n"
            "设成 1440 可以把 720p 视频输出成 2560×1440，1080p 输出成 3840×2160。"));
    paramRow->addWidget(m_maxHeightSpin);

    paramRow->addStretch(1);

    root->addWidget(paramFrame);

    // ---- 操作 ----
    auto* actionRow = new QHBoxLayout();
    actionRow->setSpacing(8);

    m_startButton = new QPushButton(QStringLiteral("开始增强"), this);
    m_startButton->setObjectName(QStringLiteral("PrimaryButton"));
    m_startButton->setMinimumHeight(40);

    m_cancelButton = new QPushButton(QStringLiteral("取消"), this);
    m_cancelButton->setObjectName(QStringLiteral("SecondaryButton"));
    m_cancelButton->setMinimumHeight(40);

    actionRow->addWidget(m_startButton, 1);
    actionRow->addWidget(m_cancelButton);

    root->addLayout(actionRow);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setTextVisible(false);
    m_progressBar->setMinimumHeight(6);

    m_progressLabel = new QLabel(QStringLiteral("就绪"), this);
    m_progressLabel->setObjectName(QStringLiteral("Muted"));

    root->addWidget(m_progressBar);
    root->addWidget(m_progressLabel);

    // ---- 日志 ----
    m_logView = new QPlainTextEdit(this);
    m_logView->setReadOnly(true);
    m_logView->setObjectName(QStringLiteral("LogView"));

    root->addWidget(m_logView, 1);

    connect(m_browseButton, &QPushButton::clicked, this, [this]() { chooseVideo(); });
    connect(m_batchButton, &QPushButton::clicked, this, [this]() { chooseVideos(); });
    connect(m_startButton, &QPushButton::clicked, this, [this]() { startEnhancement(); });
    connect(m_cancelButton, &QPushButton::clicked, this, [this]() { cancelEnhancement(); });
}

void VideoEnhancePage::applyStyle()
{
    const QString background = m_dark ? QStringLiteral("#17191f") : QStringLiteral("#f4f5f8");
    const QString panel = m_dark ? QStringLiteral("#1d2029") : QStringLiteral("#ffffff");
    const QString border = m_dark ? QStringLiteral("#303542") : QStringLiteral("#dfe3ea");
    const QString text = m_dark ? QStringLiteral("#e6e8ee") : QStringLiteral("#1f2430");
    const QString muted = m_dark ? QStringLiteral("#8d93a4") : QStringLiteral("#5b6270");

    setStyleSheet(QStringLiteral(
        "QWidget#VideoEnhancePage { background-color: %1; color: %4; }"
        "QFrame#ParamBox { background-color: %2; border: 1px solid %3; border-radius: 8px; }"
        "QPlainTextEdit#LogView {"
        "  background-color: %2; border: 1px solid %3; border-radius: 8px;"
        "  color: %4; font-family: Consolas, 'Courier New'; font-size: 9pt;"
        "  padding: 8px;"
        "}"
        "QLineEdit {"
        "  background-color: %2; border: 1px solid %3; border-radius: 7px;"
        "  padding: 8px 10px; color: %4;"
        "}"
        "QComboBox, QSpinBox {"
        "  background-color: %2; border: 1px solid %3; border-radius: 7px;"
        "  padding: 6px 8px; color: %4;"
        "}"
        "QProgressBar {"
        "  background-color: %2; border: 1px solid %3; border-radius: 3px;"
        "}"
        "QProgressBar::chunk { background-color: #5865f2; border-radius: 3px; }"
        "QPushButton#PrimaryButton {"
        "  background-color: #5865f2; color: #ffffff; border: none;"
        "  border-radius: 7px; padding: 10px; font-weight: bold;"
        "}"
        "QPushButton#PrimaryButton:hover { background-color: #6b76f5; }"
        "QPushButton#PrimaryButton:disabled { background-color: #3a3f52; color: #7d8290; }"
        "QPushButton#SecondaryButton {"
        "  background-color: transparent; color: %4; border: 1px solid %3;"
        "  border-radius: 7px; padding: 10px 16px;"
        "}"
        "QPushButton#SecondaryButton:hover { border-color: #5865f2; }"
        "QPushButton#SecondaryButton:disabled { color: %5; border-color: %3; }")
        .arg(background, panel, border, text, muted));
}

void VideoEnhancePage::setDarkTheme(bool dark)
{
    if (m_dark == dark)
        return;

    m_dark = dark;
    applyStyle();
}

bool VideoEnhancePage::isDarkTheme() const
{
    return m_dark;
}

// ---------------------------------------------------------------------------
// 视频选择与信息读取
// ---------------------------------------------------------------------------

QStringList VideoEnhancePage::supportedSuffixes()
{
    return {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("mov"),
        QStringLiteral("avi"), QStringLiteral("webm"), QStringLiteral("flv"),
        QStringLiteral("wmv"), QStringLiteral("m4v"), QStringLiteral("ts"),
        QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("3gp")
    };
}

bool VideoEnhancePage::isSupportedVideoFile(const QString& path)
{
    const QFileInfo info(path);

    if (!info.isFile())
        return false;

    return supportedSuffixes().contains(info.suffix().toLower());
}

void VideoEnhancePage::chooseVideo()
{
    if (m_busy)
        return;

    QStringList filters;

    for (const QString& suffix : supportedSuffixes())
        filters << QStringLiteral("*.%1").arg(suffix);

    const QString filter = QStringLiteral("视频文件 (%1);;所有文件 (*.*)")
        .arg(filters.join(QLatin1Char(' ')));

    const QString startDirectory = m_videoPath.isEmpty()
        ? QDir::homePath()
        : QFileInfo(m_videoPath).absolutePath();

    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("选择要增强的视频"),
        startDirectory,
        filter);

    if (path.isEmpty())
        return;

    addVideo(path);
}

void VideoEnhancePage::chooseVideos()
{
    if (m_busy)
        return;

    QStringList filters;

    for (const QString& suffix : supportedSuffixes())
        filters << QStringLiteral("*.%1").arg(suffix);

    const QString filter = QStringLiteral("视频文件 (%1);;所有文件 (*.*)")
        .arg(filters.join(QLatin1Char(' ')));

    const QString startDirectory = m_videoPath.isEmpty()
        ? QDir::homePath()
        : QFileInfo(m_videoPath).absolutePath();

    const QStringList files = QFileDialog::getOpenFileNames(
        this,
        QStringLiteral("批量选择要增强的视频"),
        startDirectory,
        filter);

    if (files.isEmpty())
        return;

    m_queue = files;
    m_queueIndex = -1;

    appendLog(QStringLiteral("已加入队列：%1 个视频。").arg(files.size()));
    updateQueueLabel();

    if (!advanceQueue(false))
    {
        return;
    }

    appendLog(QStringLiteral("队列就绪，点「开始增强」按顺序处理；也可以直接开始第一个。"));
}

void VideoEnhancePage::updateQueueLabel()
{
    if (!m_queueLabel)
        return;

    if (m_queue.isEmpty())
    {
        m_queueLabel->setText(QStringLiteral("队列：空"));
        return;
    }

    m_queueLabel->setText(
        QStringLiteral("队列：第 %1 / %2 个 · %3")
            .arg(qMax(1, m_queueIndex + 1))
            .arg(m_queue.size())
            .arg(QFileInfo(m_queue.at(qMax(0, m_queueIndex))).fileName()));
}

// 取队列里的下一个：加载信息成功就停在那里（startNow 时直接开始），失败则跳过。
bool VideoEnhancePage::advanceQueue(bool startNow)
{
    while (!m_queue.isEmpty())
    {
        ++m_queueIndex;

        if (m_queueIndex >= m_queue.size())
        {
            appendLog(QStringLiteral("队列已全部处理完。"));
            m_queue.clear();
            m_queueIndex = -1;
            updateQueueLabel();
            return false;
        }

        const QString path = m_queue.at(m_queueIndex);
        updateQueueLabel();

        if (!loadVideoInfo(path))
        {
            appendLog(QStringLiteral("跳过：%1").arg(QFileInfo(path).fileName()));
            continue;
        }

        if (startNow)
        {
            QTimer::singleShot(0, this, [this]() { startEnhancement(); });
        }

        return true;
    }

    return false;
}

void VideoEnhancePage::addVideo(const QString& filePath)
{
    if (m_busy)
    {
        appendLog(QStringLiteral("正在处理中，请等当前任务结束再添加。"));
        return;
    }

    if (!loadVideoInfo(filePath))
        return;
}

bool VideoEnhancePage::loadVideoInfo(const QString& path)
{
    resetVideoInfo();

    if (!isSupportedVideoFile(path))
    {
        appendLog(QStringLiteral("不支持的文件类型：%1").arg(QFileInfo(path).fileName()));
        return false;
    }

    // FFmpeg 缺失时直接给出可照做的说明，而不是等到点开始才报错。
    if (!FfmpegLocator::isAvailable())
    {
        appendLog(FfmpegLocator::unavailableReason());
        m_infoLabel->setText(QStringLiteral("缺少 FFmpeg，无法处理视频。"));
        return false;
    }

    VideoInfo info;
    QString error;

    if (!VideoProbe::probe(path, info, error))
    {
        appendLog(QStringLiteral("读取视频信息失败：%1").arg(error));
        m_infoLabel->setText(QStringLiteral("无法读取这个视频。"));
        return false;
    }

    m_videoPath = path;
    m_sourceWidth = info.width;
    m_sourceHeight = info.height;
    m_frameRate = info.frameRate;
    m_hasAudio = info.hasAudio;
    m_totalFrames = info.estimatedFrameCount();

    m_videoPathEdit->setText(QDir::toNativeSeparators(path));

    m_infoLabel->setText(
        QStringLiteral("源视频：%1 × %2 · %3 fps · %4 帧 · %5 · 编码 %6")
        .arg(info.width)
        .arg(info.height)
        .arg(info.frameRate, 0, 'f', 2)
        .arg(info.estimatedFrameCount())
        .arg(info.hasAudio
            ? QStringLiteral("含音轨")
            : QStringLiteral("无音轨"))
        .arg(info.videoCodec));

    // 输出尺寸预览：按选中模型倍数 × 高度上限算。
    const int scale = selectedModelScale();
    const int cap = m_maxHeightSpin->value();

    int targetWidth = info.width * scale;
    int targetHeight = info.height * scale;

    if (cap > 0 && targetHeight > cap)
    {
        const double ratio = static_cast<double>(cap) / static_cast<double>(targetHeight);

        targetWidth = (static_cast<int>(static_cast<double>(targetWidth) * ratio) / 2) * 2;
        targetHeight = (cap / 2) * 2;
    }

    m_outputLabel->setText(
        QStringLiteral("输出：%1 × %2（%3x 模型）\n保存到：%4")
        .arg(targetWidth)
        .arg(targetHeight)
        .arg(scale)
        .arg(QDir::toNativeSeparators(buildOutputPath())));

    appendLog(QStringLiteral("已选择：%1").arg(QDir::toNativeSeparators(path)));
    appendLog(QStringLiteral("源信息：%1").arg(info.summary()));

    refreshButtons();
    return true;
}

void VideoEnhancePage::resetVideoInfo()
{
    m_videoPath.clear();
    m_sourceWidth = 0;
    m_sourceHeight = 0;
    m_frameRate = 0.0;
    m_hasAudio = false;
    m_totalFrames = 0;

    m_videoPathEdit->clear();
    m_infoLabel->setText(QStringLiteral("尚未选择视频。"));
    m_outputLabel->setText(QStringLiteral("输出路径：—"));
}

QString VideoEnhancePage::selectedModelPath() const
{
    const QString id = m_modelCombo->currentData().toString();

    if (const ModelDescriptor* model = ModelCatalog::findById(id))
        return ModelCatalog::resolvePath(*model);

    return QString();
}

int VideoEnhancePage::selectedModelScale() const
{
    const QString id = m_modelCombo->currentData().toString();

    if (const ModelDescriptor* model = ModelCatalog::findById(id))
        return model->declaredScale;

    return 4;
}

QString VideoEnhancePage::buildOutputPath() const
{
    if (m_videoPath.isEmpty())
        return QString();

    return MediaHub::Enhancement::OfflineVideoEnhancer::buildOutputPath(
        m_videoPath, selectedModelScale());
}

// ---------------------------------------------------------------------------
// 开始 / 取消
// ---------------------------------------------------------------------------

void VideoEnhancePage::refreshButtons()
{
    const bool hasVideo = !m_videoPath.isEmpty();

    m_startButton->setEnabled(hasVideo && !m_busy);
    m_cancelButton->setEnabled(m_busy);
    m_browseButton->setEnabled(!m_busy);
    if (m_batchButton)
    {
        m_batchButton->setEnabled(!m_busy);
    }

    m_modelCombo->setEnabled(!m_busy);
    m_deviceCombo->setEnabled(!m_busy);
    m_maxHeightSpin->setEnabled(!m_busy);
}

bool VideoEnhancePage::isBusy() const
{
    return m_busy;
}

void VideoEnhancePage::cancelEnhancement()
{
    if (!m_busy || !m_cancelFlag)
        return;

    m_cancelFlag->store(true);

    m_progressLabel->setText(QStringLiteral("正在取消，等待当前帧收尾…"));
    m_cancelButton->setEnabled(false);
}

void VideoEnhancePage::startEnhancement()
{
    if (m_busy || m_videoPath.isEmpty())
        return;

    const QString modelPath = selectedModelPath();

    if (modelPath.isEmpty() || !QFileInfo::exists(modelPath))
    {
        appendLog(QStringLiteral("找不到模型文件：%1").arg(modelPath));
        return;
    }

    const QString outputPath = buildOutputPath();

    if (outputPath.isEmpty())
        return;

    if (QFileInfo::exists(outputPath))
    {
        appendLog(QStringLiteral("输出文件已存在，将被覆盖：%1")
            .arg(QDir::toNativeSeparators(outputPath)));
    }

    // 参数快照：后台线程只读这些局部值，不碰控件。
    MediaHub::Enhancement::OfflineVideoOptions options;
    options.modelPath = modelPath;
    options.scale = selectedModelScale();
    options.preference = m_deviceCombo->currentData().toString() == QStringLiteral("cpu")
        ? MediaHub::Enhancement::DevicePreference::Cpu
        : MediaHub::Enhancement::DevicePreference::Auto;

    const int maxHeight = m_maxHeightSpin->value();

    m_busy = true;
    refreshButtons();

    m_progressBar->setValue(0);
    m_progressLabel->setText(QStringLiteral("正在启动…"));

    const int runId = ++m_runId;

    m_cancelFlag = std::make_shared<std::atomic_bool>(false);

    const QString inputPath = m_videoPath;
    const int sourceWidth = m_sourceWidth;
    const int sourceHeight = m_sourceHeight;
    const bool hasAudio = m_hasAudio;

    QWidget* const receiver = this;
    std::shared_ptr<std::atomic_bool> cancel = m_cancelFlag;

    const auto post = [receiver](VideoEvent* event)
        {
            QCoreApplication::postEvent(receiver, event);
        };

    appendLog(QStringLiteral("开始处理：%1").arg(QDir::toNativeSeparators(inputPath)));
    appendLog(modelPath == QString()
        ? QString()
        : QStringLiteral("模型：%1").arg(QDir::toNativeSeparators(modelPath)));

    // 用 std::thread 而不是 QtConcurrent：
    // 这条管线会长时间阻塞在管道读写上，
    // 独立线程不会被线程池的并发上限拖累。
    //
    // lambda 捕获说明：
    //   * 不能捕获 this —— 本类是 QWidget 派生，不可拷贝；
    //   * 显式捕获引用会捕获临时对象（悬空），必须逐个按值复制到 const 局部变量。
    // 界面对象通过 post 的 std::function 间接使用，后台线程不碰任何控件。
    const QWidget* const postTarget = receiver;
    const std::function<void(VideoEvent*)> postEvent = post;
    const std::shared_ptr<std::atomic_bool> cancelFlag = cancel;
    const int currentRunId = runId;
    const MediaHub::Enhancement::OfflineVideoOptions runOptions = options;
    const QString sourceFile = inputPath;
    const QString destinationFile = outputPath;
    const int srcWidth = sourceWidth;
    const int srcHeight = sourceHeight;
    const bool audioPresent = hasAudio;
    const int heightCap = maxHeight;

    // MSVC 在 `std::thread worker([...](){...})` 这种形式下会把捕获列表
    // 误判成特性块；先把 lambda 赋给变量再交给线程池可绕开这个解析问题。
    auto workerBody = [postTarget, postEvent, cancelFlag, currentRunId,
                       runOptions, sourceFile, destinationFile,
                       srcWidth, srcHeight, audioPresent, heightCap]()
        {
            using namespace MediaHub::Enhancement;

            OfflineVideoEnhancer enhancer;

            OfflineVideoOptions localOptions = runOptions;

            const OfflineVideoResult result = enhancer.enhance(
                sourceFile,
                destinationFile,
                localOptions,
                [postEvent, cancelFlag, currentRunId](const OfflineVideoProgress& progress)
                {
                    if (cancelFlag->load())
                        return;

                    postEvent(new VideoEvent(
                        VideoEventKind::Progress,
                        static_cast<int>(progress.processedFrames),
                        static_cast<int>(progress.totalFrames),
                        progress.averageFrameMs,
                        progress.remainingSeconds,
                        QString(),
                        currentRunId));
                },
                cancelFlag.get());

            if (result.canceled)
            {
                postEvent(new VideoEvent(VideoEventKind::Canceled, 0, 0, 0.0, -1.0,
                                         QString(), currentRunId));
                return;
            }

            if (!result.ok)
            {
                postEvent(new VideoEvent(VideoEventKind::Failed, 0, 0, 0.0, -1.0,
                                         result.error, currentRunId));
                return;
            }

            // ---- 成功：按高度上限做后缩放 ----
            //
            // 模型只有 4 倍，720p 会被放大成 2880p（文件巨大且没必要）。
            // 这里再跑一次 ffmpeg 只做缩放与重编码，不做 AI，
            // 输出到临时文件后替换，避免与正在读写的原文件冲突。
            QString finalPath = result.outputPath;
            Q_UNUSED(finalPath);
            QString resizeError;

            if (heightCap > 0 && result.targetHeight > heightCap)
            {
                postEvent(new VideoEvent(VideoEventKind::Log, 0, 0, 0.0, -1.0,
                                     QStringLiteral("正在缩放到高度上限 %1 px…").arg(heightCap),
                                     currentRunId));

                const double ratio =
                    static_cast<double>(heightCap) /
                    static_cast<double>(result.targetHeight);

                int scaledWidth = static_cast<int>(
                    static_cast<double>(result.targetWidth) * ratio);

                if (scaledWidth % 2 != 0)
                    ++scaledWidth;

                const int scaledHeight = (heightCap / 2) * 2;

                const QString scaledPath = result.outputPath + QStringLiteral(".scaled.mp4");

                QProcess scaleProc;
                scaleProc.setProgram(FfmpegLocator::ffmpegPath());
                QStringList scaleArgs;
                scaleArgs << QStringLiteral("-hide_banner")
                          << QStringLiteral("-loglevel") << QStringLiteral("error")
                          << QStringLiteral("-nostdin")
                          << QStringLiteral("-y")
                          << QStringLiteral("-i") << QDir::toNativeSeparators(result.outputPath)
                          << QStringLiteral("-vf")
                          << QStringLiteral("scale=%1:%2:flags=lanczos").arg(scaledWidth).arg(scaledHeight);

                // 和主管线用同一个编码器：有 NVENC 就走显卡，缩放这一步
                // 也不再是纯 CPU 的二次重编码。
                FfmpegEncoders::appendH264EncodeArgs(scaleArgs,
                                                     QStringLiteral("medium"),
                                                     18,
                                                     QStringLiteral("auto"));

                scaleArgs << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
                          << QStringLiteral("-c:a") << QStringLiteral("copy")
                          << QStringLiteral("-movflags") << QStringLiteral("+faststart")
                          << QDir::toNativeSeparators(scaledPath);
                scaleProc.setArguments(scaleArgs);
                scaleProc.start();

                if (scaleProc.waitForStarted(15000) &&
                    scaleProc.waitForFinished(30 * 60 * 1000) &&
                    QFileInfo::exists(scaledPath))
                {
                    QFile::remove(result.outputPath);
                    QFile::rename(scaledPath, result.outputPath);
                }
                else
                {
                    // 缩放失败不影响主流程：保留未缩放的成品并说明原因。
                    resizeError = QString::fromLocal8Bit(
                        scaleProc.readAllStandardError()).trimmed();

                    if (QFileInfo::exists(scaledPath))
                        QFile::remove(scaledPath);

                    postEvent(new VideoEvent(VideoEventKind::Log, 0, 0, 0.0, -1.0,
                                        QStringLiteral("缩放失败，已保留原始输出。%1")
                                            .arg(resizeError),
                                        currentRunId));
                }
            }

            const QString summary = QStringLiteral(
                "完成：%1 帧，用时 %2 秒，平均 %3 fps\n"
                "分辨率：%4 × %5 → %6 × %7\n"
                "模型：%8\n"
                "推理后端：%9 · %10\n"
                "音轨：%11\n"
                "成品：%12")
                .arg(result.processedFrames)
                .arg(result.elapsedSeconds, 0, 'f', 1)
                .arg(result.processedFps, 0, 'f', 2)
                .arg(srcWidth)
                .arg(srcHeight)
                .arg(result.targetWidth)
                .arg(result.targetHeight)
                .arg(result.modelName)
                .arg(result.backendName)
                .arg(result.deviceName)
                .arg(audioPresent ? QStringLiteral("已原样保留") : QStringLiteral("无"))
                .arg(QDir::toNativeSeparators(result.outputPath));

            postEvent(new VideoEvent(VideoEventKind::Finished, 0, 0, 0.0, -1.0,
                                summary, currentRunId));
        };

    QThreadPool::globalInstance()->start(
        workerBody);
}

// ---------------------------------------------------------------------------
// 事件处理
// ---------------------------------------------------------------------------

bool VideoEnhancePage::event(QEvent* event)
{
    if (event->type() != VideoEvent::typeId())
        return QWidget::event(event);

    auto* custom = static_cast<VideoEvent*>(event);

    // 丢弃上一次运行残留的事件。
    if (custom->runId() != m_runId)
        return true;

    switch (custom->kind())
    {
    case VideoEventKind::Progress:
        handleProgressEvent(custom->processed(), custom->total(),
                            custom->averageFrameMs(), custom->remainingSeconds());
        break;

    case VideoEventKind::Log:
        appendLog(custom->text());
        break;

    case VideoEventKind::Finished:
        m_busy = false;
        refreshButtons();
        m_progressBar->setValue(100);
        m_progressLabel->setText(QStringLiteral("已完成。"));
        appendLog(custom->text());

        // 队列模式下自动接着做下一个。
        if (!m_queue.isEmpty() && m_queueIndex + 1 < m_queue.size())
        {
            advanceQueue(true);
        }
        else if (!m_queue.isEmpty())
        {
            advanceQueue(false);   // 走到队尾：清空并提示
        }
        break;

    case VideoEventKind::Failed:
        m_busy = false;
        refreshButtons();
        m_progressBar->setValue(0);
        m_progressLabel->setText(QStringLiteral("处理失败。"));
        appendLog(QStringLiteral("失败：%1").arg(custom->text()));

        if (!m_queue.isEmpty() && m_queueIndex + 1 < m_queue.size())
        {
            appendLog(QStringLiteral("继续处理队列里的下一个。"));
            advanceQueue(true);
        }
        break;

    case VideoEventKind::Canceled:
        m_busy = false;
        refreshButtons();
        m_progressBar->setValue(0);
        m_progressLabel->setText(QStringLiteral("已取消。未完成的输出文件已删除。"));
        appendLog(QStringLiteral("已取消。"));
        break;
    }

    return true;
}

void VideoEnhancePage::handleProgressEvent(int processed, int total,
                                           double averageFrameMs,
                                           double remainingSeconds)
{
    if (total > 0)
    {
        const int percent = qBound(0, processed * 100 / total, 100);

        m_progressBar->setValue(percent);

        m_progressLabel->setText(
            QStringLiteral("已处理 %1 / %2 帧（%3%）· 平均 %4 ms/帧 · 剩余约 %5")
            .arg(processed)
            .arg(total)
            .arg(percent)
            .arg(averageFrameMs, 0, 'f', 0)
            .arg(formatDuration(remainingSeconds)));
    }
    else
    {
        m_progressLabel->setText(
            QStringLiteral("已处理 %1 帧 · 平均 %2 ms/帧")
            .arg(processed)
            .arg(averageFrameMs, 0, 'f', 0));
    }
}

void VideoEnhancePage::appendLog(const QString& message)
{
    if (message.isEmpty())
        return;

    m_logView->appendPlainText(message);

    // 滚到底部，让用户看到最新一行。
    if (QScrollBar* bar = m_logView->verticalScrollBar())
        bar->setValue(bar->maximum());
}
