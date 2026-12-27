#pragma once

#include <QFutureWatcher>
#include <QImage>
#include <QList>
#include <QStringList>
#include <QWidget>

#include <atomic>
#include <memory>

class QComboBox;
class QFrame;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTableWidget;

// AI 图片超分辨率功能区。
//
// 布局：左侧 3/5 为原图与成品的预览和元信息，右侧 2/5 为图片投递、
// 任务列表、进度和开始/取消按钮。
//
// 约定：
//   * 用户必须点「开始增强」才开始跑，拖入或选择文件只做排队；
//   * 成品固定输出到原图所在文件夹，文件名追加 "_4x"，扩展名统一为 .png；
//   * 处理在后台线程执行，界面不会卡死，随时可以取消。
class ImageEnhancePage : public QWidget
{
public:
    explicit ImageEnhancePage(QWidget* parent = nullptr);
    ~ImageEnhancePage() override;

    ImageEnhancePage(const ImageEnhancePage&) = delete;
    ImageEnhancePage& operator=(const ImageEnhancePage&) = delete;

    // 从外部（主窗口拖放）加入图片路径。
    void addFiles(const QStringList& filePaths);

    bool isBusy() const;

    // 跟随主窗口的明暗主题切换样式。
    void setDarkTheme(bool dark);
    bool isDarkTheme() const;

    static bool isSupportedImageFile(const QString& path);

    enum class InputKind
    {
        None,
        Image,
        Ignored
    };

    // 把一次拖放的路径分成可取用的图片和需要忽略的内容。
    static void classifyPaths(const QStringList& paths,
        QStringList& images,
        QStringList& ignored);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;

    /// 接收后台线程投递过来的 WorkerEvent（进度 / 后端信息 / 说明文字）。
    bool event(QEvent* event) override;

private:
    struct Task
    {
        QString inputPath;
        QString outputPath;
        QString name;
        QString status;
        QString detail;
    };

    struct TaskResult
    {
        bool ok = false;
        bool canceled = false;
        QString error;
        QString outputPath;
        QString backendText;
        int sourceWidth = 0;
        int sourceHeight = 0;
        int outputWidth = 0;
        int outputHeight = 0;
        qint64 elapsedMs = 0;
    };

    // 后台线程回传给界面的进度消息。
    struct ProgressMessage
    {
        QString text;
        int percent = -1;
    };

    // 模型选择方式。
    //
    // 图片增强固定 4 倍（用户要求保持原有 4x 行为不变），
    // 所以这里只决定"用哪个模型"，不涉及倍数。
    enum class ModelMode
    {
        Automatic,  // 按画面内容自动挑（动漫用 AnimeVideo v3，实拍用 x4plus）
        Manual      // 用户在下拉框里指定
    };

    // ---- UI 搭建 ----
    void buildUi();
    QWidget* buildPreviewPanel();
    QWidget* buildImageCard(const QString& title,
        QScrollArea*& scroll,
        QLabel*& imageLabel,
        QLabel*& captionLabel);
    QWidget* buildTaskPanel();
    void applyStyle();

    // ---- 列表与预览 ----
    void refreshTaskTable();
    void onTaskSelectionChanged();
    void previewTask(int row);
    void showPreviewImage(QScrollArea* scroll, QLabel* label, const QImage& image);
    void resetPreview();
    void updateButtons();
    void openOutputFolder(int row);

    // ---- 处理流程 ----
    void startEnhancement();
    void startNextTask();
    void finishCurrentTask();
    void cancelEnhancement();
    void setBusy(bool busy);

    bool ensureModelAvailable(QString& modelPath, QString& error);

    // ---- 模型选择 ----
    void refreshModelCombo();
    void onModelModeChanged();
    void onModelComboChanged();

    // ---- 数据 ----
    QList<Task> m_tasks;

    QList<int> m_pendingRows;
    int m_pendingCursor = 0;
    int m_currentIndex = -1;
    int m_previewRow = -1;

    bool m_busy = false;
    bool m_cancelRequested = false;
    bool m_darkTheme = true;

    int m_successCount = 0;
    int m_failureCount = 0;

    int m_tileSize = 192;
    int m_overlap = 24;

    QString m_modelPath;
    QString m_backendText;

    // ---- 模型选择状态 ----
    //
    // 图片增强固定在 4 倍（用户明确要求图片功能保持 4x 不变），
    // 所以这里只有"用哪个模型"的可选项，没有倍数可调。
    ModelMode m_modelMode = ModelMode::Automatic;
    QString m_selectedModelId;

    // 本次实际使用的模型（自动模式下由内容分类决定），
    // 用于界面显示，避免用户以为自动模式"没有选模型"。
    QString m_activeModelName;
    int m_activeModelScale = 4;

    QImage m_previewSourceImage;
    QImage m_previewResultImage;
    QString m_previewSourcePath;
    QString m_previewResultPath;

    // ---- 控件 ----
    QScrollArea* m_sourceScroll = nullptr;
    QScrollArea* m_resultScroll = nullptr;

    QLabel* m_sourceImageLabel = nullptr;
    QLabel* m_resultImageLabel = nullptr;
    QLabel* m_sourceCaption = nullptr;
    QLabel* m_resultCaption = nullptr;

    QLabel* m_metaSource = nullptr;
    QLabel* m_metaOutput = nullptr;
    QLabel* m_metaModel = nullptr;
    QLabel* m_metaBackend = nullptr;

    // 模型选择控件
    QComboBox* m_modelModeCombo = nullptr;
    QComboBox* m_modelCombo = nullptr;
    QLabel* m_modelHint = nullptr;

    QTableWidget* m_taskTable = nullptr;

    QPushButton* m_addButton = nullptr;
    QPushButton* m_removeButton = nullptr;
    QPushButton* m_clearButton = nullptr;

    QStackedWidget* m_actionStack = nullptr;
    QPushButton* m_startButton = nullptr;
    QPushButton* m_cancelButton = nullptr;

    QProgressBar* m_progressBar = nullptr;
    QLabel* m_progressLabel = nullptr;

    QPlainTextEdit* m_summaryLog = nullptr;

    // ---- 后台任务 ----
    QFutureWatcher<TaskResult>* m_watcher = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelFlag;
};
