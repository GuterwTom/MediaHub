
#include "RealtimeEnhancePage.h"

#include "../Browser/WebViewWidget.h"
#include "../Enhancement/Core/EnhancementEngine.h"
#include "../Enhancement/Models/ModelCatalog.h"
#include "../Realtime/FrameGrabber.h"
#include "../Realtime/RealtimeEnhancer.h"

#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include <atomic>
#include <cmath>

namespace
{
    using namespace MediaHub::Enhancement;

    // 后台线程把增强好的帧回传给界面用的自定义事件。
    enum class RealtimeEventKind
    {
        Frame,
        Log,
        Stopped
    };

    class RealtimeEvent : public QEvent
    {
    public:
        static QEvent::Type typeId()
        {
            static const QEvent::Type type =
                static_cast<QEvent::Type>(QEvent::registerEventType());
            return type;
        }

        RealtimeEvent(RealtimeEventKind kind,
                      const QImage& image,
                      long long enhanceMs,
                      int sourceWidth,
                      int sourceHeight,
                      QString text)
            : QEvent(typeId())
            , m_kind(kind)
            , m_image(image)
            , m_enhanceMs(enhanceMs)
            , m_sourceWidth(sourceWidth)
            , m_sourceHeight(sourceHeight)
            , m_text(std::move(text))
        {
        }

        RealtimeEventKind kind() const { return m_kind; }
        const QImage& image() const { return m_image; }
        long long enhanceMs() const { return m_enhanceMs; }
        int sourceWidth() const { return m_sourceWidth; }
        int sourceHeight() const { return m_sourceHeight; }
        const QString& text() const { return m_text; }

    private:
        RealtimeEventKind m_kind;
        QImage m_image;
        long long m_enhanceMs;
        int m_sourceWidth;
        int m_sourceHeight;
        QString m_text;
    };

    QString findModelFile(const QString& id)
    {
        // 和 VideoEnhancePage 的模型查找保持一致。
        if (const ModelDescriptor* model = ModelCatalog::findById(id))
        {
            return ModelCatalog::resolvePath(*model);
        }

        return QString();
    }
}

RealtimeEnhancePage::RealtimeEnhancePage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("RealtimeEnhancePage"));

    buildUi();
    applyStyle();
}

RealtimeEnhancePage::~RealtimeEnhancePage()
{
    stopEnhancement();
}

void RealtimeEnhancePage::setViewProvider(std::function<WebViewWidget*()> provider)
{
    m_viewProvider = std::move(provider);
}

void RealtimeEnhancePage::setDarkTheme(bool dark)
{
    m_dark = dark;
    applyStyle();
}

void RealtimeEnhancePage::buildUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 18, 22, 12);
    root->setSpacing(12);

    m_title = new QLabel(QStringLiteral("AI 超分预览（实验）"), this);
    m_title->setObjectName(QStringLiteral("PageTitle"));

    m_subtitle = new QLabel(
        QStringLiteral("这一页只做「模型效果预览」：抓当前网页的画面、逐帧跑 ONNX 超分，"
                       "结果显示在下面的预览框里，不会改动正在播放的画面。\n"
                       "看片请用右上角「✦ 画面增强」（着色器，实时 30/60fps）；"
                       "要真超分就导出后用「AI 视频」离线增强。"),
        this);
    m_subtitle->setObjectName(QStringLiteral("Muted"));
    m_subtitle->setWordWrap(true);

    root->addWidget(m_title);
    root->addWidget(m_subtitle);

    // ---- 预览 ----
    auto* previewFrame = new QFrame(this);
    previewFrame->setObjectName(QStringLiteral("RealtimePreviewFrame"));
    previewFrame->setMinimumHeight(260);

    auto* previewLayout = new QVBoxLayout(previewFrame);
    previewLayout->setContentsMargins(8, 8, 8, 8);

    m_previewLabel = new QLabel(QStringLiteral("尚未开始。\n\n请先在首页打开视频并播放，然后点下方「开始增强」。"), this);
    m_previewLabel->setObjectName(QStringLiteral("PreviewImage"));
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setWordWrap(true);
    m_previewLabel->setMinimumHeight(240);

    previewLayout->addWidget(m_previewLabel, 1);

    root->addWidget(previewFrame, 1);

    m_previewInfo = new QLabel(QStringLiteral("增强画面：—"), this);
    m_previewInfo->setObjectName(QStringLiteral("MetaLine"));
    root->addWidget(m_previewInfo);

    // ---- 参数 ----
    auto* paramFrame = new QFrame(this);
    paramFrame->setObjectName(QStringLiteral("ParamBox"));

    auto* paramLayout = new QGridLayout(paramFrame);
    paramLayout->setContentsMargins(14, 10, 14, 10);
    paramLayout->setHorizontalSpacing(10);
    paramLayout->setVerticalSpacing(8);

    paramLayout->addWidget(new QLabel(QStringLiteral("模型："), paramFrame), 0, 0);

    m_modelCombo = new QComboBox(paramFrame);
    m_modelCombo->setMinimumWidth(240);

    // 只列出磁盘上真实存在的模型。
    // 之前用的是 available()，会把没下载的模型也列出来，选中后启动才报错；
    // 现在与 AI 图片页保持一致，按 installed() 过滤。
    for (const ModelDescriptor& model : ModelCatalog::installed())
    {
        m_modelCombo->addItem(
            QStringLiteral("%1（%2x）").arg(model.displayName).arg(model.declaredScale),
            model.id);

        // 每个模型都给出"适合什么 + 相对速度"，实时模式下用户靠这两条选。
        QString tip = model.description;

        tip += QStringLiteral("\n内容类型：%1 · 相对速度：%2x（以 x4plus 为 1.0）")
                   .arg(contentKindText(model.intendedFor))
                   .arg(model.relativeSpeed, 0, 'f', 1);

        if (model.id == QStringLiteral("realesr-general-x4v3"))
        {
            tip += QStringLiteral(
                "\n实测：192px 分块约 11 ms/块，是本机最快的通用模型，"
                "实拍、游戏、番剧都适合实时跑。");
        }
        else if (model.id == QStringLiteral("realesr-animevideov3-x4"))
        {
            tip += QStringLiteral(
                "\n实测：约 15 ms/块，动画视频的默认选择。");
        }
        else if (model.id == QStringLiteral("realesrgan-anime6b-x4"))
        {
            tip += QStringLiteral(
                "\n实测：约 47 ms/块，比 AnimeVideo v3 慢约 3 倍，"
                "画质更好但实时帧率会明显下降。");
        }
        else if (model.id == QStringLiteral("realesrgan-x2plus"))
        {
            tip += QStringLiteral(
                "\n输出像素只有 4 倍的 1/4，但网络是完整 RRDB，"
                "单帧耗时约为 AnimeVideo v3 的 4~5 倍。");
        }
        else if (model.id == QStringLiteral("realesrgan-x4plus"))
        {
            tip += QStringLiteral(
                "\n细节最强也最慢（约 175 ms/块），只适合离线。");
        }

        m_modelCombo->setItemData(m_modelCombo->count() - 1, tip, Qt::ToolTipRole);

        // 预算估算要用的两个数：模型倍率、192px 分块的实测耗时。
        // 这些数字来自离线基准和上面的 tooltip，用来在开跑前判断"跟不跟得上"。
        double blockMs = 40.0;
        if (model.id == QStringLiteral("realesr-general-x4v3"))        blockMs = 11.0;
        else if (model.id == QStringLiteral("realesr-animevideov3-x4")) blockMs = 15.0;
        else if (model.id == QStringLiteral("realesrgan-anime6b-x4"))   blockMs = 47.0;
        else if (model.id == QStringLiteral("realesrgan-x2plus"))       blockMs = 70.0;
        else if (model.id == QStringLiteral("realesrgan-x4plus"))       blockMs = 175.0;

        m_modelCombo->setItemData(m_modelCombo->count() - 1,
                                  model.declaredScale, Qt::UserRole + 1);
        m_modelCombo->setItemData(m_modelCombo->count() - 1,
                                  blockMs, Qt::UserRole + 2);

        if (model.id == QStringLiteral("realesr-animevideov3-x4"))
        {
            m_modelCombo->setCurrentIndex(m_modelCombo->count() - 1);
        }
    }

    if (m_modelCombo->count() == 0)
    {
        m_modelCombo->addItem(QStringLiteral("未找到模型文件"), QString());
        m_modelCombo->setEnabled(false);
    }

    paramLayout->addWidget(m_modelCombo, 0, 1, 1, 3);

    paramLayout->addWidget(new QLabel(QStringLiteral("推理设备："), paramFrame), 1, 0);

    m_deviceCombo = new QComboBox(paramFrame);
    m_deviceCombo->addItem(QStringLiteral("自动（有显卡用显卡）"), QStringLiteral("auto"));
    m_deviceCombo->addItem(QStringLiteral("仅 CPU"), QStringLiteral("cpu"));
    paramLayout->addWidget(m_deviceCombo, 1, 1);

    paramLayout->addWidget(new QLabel(QStringLiteral("取帧 fps："), paramFrame), 1, 2);

    m_fpsSpin = new QSpinBox(paramFrame);
    m_fpsSpin->setRange(1, 60);
    m_fpsSpin->setValue(15);
    paramLayout->addWidget(m_fpsSpin, 1, 3);

    paramLayout->addWidget(new QLabel(QStringLiteral("输入高度上限："), paramFrame), 2, 0);

    m_inputHeightSpin = new QSpinBox(paramFrame);
    m_inputHeightSpin->setRange(0, 2160);
    m_inputHeightSpin->setSingleStep(120);
    m_inputHeightSpin->setValue(360);
    m_inputHeightSpin->setSuffix(QStringLiteral(" px"));
    m_inputHeightSpin->setSpecialValueText(QStringLiteral("不限制"));
    m_inputHeightSpin->setToolTip(
        QStringLiteral("送进模型前先把画面缩到这个高度以内。实时模式最重要的性能开关：\n"
                       "720p 输入 4x 约 700ms/帧；先降到 360p 再 4x 约 150ms/帧。"));
    paramLayout->addWidget(m_inputHeightSpin, 2, 1);

    paramLayout->addWidget(new QLabel(QStringLiteral("输出高度上限："), paramFrame), 2, 2);

    m_outputHeightSpin = new QSpinBox(paramFrame);
    m_outputHeightSpin->setRange(0, 2160);
    m_outputHeightSpin->setSingleStep(120);
    m_outputHeightSpin->setValue(1440);
    m_outputHeightSpin->setSuffix(QStringLiteral(" px"));
    m_outputHeightSpin->setSpecialValueText(QStringLiteral("不限制"));
    paramLayout->addWidget(m_outputHeightSpin, 2, 3);

    // 「目标输出」：和播放器里的「输出」一个意思，直接选屏幕上想看到的高度，
    // 不用自己算"输入高度上限 × 模型倍率"该填多少。
    paramLayout->addWidget(new QLabel(QStringLiteral("目标输出："), paramFrame), 3, 0);

    m_targetCombo = new QComboBox(paramFrame);
    m_targetCombo->addItem(QStringLiteral("自动（输入上限 × 模型倍率）"), 0);
    m_targetCombo->addItem(QStringLiteral("1080P（1920×1080）"), 1080);
    m_targetCombo->addItem(QStringLiteral("1440P（2560×1440）"), 1440);
    m_targetCombo->addItem(QStringLiteral("2160P（3840×2160）"), 2160);
    m_targetCombo->setToolTip(
        QStringLiteral("选固定值会直接写进「输出高度上限」。\n"
                       "真正的放大倍率 = 目标 ÷ 实际送入模型的高度，倍率不够时下面会提示你降输入或换模型。"));
    paramLayout->addWidget(m_targetCombo, 3, 1);

    m_planLabel = new QLabel(QStringLiteral("方案：—"), paramFrame);
    m_planLabel->setObjectName(QStringLiteral("MetaLine"));
    m_planLabel->setWordWrap(true);
    paramLayout->addWidget(m_planLabel, 3, 2, 1, 2);

    QObject::connect(m_targetCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
        this, [this](int)
        {
            const int target = m_targetCombo->currentData().toInt();
            if (target > 0)
            {
                m_outputHeightSpin->setValue(target);
            }
            updatePlanNote();
        });

    QObject::connect(m_outputHeightSpin,
        QOverload<int>::of(&QSpinBox::valueChanged),
        this, [this](int) { updatePlanNote(); });
    QObject::connect(m_inputHeightSpin,
        QOverload<int>::of(&QSpinBox::valueChanged),
        this, [this](int) { updatePlanNote(); });
    QObject::connect(m_fpsSpin,
        QOverload<int>::of(&QSpinBox::valueChanged),
        this, [this](int) { updatePlanNote(); });
    QObject::connect(m_modelCombo,
        QOverload<int>::of(&QComboBox::currentIndexChanged),
        this, [this](int) { updatePlanNote(); });

    paramLayout->setColumnStretch(1, 1);
    paramLayout->setColumnStretch(3, 1);

    root->addWidget(paramFrame);

    // ---- 操作 ----
    auto* actionRow = new QHBoxLayout();
    actionRow->setSpacing(8);

    m_startButton = new QPushButton(QStringLiteral("开始增强"), this);
    m_startButton->setObjectName(QStringLiteral("PrimaryButton"));
    m_startButton->setMinimumHeight(40);

    m_stopButton = new QPushButton(QStringLiteral("停止"), this);
    m_stopButton->setObjectName(QStringLiteral("SecondaryButton"));
    m_stopButton->setMinimumHeight(40);
    m_stopButton->setEnabled(false);

    actionRow->addWidget(m_startButton, 1);
    actionRow->addWidget(m_stopButton);

    root->addLayout(actionRow);

    // ---- 统计 ----
    m_statLabel = new QLabel(QStringLiteral("就绪"), this);
    m_statLabel->setObjectName(QStringLiteral("Muted"));
    m_statLabel->setWordWrap(true);
    root->addWidget(m_statLabel);

    // ---- 日志 ----
    m_logView = new QPlainTextEdit(this);
    m_logView->setReadOnly(true);
    m_logView->setObjectName(QStringLiteral("LogView"));
    root->addWidget(m_logView, 1);

    // 统计刷新定时器（每秒刷一次即可）。
    m_statTimer = new QTimer(this);
    m_statTimer->setInterval(1000);
    QObject::connect(m_statTimer, &QTimer::timeout,
        this, [this]() { updateStatistics(); });

    QObject::connect(m_startButton, &QPushButton::clicked,
        this, [this]() { startEnhancement(); });

    QObject::connect(m_stopButton, &QPushButton::clicked,
        this, [this]() { stopEnhancementInternal(); });

    updatePlanNote();
}

void RealtimeEnhancePage::applyStyle()
{
    if (m_dark)
    {
        setStyleSheet(QStringLiteral(R"(
            QLabel#PageTitle { color: #e6e9f0; font-size: 22px; font-weight: 600; }
            QLabel#Muted { color: #8b91a1; font-size: 12px; }
            QLabel#MetaLine { color: #c7ccd8; font-size: 12px; }
            QLabel#PreviewImage { color: #6f7688; font-size: 12px; padding: 16px; }
            QFrame#RealtimePreviewFrame {
                background: #15181f; border: 1px solid #2a2f3a; border-radius: 10px;
            }
            QFrame#ParamBox {
                background: #1a1d25; border: 1px solid #2a2f3a; border-radius: 10px;
            }
            QComboBox, QSpinBox {
                background: #252934; border: 1px solid #2a2f3a;
                border-radius: 7px; padding: 5px 8px; color: #e6e8ee;
            }
            QComboBox:hover, QSpinBox:hover { border-color: #5865f2; }
            QPlainTextEdit#LogView {
                background: #15181f; border: 1px solid #2a2f3a;
                border-radius: 8px; font-size: 12px; color: #c7ccd8;
            }
        )"));
    }
    else
    {
        setStyleSheet(QStringLiteral(R"(
            QLabel#PageTitle { color: #1f2430; font-size: 22px; font-weight: 600; }
            QLabel#Muted { color: #7a8192; font-size: 12px; }
            QLabel#MetaLine { color: #333947; font-size: 12px; }
            QLabel#PreviewImage { color: #8d93a2; font-size: 12px; padding: 16px; }
            QFrame#RealtimePreviewFrame {
                background: #f7f8fb; border: 1px solid #dfe3ea; border-radius: 10px;
            }
            QFrame#ParamBox {
                background: #f7f8fb; border: 1px solid #dfe3ea; border-radius: 10px;
            }
            QComboBox, QSpinBox {
                background: #ffffff; border: 1px solid #dfe3ea;
                border-radius: 7px; padding: 5px 8px; color: #1f2430;
            }
            QComboBox:hover, QSpinBox:hover { border-color: #5865f2; }
            QPlainTextEdit#LogView {
                background: #f7f8fb; border: 1px solid #dfe3ea;
                border-radius: 8px; font-size: 12px; color: #333947;
            }
        )"));
    }
}

QString RealtimeEnhancePage::selectedModelPath() const
{
    const QString id = m_modelCombo->currentData().toString();
    return findModelFile(id);
}

void RealtimeEnhancePage::startEnhancement()
{
    if (m_running)
    {
        return;
    }

    WebViewWidget* view = m_viewProvider ? m_viewProvider() : nullptr;

    if (!view)
    {
        appendLog(QStringLiteral("没有可用的网页标签：请先在首页打开一个视频网页。"));
        return;
    }

    const QString modelPath = selectedModelPath();

    if (modelPath.isEmpty() || !QFileInfo::exists(modelPath))
    {
        appendLog(QStringLiteral("找不到模型文件：%1").arg(modelPath));
        return;
    }

    const QString deviceKey = m_deviceCombo->currentData().toString();
    const DevicePreference preference =
        (deviceKey == QStringLiteral("cpu")) ? DevicePreference::Cpu : DevicePreference::Auto;

    // 开跑前先把方案和不合理点写进日志，用户能马上看到为什么这样设。
    logPlanBeforeStart();

    // ---- 创建增强器 ----
    m_enhancer = std::make_unique<MediaHub::Realtime::RealtimeEnhancer>();
    m_enhancer->setOutputHeight(m_outputHeightSpin->value());
    m_enhancer->setMaxInputHeight(m_inputHeightSpin->value());

    m_avgEnhanceMs = 0.0;
    m_avgFrames = 0;
    m_budgetWarned = false;

    m_enhancer->setResultCallback([this](const MediaHub::Realtime::RealtimeEnhancer::FrameResult& result)
    {
        // 工作线程里回调，投递回界面线程显示。
        auto* ev = new RealtimeEvent(
            RealtimeEventKind::Frame,
            result.image,
            result.enhanceMs,
            result.sourceWidth,
            result.sourceHeight,
            QString());

        QCoreApplication::postEvent(this, ev);
    });

    m_enhancer->setLogCallback([this](const QString& message)
    {
        QCoreApplication::postEvent(this,
            new RealtimeEvent(RealtimeEventKind::Log, QImage(), 0, 0, 0, message));
    });

    std::string error;
    std::string fallbackReason;

    if (!m_enhancer->start(modelPath, preference, -1, error, &fallbackReason))
    {
        appendLog(QStringLiteral("启动增强失败：%1").arg(QString::fromStdString(error)));
        m_enhancer.reset();
        return;
    }

    if (!fallbackReason.empty())
    {
        appendLog(QString::fromStdString(fallbackReason));
    }

    appendLog(QStringLiteral("实时增强已启动：%1 · %2")
        .arg(m_enhancer->modelName())
        .arg(m_enhancer->backendText()));

    // ---- 创建取帧器 ----
    m_grabber = std::make_unique<FrameGrabber>(
        view,
        m_fpsSpin->value(),
        [this](const QImage& frame)
        {
            if (m_enhancer)
            {
                m_enhancer->submit(frame);
            }
        },
        [this](const QString& message)
        {
            QCoreApplication::postEvent(this,
                new RealtimeEvent(RealtimeEventKind::Log, QImage(), 0, 0, 0, message));
        });

    if (!m_grabber->start())
    {
        appendLog(QStringLiteral("取帧启动失败，增强已停止。"));
        m_enhancer->stop();
        m_enhancer.reset();
        m_grabber.reset();
        return;
    }

    m_running = true;
    m_startButton->setEnabled(false);
    m_stopButton->setEnabled(true);
    m_statTimer->start();

    m_statLabel->setText(QStringLiteral("运行中…"));
    appendLog(QStringLiteral("已开始取帧"));
}

void RealtimeEnhancePage::stopEnhancement()
{
    stopEnhancementInternal();
}

void RealtimeEnhancePage::stopEnhancementInternal()
{
    if (!m_running)
    {
        return;
    }

    m_running = false;
    m_startButton->setEnabled(true);
    m_stopButton->setEnabled(false);
    m_statTimer->stop();

    if (m_grabber)
    {
        m_grabber->stop();
        m_grabber.reset();
    }

    if (m_enhancer)
    {
        m_enhancer->stop();
        m_enhancer.reset();
    }

    m_statLabel->setText(QStringLiteral("已停止。"));
    appendLog(QStringLiteral("实时增强已停止。"));
}

void RealtimeEnhancePage::updateStatistics()
{
    if (!m_running)
    {
        return;
    }

    QString text;

    if (m_grabber)
    {
        text = m_grabber->statisticsText();
    }

    if (m_enhancer)
    {
        if (!text.isEmpty())
        {
            text += QStringLiteral(" · ");
        }

        text += m_enhancer->statisticsText();
    }

    m_statLabel->setText(text);
}

// 把"输入高度上限 × 模型倍率 → 输出"这条链算清楚，并在界面上直接说人话。
// 目的和播放器里的「输出」下拉一致：用户只说想要多大的画面，程序判断合不合理。
void RealtimeEnhancePage::updatePlanNote()
{
    if (!m_planLabel || !m_inputHeightSpin || !m_outputHeightSpin || !m_modelCombo || !m_fpsSpin)
    {
        return;
    }

    const int scale = m_modelCombo->currentData(Qt::UserRole + 1).toInt();
    const double blockMs = m_modelCombo->currentData(Qt::UserRole + 2).toDouble();

    if (scale <= 0)
    {
        m_planLabel->setText(QStringLiteral("方案：没有可用模型，无法估算"));
        return;
    }

    const int inH = m_inputHeightSpin->value();
    const int outLimit = m_outputHeightSpin->value();
    const int fps = qMax(1, m_fpsSpin->value());
    const double budget = 1000.0 / fps;

    if (inH <= 0)
    {
        m_planLabel->setText(QStringLiteral(
            "方案：输入不限制 → 直接拿网页原始分辨率送模型。1080p 一帧约 1.5 s，实时会卡成幻灯片，不建议。"));
        return;
    }

    const int outH = (outLimit > 0) ? qMin(inH * scale, outLimit) : inH * scale;
    const double ratio = double(outH) / double(inH);

    // 按 16:9 估分块数量，乘上模型的分块实测耗时，再算上取帧/缩放/回传的固定开销。
    const double inW = inH * 16.0 / 9.0;
    const int cols = qMax(1, int(qRound(inW / 192.0)));
    const int rows = qMax(1, int(qRound(inH / 192.0)));
    const double ms = blockMs * cols * rows + 40.0;

    QString text = QStringLiteral("方案：先降到 %1p → 模型 ×%2 → 输出 %3p（比输入大 %4×）· 约 %5 ms/帧，%6 fps 的预算是 %7 ms")
                       .arg(inH).arg(scale).arg(outH)
                       .arg(ratio, 0, 'f', 2)
                       .arg(qRound(ms)).arg(fps).arg(qRound(budget));

    if (outH <= inH)
    {
        text += QStringLiteral(" ⚠ 输出没比输入大，等于没放大");
    }
    else if (ms > budget)
    {
        text += QStringLiteral(" ⚠ 跟不上");
    }

    m_planLabel->setText(text);
}

void RealtimeEnhancePage::logPlanBeforeStart()
{
    updatePlanNote();

    const int scale = m_modelCombo->currentData(Qt::UserRole + 1).toInt();
    const double blockMs = m_modelCombo->currentData(Qt::UserRole + 2).toDouble();
    const int inH = m_inputHeightSpin->value();
    const int outLimit = m_outputHeightSpin->value();
    const int fps = qMax(1, m_fpsSpin->value());
    const double budget = 1000.0 / fps;

    if (scale <= 0 || blockMs <= 0.0)
    {
        return;
    }

    if (inH <= 0)
    {
        appendLog(QStringLiteral("提示：输入高度设为不限制，模型会吃满网页分辨率，单帧耗时可能到秒级。"
                                 "实时场景建议先降到 360~540p 再 ×%1。").arg(scale));
        return;
    }

    const double inW = inH * 16.0 / 9.0;
    const int cols = qMax(1, int(qRound(inW / 192.0)));
    const int rows = qMax(1, int(qRound(inH / 192.0)));
    const double ms = blockMs * cols * rows + 40.0;

    appendLog(QStringLiteral("方案：%1p（约 %2 个 192px 分块）→ 模型 ×%3，估计 %4 ms/帧；取帧 %5 fps 允许 %6 ms/帧。")
                  .arg(inH).arg(cols * rows).arg(scale)
                  .arg(qRound(ms)).arg(fps).arg(qRound(budget)));

    // 1) 输出上限压到输入以下：用户会得到"和原片一样大甚至更小"的画面。
    if (outLimit > 0 && outLimit <= inH)
    {
        appendLog(QStringLiteral("提示：输出上限 %1p 不大于输入上限 %2p，这次等于没放大（模型出来的 %3p 会被缩回去）。"
                                 "把「目标输出」调高，或者把输入上限降下来，让倍率真的生效。")
                      .arg(outLimit).arg(inH).arg(inH * scale));
    }
    // 2) 超过屏幕能显示的高度：多出来的像素只会被查看器缩没。
    else if (outLimit > 0)
    {
        if (QScreen* screen = QGuiApplication::primaryScreen())
        {
            const int screenH = qRound(screen->geometry().height() * screen->devicePixelRatio());
            if (outLimit > screenH)
            {
                appendLog(QStringLiteral("提示：输出上限 %1p 已经超过屏幕物理高度 %2p，"
                                         "多出来的像素在预览和播放里都看不到，白烧算力。")
                              .arg(outLimit).arg(screenH));
            }
        }
    }

    // 3) 耗时超预算：给出"输入降到多少"和"fps 降到多少"两个可行解。
    if (ms > budget)
    {
        // 反解：分块数 × 单块耗时 + 固定开销 ≤ 预算
        const double maxBlocks = qMax(1.0, (budget - 40.0) / blockMs);
        const int suggestH = qMax(120, int(192.0 * std::sqrt(maxBlocks * 9.0 / 16.0)) / 60 * 60);
        const int suggestFps = qMax(1, int(1000.0 / ms));

        appendLog(QStringLiteral("提示：按这个组合大概 %1 ms/帧，跟不上 %2 fps。两个改法二选一："
                                 "① 输入高度上限降到 %3p 左右；② 取帧 fps 降到 %4。"
                                 "跑起来之后下面会显示真实耗时，以那个为准。")
                      .arg(qRound(ms)).arg(fps).arg(suggestH).arg(suggestFps));
    }
}

// 运行后用真实耗时反推：跟不上取帧 fps 就提醒一次（不刷屏）。
void RealtimeEnhancePage::checkBudget(double enhanceMs)
{
    if (enhanceMs <= 0.0)
    {
        return;
    }

    ++m_avgFrames;
    m_avgEnhanceMs = m_avgEnhanceMs * 0.8 + enhanceMs * 0.2;

    if (m_avgFrames < 8 || m_budgetWarned || !m_fpsSpin)
    {
        return;
    }

    const double budget = 1000.0 / qMax(1, m_fpsSpin->value());

    if (m_avgEnhanceMs > budget * 1.15)
    {
        m_budgetWarned = true;

        appendLog(QStringLiteral("实测跟不上：最近平均 %1 ms/帧，取帧 %2 fps 只给 %3 ms。"
                                 "画面会掉帧（取帧器自动丢弃积压帧），建议降「输入高度上限」或降 fps。")
                      .arg(qRound(m_avgEnhanceMs))
                      .arg(m_fpsSpin->value())
                      .arg(qRound(budget)));
    }
}

void RealtimeEnhancePage::appendLog(const QString& message)
{
    if (message.isEmpty())
    {
        return;
    }

    m_logView->appendPlainText(message);

    if (QScrollBar* bar = m_logView->verticalScrollBar())
    {
        bar->setValue(bar->maximum());
    }
}

bool RealtimeEnhancePage::event(QEvent* event)
{
    if (event->type() != RealtimeEvent::typeId())
    {
        return QWidget::event(event);
    }

    auto* custom = static_cast<RealtimeEvent*>(event);

    switch (custom->kind())
    {
    case RealtimeEventKind::Frame:
    {
        const QImage& img = custom->image();

        if (img.isNull())
        {
            break;
        }

        // 先把增强帧推回网页（覆盖在 video 上方的 canvas）。
        // 这样用户切回首页看视频时，看到的是增强后的画面。
        if (m_grabber)
        {
            m_grabber->pushEnhancedFrame(img);
        }

        const int labelMax = 900;
        const QPixmap pix = QPixmap::fromImage(
            img.scaled(labelMax, labelMax, Qt::KeepAspectRatio, Qt::SmoothTransformation));

        m_previewLabel->setPixmap(pix);
        m_previewLabel->setText(QString());

        m_previewInfo->setText(
            QStringLiteral("输出 %1 × %2 · 输入 %3 × %4 · 本帧 %5 ms")
            .arg(img.width()).arg(img.height())
            .arg(custom->sourceWidth()).arg(custom->sourceHeight())
            .arg(custom->enhanceMs()));

        // 真实耗时和取帧 fps 对不上时提醒一次。
        checkBudget(custom->enhanceMs());
        break;
    }

    case RealtimeEventKind::Log:
        appendLog(custom->text());
        break;

    case RealtimeEventKind::Stopped:
        m_running = false;
        m_startButton->setEnabled(true);
        m_stopButton->setEnabled(false);
        m_statTimer->stop();
        m_statLabel->setText(custom->text());
        break;
    }

    return true;
}
