#include "ImageEnhancePage.h"

#include "../Enhancement/Core/EnhancementEngine.h"
#include "../Enhancement/Image/HeicLoader.h"
#include "../Enhancement/Image/ImageEnhancer.h"
#include "../Enhancement/Models/ModelCatalog.h"

#include <QAbstractItemView>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSize>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QThread>
#include <QUrl>
#include <QVBoxLayout>

#include <QtConcurrent/QtConcurrentRun>

namespace
{
    const QString kDefaultModelName = QStringLiteral("RealESRGAN_x4plus.onnx");

    const QStringList kSupportedSuffixes = {
        QStringLiteral("png"),
        QStringLiteral("jpg"),
        QStringLiteral("jpeg"),
        QStringLiteral("bmp"),
        QStringLiteral("webp"),
        QStringLiteral("tif"),
        QStringLiteral("tiff"),
        QStringLiteral("heic"),
        QStringLiteral("heif"),
        QStringLiteral("hif")
    };

    // 分块大小与重叠像素：
    // Real-ESRGAN 的感受野比较大，重叠太小会在块边界留接缝，
    // 这里默认 192 核心 + 24 像素上下文。
    constexpr int kDefaultTileSize = 192;
    constexpr int kDefaultOverlap = 24;

    QString formatDuration(qint64 ms)
    {
        if (ms <= 0)
            return QStringLiteral("-");

        if (ms < 1000)
            return QString::number(ms) + QStringLiteral(" 毫秒");

        const qint64 totalSeconds = ms / 1000;
        const qint64 minutes = totalSeconds / 60;
        const qint64 seconds = totalSeconds % 60;

        if (minutes <= 0)
            return QString::number(seconds) + QStringLiteral(" 秒");

        return QString::number(minutes) + QStringLiteral(" 分 ") +
            QString::number(seconds) + QStringLiteral(" 秒");
    }

    // <dir>/<base>.<ext>  ->  <dir>/<base>_4x.png
    QString buildOutputPath(const QString& inputPath, int scale)
    {
        const QFileInfo info(inputPath);

        const QString fileName =
            info.completeBaseName() + QStringLiteral("_") +
            QString::number(scale) + QStringLiteral("x.png");

        return info.absoluteDir().filePath(fileName);
    }

    QString statusColor(const QString& status)
    {
        if (status == QStringLiteral("完成"))
            return QStringLiteral("#4ade80");

        if (status == QStringLiteral("失败"))
            return QStringLiteral("#f87171");

        if (status == QStringLiteral("取消"))
            return QStringLiteral("#e5a54b");

        if (status == QStringLiteral("处理中"))
            return QStringLiteral("#8b9cff");

        return QStringLiteral("#8b91a1");
    }

    // 后台线程与界面之间只通过排队事件通信：
    //   进度（已完成 tile 数 / 总 tile 数）、后端信息、说明文字。
    // 这里刻意不使用信号槽 —— 一个带 Q_OBJECT 的类会触发 moc，
    // 而 moc 需要 AutoMoc 去派生 moc.exe 子进程，某些受限环境里会被拒绝。
    // 用 QEvent + QCoreApplication::postEvent 同样安全：postEvent 是线程安全的，
    // 事件只会投递到界面线程，不会在后台线程里碰控件。
    enum class WorkerEventKind
    {
        Progress,
        Backend,
        Message
    };

    class WorkerEvent : public QEvent
    {
    public:
        static QEvent::Type eventType()
        {
            static const QEvent::Type type =
                static_cast<QEvent::Type>(QEvent::registerEventType());
            return type;
        }

        WorkerEvent(WorkerEventKind kind, int value, int total, QString text)
            : QEvent(eventType())
            , kind(kind)
            , value(value)
            , total(total)
            , text(std::move(text))
        {
        }

        WorkerEventKind kind;
        int value = 0;
        int total = 0;
        QString text;
    };
}



// ---------------------------------------------------------------------
// 构造 / 析构
// ---------------------------------------------------------------------

ImageEnhancePage::ImageEnhancePage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("ImageEnhancePage"));
    setAcceptDrops(true);

    m_tileSize = kDefaultTileSize;
    m_overlap = kDefaultOverlap;

    m_watcher = new QFutureWatcher<TaskResult>(this);

    connect(m_watcher, &QFutureWatcher<TaskResult>::finished,
        this, [this]() { finishCurrentTask(); });

    buildUi();
    applyStyle();

    m_modelPath = QDir(QCoreApplication::applicationDirPath())
        .filePath(QStringLiteral("Models/") + kDefaultModelName);

    refreshTaskTable();
    resetPreview();
    updateButtons();
}

ImageEnhancePage::~ImageEnhancePage()
{
    if (m_cancelFlag)
        m_cancelFlag->store(true);

    if (m_watcher)
        m_watcher->waitForFinished();
}

bool ImageEnhancePage::isBusy() const
{
    return m_busy;
}

bool ImageEnhancePage::isSupportedImageFile(const QString& path)
{
    // 先看内容，再看名字。
    //
    // 只看扩展名会漏掉两种情况：
    //   1. 从浏览器下载的 HEIC 被存成了 .jpg（内容其实是 HEIC）
    //   2. 用户手动改过扩展名
    // 所以这里优先读文件头判断，扩展名只作为「读不出文件头时」的兜底。
    if (MediaHub::Enhancement::HeicLoader::looksLikeImageFile(path))
    {
        return true;
    }

    return kSupportedSuffixes.contains(QFileInfo(path).suffix().toLower());
}

void ImageEnhancePage::classifyPaths(const QStringList& paths,
    QStringList& images,
    QStringList& ignored)
{
    images.clear();
    ignored.clear();

    for (const QString& raw : paths)
    {
        const QFileInfo info(raw);

        if (!info.exists() || !info.isFile())
        {
            ignored << raw;
            continue;
        }

        // 只看内容，不看扩展名。
        //
        // 这里不能再调用 isSupportedImageFile()：它的扩展名兜底会把
        // 一个扩展名对得上、内容其实是别的格式的文件当成有效图片，
        // 结果是拖进来一大堆「看起来能加、实际打不开」的条目。
        // 真正的解码失败会在任务执行时给出明确原因。
        if (!MediaHub::Enhancement::HeicLoader::looksLikeImageFile(raw))
        {
            ignored << raw;
            continue;
        }

        images << info.absoluteFilePath();
    }
}

// ---------------------------------------------------------------------
// UI
// ---------------------------------------------------------------------

void ImageEnhancePage::buildUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    auto* splitter = new QSplitter(Qt::Horizontal);
    splitter->setObjectName(QStringLiteral("EnhanceSplitter"));
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(6);

    splitter->addWidget(buildPreviewPanel());
    splitter->addWidget(buildTaskPanel());

    // 左 3 : 右 2
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({ 600, 400 });

    root->addWidget(splitter, 1);
}

QWidget* ImageEnhancePage::buildPreviewPanel()
{
    auto* container = new QWidget();

    auto* column = new QVBoxLayout(container);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(10);

    auto* previews = new QHBoxLayout();
    previews->setSpacing(14);

    previews->addWidget(
        buildImageCard(QStringLiteral("原始图片"),
            m_sourceScroll, m_sourceImageLabel, m_sourceCaption), 1);

    previews->addWidget(
        buildImageCard(QStringLiteral("AI 输出"),
            m_resultScroll, m_resultImageLabel, m_resultCaption), 1);

    column->addLayout(previews, 1);

    // ---- 模型选择栏 ----
    //
    // 放在预览区下方、输出信息上方，位置在"看完图就想调参数"的地方。
    auto* modelBox = new QFrame();
    modelBox->setObjectName(QStringLiteral("ModelBox"));

    auto* modelLayout = new QGridLayout(modelBox);
    modelLayout->setContentsMargins(12, 8, 12, 8);
    modelLayout->setHorizontalSpacing(10);
    modelLayout->setVerticalSpacing(6);

    auto* modeLabel = new QLabel(QStringLiteral("模型选择："));
    modeLabel->setObjectName(QStringLiteral("PreviewCaption"));

    m_modelModeCombo = new QComboBox();
    m_modelModeCombo->addItem(QStringLiteral("自动（按画面内容判断）"),
        static_cast<int>(ModelMode::Automatic));
    m_modelModeCombo->addItem(QStringLiteral("手动指定"),
        static_cast<int>(ModelMode::Manual));
    m_modelModeCombo->setMinimumWidth(170);

    m_modelCombo = new QComboBox();
    m_modelCombo->setMinimumWidth(200);

    m_modelHint = new QLabel();
    m_modelHint->setObjectName(QStringLiteral("MetaLine"));
    m_modelHint->setWordWrap(true);

    // 单行排列时提示文字会把两个下拉框挤到按钮上（1280 宽窗口尤甚），
    // 改成两行网格：第一行是控件，第二行是整行提示。
    modelLayout->addWidget(modeLabel, 0, 0);
    modelLayout->addWidget(m_modelModeCombo, 0, 1);
    modelLayout->addWidget(m_modelCombo, 0, 2);
    modelLayout->setColumnStretch(2, 1);

    modelLayout->addWidget(m_modelHint, 1, 0, 1, 3);

    column->addWidget(modelBox);

    // 图片增强固定 4 倍：这里只列出 4 倍模型。
    refreshModelCombo();

    connect(m_modelModeCombo, &QComboBox::currentIndexChanged,
        this, [this](int) { onModelModeChanged(); });

    connect(m_modelCombo, &QComboBox::currentIndexChanged,
        this, [this](int) { onModelComboChanged(); });

    onModelModeChanged();

    auto* metaBox = new QFrame();
    metaBox->setObjectName(QStringLiteral("MetaBox"));

    auto* metaLayout = new QVBoxLayout(metaBox);
    metaLayout->setContentsMargins(12, 10, 12, 10);
    metaLayout->setSpacing(4);

    auto* metaTitle = new QLabel(
        QStringLiteral("输出信息（AI 放大结果不等于图片或视频的原生分辨率）"));
    metaTitle->setObjectName(QStringLiteral("PreviewCaption"));

    m_metaSource = new QLabel(QStringLiteral("原始分辨率：—"));
    m_metaOutput = new QLabel(QStringLiteral("AI 输出分辨率：—"));
    m_metaModel = new QLabel(QStringLiteral("增强模型：—"));
    m_metaBackend = new QLabel(QStringLiteral("推理后端：—"));

    metaLayout->addWidget(metaTitle);

    for (QLabel* label : { m_metaSource, m_metaOutput, m_metaModel, m_metaBackend })
    {
        label->setObjectName(QStringLiteral("MetaLine"));
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setWordWrap(true);
        metaLayout->addWidget(label);
    }

    column->addWidget(metaBox);

    return container;
}

QWidget* ImageEnhancePage::buildImageCard(
    const QString& title,
    QScrollArea*& scroll,
    QLabel*& imageLabel,
    QLabel*& captionLabel)
{
    auto* card = new QFrame();
    card->setObjectName(QStringLiteral("PreviewCard"));

    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(6);

    auto* titleLabel = new QLabel(title);
    titleLabel->setObjectName(QStringLiteral("PreviewCaption"));

    captionLabel = new QLabel(QStringLiteral("—"));
    captionLabel->setObjectName(QStringLiteral("Muted"));
    captionLabel->setWordWrap(true);

    scroll = new QScrollArea();
    scroll->setObjectName(QStringLiteral("PreviewScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setAlignment(Qt::AlignCenter);

    imageLabel = new QLabel(
        QStringLiteral("把图片拖到这里\n或点击右侧「选择图片…」"));
    imageLabel->setObjectName(QStringLiteral("PreviewImage"));
    imageLabel->setAlignment(Qt::AlignCenter);
    imageLabel->setWordWrap(true);
    imageLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);

    scroll->setWidget(imageLabel);

    layout->addWidget(titleLabel);
    layout->addWidget(scroll, 1);
    layout->addWidget(captionLabel);

    return card;
}

QWidget* ImageEnhancePage::buildTaskPanel()
{
    auto* panel = new QFrame();
    panel->setObjectName(QStringLiteral("DeliveryPanel"));

    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(10);

    auto* note = new QLabel(
        QStringLiteral("成品保存在原图所在的文件夹里，文件名固定追加 _4x，"
            "扩展名为 .png。例如 photo.jpg 的成品是 photo_4x.png。"));
    note->setObjectName(QStringLiteral("Muted"));
    note->setWordWrap(true);

    layout->addWidget(note);

    m_taskTable = new QTableWidget(0, 3);
    m_taskTable->setHorizontalHeaderLabels({
        QStringLiteral("文件"),
        QStringLiteral("状态"),
        QStringLiteral("输出文件")
        });
    m_taskTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_taskTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_taskTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_taskTable->setColumnWidth(1, 70);
    m_taskTable->verticalHeader()->setVisible(false);
    m_taskTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_taskTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_taskTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_taskTable->setAlternatingRowColors(true);
    m_taskTable->setMinimumHeight(140);

    connect(m_taskTable, &QTableWidget::itemSelectionChanged,
        this, [this]() { onTaskSelectionChanged(); });

    connect(m_taskTable, &QTableWidget::cellDoubleClicked,
        this, [this](int row, int) { openOutputFolder(row); });

    layout->addWidget(m_taskTable, 1);

    auto* fileRow = new QHBoxLayout();
    fileRow->setSpacing(8);

    m_addButton = new QPushButton(QStringLiteral("选择图片…"));
    m_addButton->setToolTip(QStringLiteral("也可以直接把图片拖进窗口"));

    m_removeButton = new QPushButton(QStringLiteral("移除所选"));
    m_clearButton = new QPushButton(QStringLiteral("清空列表"));

    fileRow->addWidget(m_addButton);
    fileRow->addWidget(m_removeButton);
    fileRow->addWidget(m_clearButton);
    fileRow->addStretch(1);

    layout->addLayout(fileRow);

    connect(m_addButton, &QPushButton::clicked, this, [this]()
        {
            const QStringList files = QFileDialog::getOpenFileNames(
                this,
                QStringLiteral("选择要增强的图片"),
                QString(),
                QStringLiteral(
                    "图片文件 (*.png *.jpg *.jpeg *.bmp *.webp *.tif *.tiff *.heic *.heif *.hif *.avif);;"
                    "所有文件 (*.*)"));

            if (!files.isEmpty())
                addFiles(files);
        });

    connect(m_removeButton, &QPushButton::clicked, this, [this]()
        {
            if (m_busy)
                return;

            const int row = m_taskTable->currentRow();

            if (row < 0 || row >= m_tasks.size())
                return;

            m_tasks.removeAt(row);

            if (m_previewRow == row)
            {
                m_previewRow = -1;
                resetPreview();
            }
            else if (m_previewRow > row)
            {
                --m_previewRow;
            }

            refreshTaskTable();
            updateButtons();
        });

    connect(m_clearButton, &QPushButton::clicked, this, [this]()
        {
            if (m_busy)
                return;

            m_tasks.clear();
            m_currentIndex = -1;
            m_previewRow = -1;
            m_successCount = 0;
            m_failureCount = 0;
            m_pendingRows.clear();
            m_pendingCursor = 0;

            if (m_summaryLog)
                m_summaryLog->clear();

            m_progressBar->setValue(0);
            m_progressLabel->setText(QStringLiteral("就绪"));

            resetPreview();
            refreshTaskTable();
            updateButtons();
        });

    m_startButton = new QPushButton(QStringLiteral("开始增强"));
    m_startButton->setObjectName(QStringLiteral("PrimaryButton"));
    m_startButton->setMinimumHeight(36);

    m_cancelButton = new QPushButton(QStringLiteral("取消"));
    m_cancelButton->setMinimumHeight(36);

    auto* startPage = new QWidget();
    auto* startLayout = new QHBoxLayout(startPage);
    startLayout->setContentsMargins(0, 0, 0, 0);
    startLayout->addWidget(m_startButton);

    auto* cancelPage = new QWidget();
    auto* cancelLayout = new QHBoxLayout(cancelPage);
    cancelLayout->setContentsMargins(0, 0, 0, 0);
    cancelLayout->addWidget(m_cancelButton);

    m_actionStack = new QStackedWidget();
    m_actionStack->addWidget(startPage);   // 0 = 空闲
    m_actionStack->addWidget(cancelPage);  // 1 = 处理中

    layout->addWidget(m_actionStack);

    connect(m_startButton, &QPushButton::clicked,
        this, [this]() { startEnhancement(); });

    connect(m_cancelButton, &QPushButton::clicked,
        this, [this]() { cancelEnhancement(); });

    m_progressBar = new QProgressBar();
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setTextVisible(false);
    m_progressBar->setFixedHeight(8);

    m_progressLabel = new QLabel(QStringLiteral("就绪"));
    m_progressLabel->setObjectName(QStringLiteral("Muted"));
    m_progressLabel->setWordWrap(true);

    layout->addWidget(m_progressBar);
    layout->addWidget(m_progressLabel);

    m_summaryLog = new QPlainTextEdit();
    m_summaryLog->setObjectName(QStringLiteral("SummaryLog"));
    m_summaryLog->setReadOnly(true);
    m_summaryLog->setPlaceholderText(
        QStringLiteral("处理完成后，这里会列出每个成品的完整路径。"));
    m_summaryLog->setMinimumHeight(64);
    m_summaryLog->setMaximumHeight(110);

    layout->addWidget(m_summaryLog);

    return panel;
}

void ImageEnhancePage::setDarkTheme(bool dark)
{
    if (m_darkTheme == dark)
        return;

    m_darkTheme = dark;
    applyStyle();
}

bool ImageEnhancePage::isDarkTheme() const
{
    return m_darkTheme;
}

void ImageEnhancePage::applyStyle()
{
    if (m_darkTheme)
    {
        setStyleSheet(QStringLiteral(R"(
            QLabel#PreviewCaption { color: #9aa1b2; font-size: 12px; }
            QLabel#Muted { color: #8b91a1; font-size: 12px; }
            QLabel#MetaLine { color: #c7ccd8; font-size: 12px; }
            QLabel#PreviewImage { color: #6f7688; font-size: 12px; padding: 16px; }
            QFrame#PreviewCard { background: #1d2029; border: 1px solid #2a2f3a; border-radius: 10px; }
            QFrame#MetaBox { background: #1a1d25; border: 1px solid #2a2f3a; border-radius: 10px; }
            QFrame#ModelBox { background: #1a1d25; border: 1px solid #2a2f3a; border-radius: 10px; }
            QComboBox {
                background: #252934; border: 1px solid #2a2f3a;
                border-radius: 7px; padding: 5px 8px; color: #e6e8ee;
            }
            QComboBox:hover { border-color: #5865f2; }
            QComboBox:disabled { color: #6f7688; background: #1d2029; }
            QComboBox QAbstractItemView {
                background: #252934; border: 1px solid #2a2f3a;
                selection-background-color: #5865f2; color: #e6e8ee;
            }
            QFrame#DeliveryPanel { background: #1d2029; border: 1px solid #2a2f3a; border-radius: 10px; }
            QScrollArea#PreviewScroll { background: transparent; border: none; }
            QPlainTextEdit#SummaryLog {
                background: #15181f; border: 1px solid #2a2f3a;
                border-radius: 8px; font-size: 12px;
            }
            QSplitter#EnhanceSplitter::handle { background: transparent; }
            QProgressBar { background: #252934; border: none; border-radius: 4px; }
            QProgressBar::chunk { background: #5865f2; border-radius: 4px; }
        )"));
    }
    else
    {
        setStyleSheet(QStringLiteral(R"(
            QLabel#PreviewCaption { color: #5a6273; font-size: 12px; }
            QLabel#Muted { color: #7a8192; font-size: 12px; }
            QLabel#MetaLine { color: #333947; font-size: 12px; }
            QLabel#PreviewImage { color: #8d93a2; font-size: 12px; padding: 16px; }
            QFrame#PreviewCard { background: #ffffff; border: 1px solid #dfe3ea; border-radius: 10px; }
            QFrame#MetaBox { background: #f7f8fb; border: 1px solid #dfe3ea; border-radius: 10px; }
            QFrame#ModelBox { background: #f7f8fb; border: 1px solid #dfe3ea; border-radius: 10px; }
            QComboBox {
                background: #ffffff; border: 1px solid #dfe3ea;
                border-radius: 7px; padding: 5px 8px; color: #1f2430;
            }
            QComboBox:hover { border-color: #5865f2; }
            QComboBox:disabled { color: #8d93a2; background: #f0f2f6; }
            QComboBox QAbstractItemView {
                background: #ffffff; border: 1px solid #dfe3ea;
                selection-background-color: #5865f2; color: #1f2430;
            }
            QFrame#DeliveryPanel { background: #ffffff; border: 1px solid #dfe3ea; border-radius: 10px; }
            QScrollArea#PreviewScroll { background: transparent; border: none; }
            QPlainTextEdit#SummaryLog {
                background: #f7f8fb; border: 1px solid #dfe3ea;
                border-radius: 8px; font-size: 12px; color: #333947;
            }
            QSplitter#EnhanceSplitter::handle { background: transparent; }
            QProgressBar { background: #e6e9f0; border: none; border-radius: 4px; }
            QProgressBar::chunk { background: #5865f2; border-radius: 4px; }
        )"));
    }
}

// ---------------------------------------------------------------------
// 投递
// ---------------------------------------------------------------------

void ImageEnhancePage::addFiles(const QStringList& filePaths)
{
    if (m_busy)
    {
        QMessageBox::information(this,
            QStringLiteral("正在处理"),
            QStringLiteral("当前这批图片还在处理，等它跑完再添加新的图片。"));
        return;
    }

    QStringList images;
    QStringList ignored;

    classifyPaths(filePaths, images, ignored);

    QStringList alreadyQueued;

    for (const QString& path : images)
    {
        bool duplicate = false;

        for (const Task& existing : m_tasks)
        {
            if (existing.inputPath.compare(path, Qt::CaseInsensitive) == 0)
            {
                duplicate = true;
                break;
            }
        }

        if (duplicate)
        {
            alreadyQueued << QFileInfo(path).fileName();
            continue;
        }

        Task task;
        task.inputPath = path;
        task.outputPath = buildOutputPath(
            path, MediaHub::Enhancement::kImageEnhancementScale);
        task.name = QFileInfo(path).fileName();
        task.status = QStringLiteral("等待");

        m_tasks.push_back(task);
    }

    refreshTaskTable();
    updateButtons();

    if (m_previewRow < 0 && !m_tasks.isEmpty())
    {
        m_taskTable->selectRow(m_tasks.size() - 1);
        previewTask(m_tasks.size() - 1);
    }

    if (!ignored.isEmpty() || !alreadyQueued.isEmpty())
    {
        QString text;

        if (!ignored.isEmpty())
        {
            text += QStringLiteral("以下内容不是受支持的图片格式，已忽略：\n");
            text += ignored.join(QStringLiteral("\n"));
        }

        if (!alreadyQueued.isEmpty())
        {
            if (!text.isEmpty())
                text += QStringLiteral("\n\n");

            text += QStringLiteral("以下图片已经在列表里，没有重复添加：\n");
            text += alreadyQueued.join(QStringLiteral("\n"));
        }

        QMessageBox::information(this,
            QStringLiteral("部分内容已跳过"), text);
    }
}

void ImageEnhancePage::dragEnterEvent(QDragEnterEvent* event)
{
    if (m_busy || !event->mimeData()->hasUrls())
        return;

    for (const QUrl& url : event->mimeData()->urls())
    {
        if (url.isLocalFile() && isSupportedImageFile(url.toLocalFile()))
        {
            event->acceptProposedAction();
            return;
        }
    }
}

void ImageEnhancePage::dropEvent(QDropEvent* event)
{
    if (m_busy)
        return;

    QStringList files;

    for (const QUrl& url : event->mimeData()->urls())
    {
        if (url.isLocalFile())
            files << url.toLocalFile();
    }

    if (files.isEmpty())
        return;

    event->acceptProposedAction();
    addFiles(files);
}

void ImageEnhancePage::dragLeaveEvent(QDragLeaveEvent* event)
{
    event->accept();
}
bool ImageEnhancePage::event(QEvent* event)
{
    if (event->type() != WorkerEvent::eventType())
        return QWidget::event(event);

    const auto* workerEvent = static_cast<const WorkerEvent*>(event);

    switch (workerEvent->kind)
    {
    case WorkerEventKind::Progress:
    {
        const int percent = qBound(0,
            static_cast<int>(static_cast<qint64>(workerEvent->value) * 100 /
                qMax(1, workerEvent->total)),
            100);

        // 只更新进度条，不覆盖当前任务的说明文字。
        m_progressBar->setValue(percent);
        break;
    }

    case WorkerEventKind::Backend:
    {
        m_backendText = workerEvent->text;
        m_metaBackend->setText(workerEvent->text);
        break;
    }

    case WorkerEventKind::Message:
    {
        if (!workerEvent->text.isEmpty())
            m_progressLabel->setText(workerEvent->text);
        break;
    }
    }

    return true;
}

// ---------------------------------------------------------------------
// 列表与预览
// ---------------------------------------------------------------------

void ImageEnhancePage::refreshTaskTable()
{
    m_taskTable->blockSignals(true);
    m_taskTable->setRowCount(m_tasks.size());

    for (int row = 0; row < m_tasks.size(); ++row)
    {
        const Task& task = m_tasks.at(row);

        auto* nameItem = new QTableWidgetItem(task.name);
        nameItem->setToolTip(task.inputPath);

        auto* statusItem = new QTableWidgetItem(task.status);
        statusItem->setForeground(QColor(statusColor(task.status)));
        statusItem->setTextAlignment(Qt::AlignCenter);

        if (!task.detail.isEmpty())
            statusItem->setToolTip(task.detail);

        auto* outputItem = new QTableWidgetItem(
            task.outputPath.isEmpty() ? QStringLiteral("—")
                                      : QFileInfo(task.outputPath).fileName());
        outputItem->setToolTip(task.outputPath);

        m_taskTable->setItem(row, 0, nameItem);
        m_taskTable->setItem(row, 1, statusItem);
        m_taskTable->setItem(row, 2, outputItem);
    }

    m_taskTable->blockSignals(false);
}

void ImageEnhancePage::onTaskSelectionChanged()
{
    const int row = m_taskTable->currentRow();

    if (row < 0 || row >= m_tasks.size())
        return;

    previewTask(row);
}

// 把任意尺寸的图片缩放到预览框里显示。
// 直接 setPixmap 交给 QLabel 的话，4 倍放大的 6000×4000 图会让界面卡住，
// 所以这里先在内存里缩到合理大小，滚动区尺寸锁定，滚动条居中。
void ImageEnhancePage::showPreviewImage(QScrollArea* scroll,
    QLabel* label,
    const QImage& image)
{
    const QSize box = scroll->viewport()->size();
    const int maxSide = qMax(240, qMax(box.width(), box.height()) - 8);

    QImage scaled = image;

    if (image.width() > maxSide || image.height() > maxSide)
    {
        scaled = image.scaled(
            maxSide, maxSide,
            Qt::KeepAspectRatio,
            Qt::SmoothTransformation);
    }

    label->setText(QString());
    label->setPixmap(QPixmap::fromImage(scaled));
    label->adjustSize();

    scroll->setWidgetResizable(false);
    label->resize(label->sizeHint());

    scroll->horizontalScrollBar()->setValue(
        (label->width() - box.width()) / 2);
    scroll->verticalScrollBar()->setValue(
        (label->height() - box.height()) / 2);
}

void ImageEnhancePage::resetPreview()
{
    m_previewSourceImage = QImage();
    m_previewResultImage = QImage();
    m_previewSourcePath.clear();
    m_previewResultPath.clear();

    for (QScrollArea* scroll : { m_sourceScroll, m_resultScroll })
    {
        scroll->setWidgetResizable(true);
    }

    m_sourceImageLabel->setPixmap(QPixmap());
    m_sourceImageLabel->setText(
        QStringLiteral("把图片拖到这里\n或点击右侧「选择图片…」"));

    m_resultImageLabel->setPixmap(QPixmap());
    m_resultImageLabel->setText(
        QStringLiteral("处理完成后，AI 结果会显示在这里"));

    m_sourceCaption->setText(QStringLiteral("—"));
    m_resultCaption->setText(QStringLiteral("—"));

    m_metaSource->setText(QStringLiteral("原始分辨率：—"));
    m_metaOutput->setText(QStringLiteral("AI 输出分辨率：—"));

    m_metaModel->setText(QStringLiteral("增强模型：%1（%2 倍）")
        .arg(m_activeModelName.isEmpty() ? QStringLiteral("Real-ESRGAN x4plus") : m_activeModelName)
        .arg(m_activeModelScale > 0 ? m_activeModelScale : MediaHub::Enhancement::kImageEnhancementScale));

    m_metaBackend->setText(m_backendText.isEmpty()
        ? QStringLiteral("推理后端：尚未初始化")
        : m_backendText);
}

void ImageEnhancePage::previewTask(int row)
{
    if (row < 0 || row >= m_tasks.size())
        return;

    m_previewRow = row;

    const Task& task = m_tasks.at(row);

    // ---- 原图 ----
    if (m_previewSourcePath != task.inputPath || m_previewSourceImage.isNull())
    {
        m_previewSourcePath = task.inputPath;
        m_previewSourceImage = QImage(task.inputPath);

        if (m_previewSourceImage.isNull()
            && MediaHub::Enhancement::HeicLoader::isHeicFile(task.inputPath))
        {
            QString heicError;
            MediaHub::Enhancement::HeicLoader::decode(task.inputPath, m_previewSourceImage, heicError);
        }
    }

    if (!m_previewSourceImage.isNull())
    {
        showPreviewImage(m_sourceScroll, m_sourceImageLabel, m_previewSourceImage);

        m_sourceCaption->setText(QStringLiteral("%1 × %2")
            .arg(m_previewSourceImage.width())
            .arg(m_previewSourceImage.height()));

        m_metaSource->setText(QStringLiteral("原始分辨率：%1 × %2")
            .arg(m_previewSourceImage.width())
            .arg(m_previewSourceImage.height()));
    }
    else
    {
        m_sourceScroll->setWidgetResizable(true);
        m_sourceImageLabel->setPixmap(QPixmap());
        m_sourceImageLabel->setText(QStringLiteral("无法读取这张图片"));
        m_sourceCaption->setText(task.name);
        m_metaSource->setText(QStringLiteral("原始分辨率：读取失败"));
    }

    // ---- 成品：只有文件真的存在才显示，避免把原图当成 AI 结果 ----
    const bool hasOutput = QFileInfo::exists(task.outputPath);

    if (hasOutput)
    {
        if (m_previewResultPath != task.outputPath || m_previewResultImage.isNull())
        {
            m_previewResultPath = task.outputPath;
            m_previewResultImage = QImage(task.outputPath);
        }

        if (!m_previewResultImage.isNull())
        {
            showPreviewImage(m_resultScroll, m_resultImageLabel, m_previewResultImage);

            m_resultCaption->setText(QStringLiteral("%1 × %2（%3）")
                .arg(m_previewResultImage.width())
                .arg(m_previewResultImage.height())
                .arg(QFileInfo(task.outputPath).fileName()));

            m_metaOutput->setText(QStringLiteral("AI 输出分辨率：%1 × %2")
                .arg(m_previewResultImage.width())
                .arg(m_previewResultImage.height()));
        }
        else
        {
            m_resultScroll->setWidgetResizable(true);
            m_resultImageLabel->setPixmap(QPixmap());
            m_resultImageLabel->setText(QStringLiteral("成品文件存在但无法读取"));
            m_metaOutput->setText(QStringLiteral("AI 输出分辨率：读取失败"));
        }
    }
    else
    {
        m_previewResultImage = QImage();
        m_previewResultPath.clear();

        m_resultScroll->setWidgetResizable(true);
        m_resultImageLabel->setPixmap(QPixmap());
        m_resultImageLabel->setText(QStringLiteral("尚未处理"));
        m_resultCaption->setText(task.name);
        m_metaOutput->setText(QStringLiteral("AI 输出分辨率：—"));
    }

    m_metaModel->setText(QStringLiteral("增强模型：%1（%2 倍）")
        .arg(m_activeModelName.isEmpty() ? QStringLiteral("Real-ESRGAN x4plus") : m_activeModelName)
        .arg(m_activeModelScale > 0 ? m_activeModelScale : MediaHub::Enhancement::kImageEnhancementScale));

    m_metaBackend->setText(m_backendText.isEmpty()
        ? QStringLiteral("推理后端：尚未初始化")
        : m_backendText);

    updateButtons();
}

void ImageEnhancePage::updateButtons()
{
    const bool hasSelection = m_taskTable->currentRow() >= 0;

    m_addButton->setEnabled(!m_busy);
    m_removeButton->setEnabled(!m_busy && hasSelection);
    m_clearButton->setEnabled(!m_busy && !m_tasks.isEmpty());
    m_startButton->setEnabled(!m_busy && !m_tasks.isEmpty());

    m_actionStack->setCurrentIndex(m_busy ? 1 : 0);
}

void ImageEnhancePage::openOutputFolder(int row)
{
    if (row < 0 || row >= m_tasks.size())
    {
        QMessageBox::information(this,
            QStringLiteral("没有可打开的位置"),
            QStringLiteral("请先在列表里选择一张图片。"));
        return;
    }

    const QString folder = QFileInfo(m_tasks.at(row).outputPath).absolutePath();

    if (folder.isEmpty())
        return;

    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

// ---------------------------------------------------------------------
// 处理流程
// ---------------------------------------------------------------------

void ImageEnhancePage::startEnhancement()
{
    if (m_busy || m_tasks.isEmpty())
        return;

    QString error;

    if (!ensureModelAvailable(m_modelPath, error))
    {
        QMessageBox::critical(this, QStringLiteral("无法加载 AI 模型"), error);
        return;
    }

    // 原文件已经不存在的不再排队，直接标记失败。
    m_pendingRows.clear();

    for (int i = 0; i < m_tasks.size(); ++i)
    {
        if (!QFileInfo::exists(m_tasks.at(i).inputPath))
        {
            m_tasks[i].status = QStringLiteral("失败");
            m_tasks[i].detail = QStringLiteral("原文件已不存在");
            continue;
        }

        m_pendingRows << i;
    }

    if (m_pendingRows.isEmpty())
    {
        refreshTaskTable();

        QMessageBox::information(this,
            QStringLiteral("没有可处理的图片"),
            QStringLiteral("列表里的原图都不存在了，请重新选择图片。"));

        return;
    }

    m_successCount = 0;
    m_failureCount = 0;
    m_pendingCursor = 0;
    m_cancelRequested = false;

    m_cancelFlag = std::make_shared<std::atomic_bool>(false);

    if (m_summaryLog)
        m_summaryLog->clear();

    m_progressBar->setValue(0);

    setBusy(true);

    startNextTask();
}

void ImageEnhancePage::startNextTask()
{
    // 前面所有图片都已经走完
    if (m_pendingCursor >= m_pendingRows.size())
    {
        setBusy(false);
        return;
    }

    // 用户点了取消：把剩下的任务统一标成"取消"
    if (m_cancelRequested)
    {
        for (int i = m_pendingCursor; i < m_pendingRows.size(); ++i)
        {
            const int row = m_pendingRows.at(i);

            m_tasks[row].status = QStringLiteral("取消");
            m_tasks[row].detail = QStringLiteral("已取消");
        }

        refreshTaskTable();

        setBusy(false);

        m_progressLabel->setText(
            QStringLiteral("已取消。已经处理完的成品仍然保留在原图所在文件夹里。"));

        return;
    }

    const int row = m_pendingRows.at(m_pendingCursor);

    m_currentIndex = row;

    m_tasks[row].status = QStringLiteral("处理中");
    m_tasks[row].detail.clear();

    refreshTaskTable();

    m_progressBar->setValue(0);

    m_progressLabel->setText(
        QStringLiteral("正在处理第 %1 / %2 张：%3")
        .arg(m_pendingCursor + 1)
        .arg(m_pendingRows.size())
        .arg(m_tasks.at(row).name));

    m_taskTable->selectRow(row);
    previewTask(row);

    const QString modelPath = m_modelPath;
    const QString inputPath = m_tasks.at(row).inputPath;
    const QString outputPath = m_tasks.at(row).outputPath;

    const int tileSize = m_tileSize;
    const int overlap = m_overlap;

    std::shared_ptr<std::atomic_bool> cancel = m_cancelFlag;

    // 后台线程只用 postEvent 投递，不直接碰任何控件。
    QWidget* const receiver = this;

    const auto postProgress = [receiver](int value, int total)
        {
            QCoreApplication::postEvent(receiver,
                new WorkerEvent(WorkerEventKind::Progress, value, total, QString()));
        };

    const auto postBackend = [receiver](const QString& text)
        {
            QCoreApplication::postEvent(receiver,
                new WorkerEvent(WorkerEventKind::Backend, 0, 0, text));
        };

    const auto postMessage = [receiver](const QString& text)
        {
            QCoreApplication::postEvent(receiver,
                new WorkerEvent(WorkerEventKind::Message, 0, 0, text));
        };

    m_watcher->setFuture(QtConcurrent::run([=]() -> TaskResult
        {
            TaskResult result;

            QElapsedTimer timer;
            timer.start();

            // 每个任务一个 enhancer。模型只在启动时加载一次，
            // 同一批图片共用这个 enhancer，避免每张图都重新读 64MB 模型。
            MediaHub::Enhancement::ImageEnhancer enhancer;

            std::string loadError;
            std::string fallbackReason;

            // 用 Auto：有可用的 DirectML 显卡就走 GPU，
            // 否则自动回退到 CPU，并把回退原因写进日志。
            if (!enhancer.loadModel(
                    modelPath.toStdWString(),
                    loadError,
                    MediaHub::Enhancement::DevicePreference::Auto,
                    &fallbackReason))
            {
                result.error = QStringLiteral("模型加载失败：") +
                    QString::fromStdString(loadError);
                return result;
            }

            if (!fallbackReason.empty())
            {
                postMessage(QStringLiteral("提示：") +
                    QString::fromStdString(fallbackReason));
            }

            result.backendText = QStringLiteral("推理后端：%1 · %2")
                .arg(QString::fromStdString(enhancer.backendName()))
                .arg(QString::fromStdString(enhancer.deviceName()));

            postBackend(result.backendText);

            QImage input(inputPath);

            // Qt 解不出来的，可能是被改了扩展名的 HEIC（从浏览器下载时会这样）。
            // 先做文件头嗅探，确认是 HEIC 再交给 libheif。
            if (input.isNull() && MediaHub::Enhancement::HeicLoader::isHeicFile(inputPath))
            {
                if (!MediaHub::Enhancement::HeicLoader::isAvailable())
                {
                    result.error = QStringLiteral("这是 HEIC 格式的图片，但当前版本没有集成 HEIC 解码器。%1")
                        .arg(MediaHub::Enhancement::HeicLoader::unavailableReason());
                    return result;
                }

                QString heicError;
                if (!MediaHub::Enhancement::HeicLoader::decode(inputPath, input, heicError))
                {
                    result.error = QStringLiteral("HEIC 解码失败：%1").arg(heicError);
                    return result;
                }
            }

            if (input.isNull())
            {
                result.error = QStringLiteral(
                    "无法读取这张图片。文件内容是「%1」格式，当前版本不支持。"
                    "支持的格式：PNG / JPEG / BMP / WebP / TIFF / HEIC / AVIF。")
                    .arg(MediaHub::Enhancement::HeicLoader::describeFormat(inputPath));
                return result;
            }

            result.sourceWidth = input.width();
            result.sourceHeight = input.height();

            QImage output;
            std::string enhanceError;

            const auto progress = [postProgress, cancel](int value, int total) -> bool
                {
                    if (cancel->load())
                        return false;

                    postProgress(value, total);
                    return true;
                };

            if (!enhancer.enhance(
                    input,
                    output,
                    enhanceError,
                    progress,
                    cancel.get(),
                    tileSize,
                    overlap))
            {
                result.canceled = cancel->load();

                result.error = result.canceled
                    ? QStringLiteral("已取消")
                    : QString::fromStdString(enhanceError);

                return result;
            }

            if (!output.save(outputPath, "PNG"))
            {
                result.error = QStringLiteral("成品保存失败：") + outputPath;
                return result;
            }

            result.ok = true;
            result.outputPath = outputPath;
            result.outputWidth = output.width();
            result.outputHeight = output.height();
            result.elapsedMs = timer.elapsed();

            return result;
        }));
}



void ImageEnhancePage::finishCurrentTask()
{
    const TaskResult result = m_watcher->result();

    const int row = m_currentIndex;

    if (!result.backendText.isEmpty())
        m_backendText = result.backendText;

    if (row >= 0 && row < m_tasks.size())
    {
        Task& task = m_tasks[row];

        if (result.ok)
        {
            task.status = QStringLiteral("完成");
            task.detail = QStringLiteral("用时 %1").arg(formatDuration(result.elapsedMs));

            ++m_successCount;

            if (m_summaryLog)
            {
                m_summaryLog->appendPlainText(
                    QStringLiteral("[完成] %1 → %2  （%3 × %4，用时 %5）")
                    .arg(task.name)
                    .arg(result.outputPath)
                    .arg(result.outputWidth)
                    .arg(result.outputHeight)
                    .arg(formatDuration(result.elapsedMs)));
            }

            // 强制重新读取刚生成的成品
            m_previewResultPath.clear();
        }
        else if (result.canceled)
        {
            task.status = QStringLiteral("取消");
            task.detail = QStringLiteral("已取消");

            if (m_summaryLog)
                m_summaryLog->appendPlainText(QStringLiteral("[取消] ") + task.name);
        }
        else
        {
            task.status = QStringLiteral("失败");
            task.detail = result.error;

            ++m_failureCount;

            if (m_summaryLog)
            {
                m_summaryLog->appendPlainText(
                    QStringLiteral("[失败] %1：%2").arg(task.name, result.error));
            }
        }

        m_progressBar->setValue(100);
    }

    ++m_pendingCursor;

    refreshTaskTable();

    if (m_previewRow == row && row >= 0)
        previewTask(row);

    startNextTask();
}

void ImageEnhancePage::cancelEnhancement()
{
    if (!m_busy)
        return;

    m_cancelRequested = true;

    if (m_cancelFlag)
        m_cancelFlag->store(true);

    m_cancelButton->setEnabled(false);
    m_cancelButton->setText(QStringLiteral("正在取消…"));

    m_progressLabel->setText(
        QStringLiteral("正在取消，当前这一小块跑完就会停下…"));
}

void ImageEnhancePage::setBusy(bool busy)
{
    m_busy = busy;

    if (!busy)
    {
        m_cancelRequested = false;

        m_cancelButton->setEnabled(true);
        m_cancelButton->setText(QStringLiteral("取消"));
    }

    updateButtons();

    if (!busy && !m_pendingRows.isEmpty())
    {
        const int total = m_pendingRows.size();

        m_progressLabel->setText(
            QStringLiteral("本批结束：成功 %1 张，失败 %2 张，共 %3 张。"
                "成品都在原图所在文件夹里，文件名带 _4x。")
            .arg(m_successCount)
            .arg(m_failureCount)
            .arg(total));
    }
}

// ---------------------------------------------------------------------
// 模型选择
// ---------------------------------------------------------------------

void ImageEnhancePage::refreshModelCombo()
{
    using namespace MediaHub::Enhancement;

    if (m_modelCombo == nullptr)
        return;

    // 填充期间屏蔽 currentIndexChanged，避免中途触发选型逻辑。
    const QSignalBlocker blocker(m_modelCombo);

    m_modelCombo->clear();

    // 图片增强固定 4 倍，所以只列 4 倍模型。
    std::vector<ModelDescriptor> fourTimes;

    for (const ModelDescriptor& model : ModelCatalog::installed())
    {
        if (model.declaredScale == kImageEnhancementScale)
            fourTimes.push_back(model);
    }

    for (const ModelDescriptor& model : fourTimes)
    {
        m_modelCombo->addItem(
            QStringLiteral("%1（%2倍）").arg(model.displayName).arg(model.declaredScale),
            model.id);
    }

    // 尽量恢复之前的选择
    if (!m_selectedModelId.isEmpty())
    {
        const int index = m_modelCombo->findData(m_selectedModelId);

        if (index >= 0)
            m_modelCombo->setCurrentIndex(index);
    }
}

void ImageEnhancePage::onModelModeChanged()
{
    if (m_modelModeCombo == nullptr)
        return;

    const int modeValue = m_modelModeCombo->currentData().toInt();

    m_modelMode = modeValue == static_cast<int>(ModelMode::Manual)
        ? ModelMode::Manual
        : ModelMode::Automatic;

    // 自动模式下模型下拉框禁用（内容由程序判断）。
    // 同时把下拉框的显示改成"自动选择"，否则用户会以为
    // 当前已经固定用了某个模型。
    if (m_modelCombo != nullptr)
    {
        m_modelCombo->setEnabled(m_modelMode == ModelMode::Manual);

        if (m_modelMode == ModelMode::Automatic)
        {
            const QSignalBlocker blocker(m_modelCombo);
            m_modelCombo->setToolTip(
                QStringLiteral("自动模式下由程序按画面内容选择模型"));
        }
        else
        {
            m_modelCombo->setToolTip(QString());
        }
    }

    if (m_modelHint == nullptr)
        return;

    if (m_modelMode == ModelMode::Automatic)
    {
        m_modelHint->setText(QStringLiteral(
            "动漫画风用 AnimeVideo v3（快且线条干净），实拍用 x4plus（细节最强）。"));
    }
    else
    {
        const int index = m_modelCombo != nullptr ? m_modelCombo->currentIndex() : -1;

        if (index < 0)
        {
            m_modelHint->setText(QStringLiteral(
                "没有找到可用的 4 倍模型，请把模型文件放进程序目录的 Models 文件夹。"));
            return;
        }

        const auto* model = MediaHub::Enhancement::ModelCatalog::findById(
            m_modelCombo->itemData(index).toString());

        m_modelHint->setText(model != nullptr
            ? model->description
            : QString());
    }
}

void ImageEnhancePage::onModelComboChanged()
{
    if (m_modelCombo == nullptr)
        return;

    m_selectedModelId = m_modelCombo->currentData().toString();

    if (m_modelMode == ModelMode::Manual)
        onModelModeChanged();
}

bool ImageEnhancePage::ensureModelAvailable(QString& modelPath, QString& error)
{
    error.clear();

    using namespace MediaHub::Enhancement;

    // 模型目录：<程序目录>/Models
    const QString modelRoot = ModelCatalog::defaultModelRoot();

    // 已安装的模型（文件确实在的）
    const auto installed = ModelCatalog::installed(modelRoot);

    if (installed.empty())
    {
        const QString available = ModelCatalog::defaultModelRoot();

        error = QStringLiteral("找不到任何 AI 模型文件。\n\n"
            "请把下面任意一个模型文件放到：\n%1\n\n"
            "  • RealESRGAN_x4plus.onnx      （通用 4 倍，画质最好、最慢）\n"
            "  • RealESRGAN_x2plus.onnx      （通用 2 倍，实时首选）\n"
            "  • RealESR-AnimeVideo-v3_x4.onnx（动画 4 倍，又快又好）")
            .arg(available);

        return false;
    }

    // 按用户选择（或自动）挑一个模型。
    const ModelDescriptor* chosen = nullptr;

    if (m_modelMode == ModelMode::Automatic)
    {
        // 自动模式：先看当前第一张图是动漫还是实拍。
        ContentKind content = ContentKind::Unknown;

        for (const Task& task : m_tasks)
        {
            const QImage probe(task.inputPath);

            if (!probe.isNull())
            {
                content = ModelCatalog::classifyImage(probe);
                break;
            }
        }

        chosen = ModelCatalog::pick(content, kImageEnhancementScale, installed);
    }
    else
    {
        // 手动模式：按 id 查；当前选中的模型可能已被删除，
        // 这时退回自动选择，避免直接报错卡住流程。
        if (!m_selectedModelId.isEmpty())
        {
            for (const ModelDescriptor& model : installed)
            {
                if (model.id == m_selectedModelId)
                {
                    chosen = &model;
                    break;
                }
            }
        }

        if (chosen == nullptr)
        {
            chosen = ModelCatalog::pick(
                ContentKind::Unknown, kImageEnhancementScale, installed);
        }
    }

    if (chosen == nullptr)
    {
        error = QStringLiteral("没有可用的 AI 模型。");
        return false;
    }

    modelPath = ModelCatalog::resolvePath(*chosen, modelRoot);

    if (!QFileInfo::exists(modelPath))
    {
        error = QStringLiteral("找不到 AI 模型文件：\n%1").arg(modelPath);
        return false;
    }

    // 把最终用的模型记下来，界面上显示"本次实际使用"。
    m_activeModelName = chosen->displayName;
    m_activeModelScale = chosen->declaredScale;

    return true;
}
