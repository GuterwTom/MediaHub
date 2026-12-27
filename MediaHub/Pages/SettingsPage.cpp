#include "SettingsPage.h"

#include "../Enhancement/Models/ModelCatalog.h"
#include "../Storage/AppSettings.h"
#include "../Storage/ResumeStore.h"
#include "../Storage/ShortcutRegistry.h"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFontComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
    QLabel* sectionTitle(const QString& text)
    {
        auto* label = new QLabel(text);
        label->setObjectName(QStringLiteral("SectionTitle"));
        return label;
    }

    QLabel* mutedText(const QString& text)
    {
        auto* label = new QLabel(text);
        label->setObjectName(QStringLiteral("Muted"));
        label->setWordWrap(true);
        return label;
    }

    QFrame* card()
    {
        auto* frame = new QFrame;
        frame->setObjectName(QStringLiteral("SettingsCard"));
        auto* layout = new QVBoxLayout(frame);
        layout->setContentsMargins(18, 16, 18, 16);
        layout->setSpacing(10);
        return frame;
    }

    QVBoxLayout* cardLayout(QFrame* frame)
    {
        return static_cast<QVBoxLayout*>(frame->layout());
    }
}

SettingsPage::SettingsPage(QWidget* parent)
    : QWidget(parent)
{
    const bool stored = AppSettings::instance().darkTheme();
    m_dark = stored;

    buildUi();
    applyStyle();
    refresh();
}

SettingsPage::~SettingsPage() = default;

void SettingsPage::buildUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(10);

    m_title = new QLabel(QStringLiteral("设置"));
    m_title->setObjectName(QStringLiteral("PageTitle"));

    m_subtitle = new QLabel(
        QStringLiteral("所有改动立即保存。快捷键可以按自己的习惯改，改完回浏览器直接用。"));
    m_subtitle->setObjectName(QStringLiteral("Muted"));
    m_subtitle->setWordWrap(true);

    root->addWidget(m_title);
    root->addWidget(m_subtitle);

    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll = scroll;

    auto* content = new QWidget;
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 8, 0);
    contentLayout->setSpacing(14);

    // ---------------- 外观 ----------------
    QFrame* appearance = card();
    QVBoxLayout* appearanceLayout = cardLayout(appearance);
    appearanceLayout->addWidget(sectionTitle(QStringLiteral("外观")));

    m_darkCheck = new QCheckBox(QStringLiteral("深色主题"));
    appearanceLayout->addWidget(toggleRow(m_darkCheck));
    appearanceLayout->addWidget(mutedText(
        QStringLiteral("切换后整个界面和网页背景一起变，立即生效。")));

    // ---------------- AI 增强默认值 ----------------
    QFrame* enhance = card();
    QVBoxLayout* enhanceLayout = cardLayout(enhance);
    enhanceLayout->addWidget(sectionTitle(QStringLiteral("AI 增强默认值")));

    m_imageModel = new QComboBox;
    m_videoModel = new QComboBox;
    m_videoOutput = new QComboBox;
    m_liveFps = new QComboBox;

    auto* imageRow = new QHBoxLayout;
    imageRow->addWidget(new QLabel(QStringLiteral("图片放大默认模型")));
    imageRow->addStretch();
    imageRow->addWidget(m_imageModel);

    auto* videoRow = new QHBoxLayout;
    videoRow->addWidget(new QLabel(QStringLiteral("视频放大默认模型")));
    videoRow->addStretch();
    videoRow->addWidget(m_videoModel);

    auto* outputRow = new QHBoxLayout;
    outputRow->addWidget(new QLabel(QStringLiteral("离线视频输出高度")));
    outputRow->addStretch();
    outputRow->addWidget(m_videoOutput);

    auto* fpsRow = new QHBoxLayout;
    fpsRow->addWidget(new QLabel(QStringLiteral("网页画面增强帧率")));
    fpsRow->addStretch();
    fpsRow->addWidget(m_liveFps);

    m_liveDisplay = new QComboBox;

    auto* displayRow = new QHBoxLayout;
    displayRow->addWidget(new QLabel(QStringLiteral("画面增强显示方式")));
    displayRow->addStretch();
    displayRow->addWidget(m_liveDisplay);

    enhanceLayout->addLayout(imageRow);
    enhanceLayout->addLayout(videoRow);
    enhanceLayout->addLayout(outputRow);
    enhanceLayout->addLayout(fpsRow);
    enhanceLayout->addLayout(displayRow);
    enhanceLayout->addWidget(mutedText(
        QStringLiteral("离线输出的「自动」会按源分辨率算目标高度；"
                       "网页增强的「自动」按页面视频帧率决定抓 30 还是 60。\n"
                       "放大由 shader 在覆盖层尺寸上完成，源分辨率不变；"
                       "右键「✦ 画面增强」按钮也能切显示方式。")));

    // ---------------- 实时字幕 ----------------
    QFrame* subtitle = card();
    QVBoxLayout* subtitleLayout = cardLayout(subtitle);
    subtitleLayout->addWidget(sectionTitle(QStringLiteral("实时字幕")));

    m_subFont = new QFontComboBox;
    m_subFont->setEditable(false);
    m_subSize = new QSpinBox;
    m_subSize->setRange(12, 200);
    m_subSize->setSingleStep(2);
    m_subSize->setSuffix(QStringLiteral(" 号"));
    m_subMargin = new QSpinBox;
    m_subMargin->setRange(0, 600);
    m_subMargin->setSingleStep(10);
    m_subMargin->setSuffix(QStringLiteral(" px"));

    auto* subFontRow = new QHBoxLayout;
    subFontRow->addWidget(new QLabel(QStringLiteral("字幕字体")));
    subFontRow->addStretch();
    subFontRow->addWidget(m_subFont);

    auto* subSizeRow = new QHBoxLayout;
    subSizeRow->addWidget(new QLabel(QStringLiteral("字幕字号")));
    subSizeRow->addStretch();
    subSizeRow->addWidget(m_subSize);

    auto* subMarginRow = new QHBoxLayout;
    subMarginRow->addWidget(new QLabel(QStringLiteral("距画面底部")));
    subMarginRow->addStretch();
    subMarginRow->addWidget(m_subMargin);

    subtitleLayout->addLayout(subFontRow);
    subtitleLayout->addLayout(subSizeRow);
    subtitleLayout->addLayout(subMarginRow);
    subtitleLayout->addWidget(mutedText(
        QStringLiteral("字号和底部距离都以 1080 高为基准，会按实际画面等比缩放。\n"
                       "改完对正在播放的实时字幕立即生效（识别助手会重启一次，"
                       "约 1 秒听不到声音）。")));

    // ---------------- 播放 ----------------
    QFrame* playback = card();
    QVBoxLayout* playbackLayout = cardLayout(playback);
    playbackLayout->addWidget(sectionTitle(QStringLiteral("播放")));

    m_resumeCheck = new QCheckBox(QStringLiteral("记住播放进度（断点续播）"));
    m_clearResume = new QPushButton(QStringLiteral("清空续播记录"));
    m_resumeCount = mutedText(QString());

    auto* resumeRow = new QHBoxLayout;
    resumeRow->addWidget(toggleRow(m_resumeCheck));
    resumeRow->addStretch();
    resumeRow->addWidget(m_clearResume);

    playbackLayout->addLayout(resumeRow);
    playbackLayout->addWidget(m_resumeCount);
    playbackLayout->addWidget(mutedText(
        QStringLiteral("只对超过 2 分钟的视频生效：看到 15 秒以后、"
                       "距结尾还有 20 秒以上才记录，下次打开自动跳到上次位置。")));

    // ---------------- 快捷键 ----------------
    QFrame* shortcuts = card();
    QVBoxLayout* shortcutLayout = cardLayout(shortcuts);
    shortcutLayout->addWidget(sectionTitle(QStringLiteral("快捷键")));

    m_shortcutTable = new QTableWidget(0, 3);
    m_shortcutTable->setHorizontalHeaderLabels(
        QStringList{QStringLiteral("范围"),
                    QStringLiteral("动作"),
                    QStringLiteral("快捷键")});
    m_shortcutTable->verticalHeader()->setVisible(false);
    m_shortcutTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_shortcutTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_shortcutTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_shortcutTable->setAlternatingRowColors(true);
    m_shortcutTable->setShowGrid(false);
    m_shortcutTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_shortcutTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_shortcutTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_shortcutTable->setMinimumHeight(300);

    m_editShortcut = new QPushButton(QStringLiteral("修改"));
    m_resetShortcut = new QPushButton(QStringLiteral("恢复此项"));
    m_resetAll = new QPushButton(QStringLiteral("全部恢复默认"));

    auto* shortcutButtons = new QHBoxLayout;
    shortcutButtons->addWidget(mutedText(
        QStringLiteral("双击一行也能直接改键；清空输入框 = 禁用这个快捷键。")));
    shortcutButtons->addStretch();
    shortcutButtons->addWidget(m_editShortcut);
    shortcutButtons->addWidget(m_resetShortcut);
    shortcutButtons->addWidget(m_resetAll);

    m_shortcutHint = mutedText(QString());

    shortcutLayout->addWidget(m_shortcutTable);
    shortcutLayout->addLayout(shortcutButtons);
    shortcutLayout->addWidget(m_shortcutHint);

    // ---------------- 关于 ----------------
    QFrame* about = card();
    QVBoxLayout* aboutLayout = cardLayout(about);
    aboutLayout->addWidget(sectionTitle(QStringLiteral("存储位置")));

    m_paths = mutedText(QString());
    m_paths->setTextInteractionFlags(Qt::TextSelectableByMouse);
    aboutLayout->addWidget(m_paths);

    contentLayout->addWidget(appearance);
    contentLayout->addWidget(enhance);
    contentLayout->addWidget(subtitle);
    contentLayout->addWidget(playback);
    contentLayout->addWidget(shortcuts);
    contentLayout->addWidget(about);
    contentLayout->addStretch();

    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    // ---------------- 连接 ----------------
    connect(m_darkCheck, &QCheckBox::toggled, this, [this](bool on)
    {
        if (m_loading)
        {
            return;
        }
        AppSettings::instance().setDarkTheme(on);
        m_dark = on;
        applyStyle();
        if (onThemeChanged)
        {
            onThemeChanged(on);
        }
    });

    connect(m_imageModel, &QComboBox::currentIndexChanged, this, [this](int index)
    {
        if (m_loading || index < 0)
        {
            return;
        }
        AppSettings::instance().setImageModelId(m_imageModel->itemData(index).toString());
    });

    connect(m_videoModel, &QComboBox::currentIndexChanged, this, [this](int index)
    {
        if (m_loading || index < 0)
        {
            return;
        }
        AppSettings::instance().setVideoModelId(m_videoModel->itemData(index).toString());
    });

    connect(m_videoOutput, &QComboBox::currentIndexChanged, this, [this](int index)
    {
        if (m_loading || index < 0)
        {
            return;
        }
        AppSettings::instance().setVideoOutputHeight(m_videoOutput->itemData(index).toInt());
    });

    connect(m_liveFps, &QComboBox::currentIndexChanged, this, [this](int index)
    {
        if (m_loading || index < 0)
        {
            return;
        }
        AppSettings::instance().setLiveCaptureFps(m_liveFps->itemData(index).toInt());
    });

    connect(m_liveDisplay, &QComboBox::currentIndexChanged, this, [this](int index)
    {
        if (m_loading || index < 0)
        {
            return;
        }
        const int mode = m_liveDisplay->itemData(index).toInt();
        AppSettings::instance().setLiveDisplayMode(mode);
        if (onLiveDisplayModeChanged)
        {
            onLiveDisplayModeChanged(mode);
        }
    });

    // 实时字幕样式：三项都立即落盘，正在跑的字幕由主窗口重启识别助手来应用。
    const auto notifySubtitleChanged = [this]()
    {
        if (onLiveSubtitleStyleChanged)
        {
            onLiveSubtitleStyleChanged();
        }
    };
    connect(m_subFont, &QFontComboBox::currentFontChanged, this, [this, notifySubtitleChanged](const QFont& font)
    {
        if (m_loading)
        {
            return;
        }
        AppSettings::instance().setLiveSubtitleFont(font.family());
        notifySubtitleChanged();
    });
    connect(m_subSize, &QSpinBox::valueChanged, this, [this, notifySubtitleChanged](int value)
    {
        if (m_loading)
        {
            return;
        }
        AppSettings::instance().setLiveSubtitleFontSize(value);
        notifySubtitleChanged();
    });
    connect(m_subMargin, &QSpinBox::valueChanged, this, [this, notifySubtitleChanged](int value)
    {
        if (m_loading)
        {
            return;
        }
        AppSettings::instance().setLiveSubtitleMarginBottom(value);
        notifySubtitleChanged();
    });

    connect(m_resumeCheck, &QCheckBox::toggled, this, [this](bool on)
    {
        if (m_loading)
        {
            return;
        }
        ResumeStore::setEnabled(on);
        refresh();
    });

    connect(m_clearResume, &QPushButton::clicked, this, [this]()
    {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("清空续播记录"),
            QStringLiteral("清空后所有视频下次都会从头播放，确定吗？"));
        if (answer == QMessageBox::Yes)
        {
            ResumeStore::instance().clearAll();
            refresh();
        }
    });

    connect(m_shortcutTable, &QTableWidget::itemDoubleClicked, this,
        [this](QTableWidgetItem*)
        {
            editShortcut(selectedShortcutRow());
        });

    connect(m_editShortcut, &QPushButton::clicked, this, [this]()
    {
        editShortcut(selectedShortcutRow());
    });

    connect(m_resetShortcut, &QPushButton::clicked, this, [this]()
    {
        resetShortcut(selectedShortcutRow());
    });

    connect(m_resetAll, &QPushButton::clicked, this, [this]()
    {
        resetAllShortcuts();
    });

    connect(m_shortcutTable, &QTableWidget::itemSelectionChanged, this, [this]()
    {
        const bool hasSelection = selectedShortcutRow() >= 0;
        m_editShortcut->setEnabled(hasSelection);
        m_resetShortcut->setEnabled(hasSelection);
    });

    m_editShortcut->setEnabled(false);
    m_resetShortcut->setEnabled(false);
}

void SettingsPage::refresh()
{
    if (m_loading)
    {
        return;
    }

    m_loading = true;

    AppSettings& settings = AppSettings::instance();

    m_darkCheck->setChecked(settings.darkTheme());
    m_resumeCheck->setChecked(ResumeStore::enabled());

    // 模型列表：一项「自动」+ 实际安装的模型。
    const auto fillModels = [](QComboBox* combo, const QString& current,
                               const QString& autoText)
    {
        combo->clear();
        combo->addItem(autoText, QStringLiteral("auto"));

        const auto installed = MediaHub::Enhancement::ModelCatalog::installed();
        for (const auto& model : installed)
        {
            combo->addItem(model.displayName, model.id);
        }

        int index = combo->findData(current);
        if (index < 0)
        {
            // 配过的模型文件被删了：照样显示出来，避免"设置被偷偷改掉"。
            combo->addItem(current, current);
            index = combo->count() - 1;
        }
        combo->setCurrentIndex(index);
    };

    fillModels(m_imageModel, settings.imageModelId(),
               QStringLiteral("自动（按画面内容判断）"));
    fillModels(m_videoModel, settings.videoModelId(),
               QStringLiteral("自动（按画面内容判断）"));

    m_videoOutput->clear();
    m_videoOutput->addItem(QStringLiteral("自动（按源分辨率）"), 0);
    m_videoOutput->addItem(QStringLiteral("1080p"), 1080);
    m_videoOutput->addItem(QStringLiteral("1440p（2K）"), 1440);
    m_videoOutput->addItem(QStringLiteral("2160p（4K）"), 2160);
    {
        int index = m_videoOutput->findData(settings.videoOutputHeight());
        if (index < 0)
        {
            m_videoOutput->addItem(QStringLiteral("%1p").arg(settings.videoOutputHeight()),
                                   settings.videoOutputHeight());
            index = m_videoOutput->count() - 1;
        }
        m_videoOutput->setCurrentIndex(index);
    }

    m_liveFps->clear();
    m_liveFps->addItem(QStringLiteral("自动"), 0);
    m_liveFps->addItem(QStringLiteral("最高 30 fps"), 30);
    m_liveFps->addItem(QStringLiteral("最高 60 fps"), 60);
    {
        int index = m_liveFps->findData(settings.liveCaptureFps());
        m_liveFps->setCurrentIndex(index < 0 ? 0 : index);
    }

    m_liveDisplay->clear();
    m_liveDisplay->addItem(QStringLiteral("原位 1:1"), 0);
    m_liveDisplay->addItem(QStringLiteral("放大 1.5 倍"), 1);
    m_liveDisplay->addItem(QStringLiteral("铺满网页区域"), 2);

    {
        int index = m_liveDisplay->findData(settings.liveDisplayMode());
        m_liveDisplay->setCurrentIndex(index < 0 ? 0 : index);
    }

    // 实时字幕样式
    {
        const QSignalBlocker b1(m_subFont);
        const QSignalBlocker b2(m_subSize);
        const QSignalBlocker b3(m_subMargin);
        m_subFont->setCurrentFont(QFont(settings.liveSubtitleFont()));
        m_subSize->setValue(settings.liveSubtitleFontSize());
        m_subMargin->setValue(settings.liveSubtitleMarginBottom());
    }

    m_resumeCount->setText(
        QStringLiteral("当前有 %1 条续播记录。").arg(ResumeStore::instance().count()));
    m_clearResume->setEnabled(ResumeStore::instance().count() > 0);

    refreshShortcuts();

    m_paths->setText(QStringLiteral(
        "设置：HKEY_CURRENT_USER\\Software\\MediaHub\n"
        "续播：%1\n"
        "日志：%2\\mediahub.log\n"
        "模型目录：%3")
        .arg(ResumeStore::storageFilePath(),
             QDir::toNativeSeparators(QDir::tempPath()),
             QDir::toNativeSeparators(
                 MediaHub::Enhancement::ModelCatalog::defaultModelRoot())));

    m_loading = false;
}

void SettingsPage::refreshShortcuts()
{
    const QVector<Shortcuts::Item>& items = Shortcuts::items();

    m_shortcutIds.clear();
    m_shortcutTable->setRowCount(items.size());

    for (int row = 0; row < items.size(); ++row)
    {
        const Shortcuts::Item& item = items.at(row);
        m_shortcutIds.append(item.id);

        auto* groupItem = new QTableWidgetItem(item.group);
        groupItem->setTextAlignment(Qt::AlignCenter);

        auto* actionItem = new QTableWidgetItem(item.label);

        const QKeySequence seq = Shortcuts::key(item.id);
        auto* keyItem = new QTableWidgetItem(
            seq.isEmpty() ? QStringLiteral("（已禁用）")
                          : seq.toString(QKeySequence::NativeText));
        keyItem->setTextAlignment(Qt::AlignCenter);

        if (seq.isEmpty())
        {
            keyItem->setForeground(QColor(m_dark ? QStringLiteral("#8b93a7")
                                                 : QStringLiteral("#8a93a5")));
        }

        m_shortcutTable->setItem(row, 0, groupItem);
        m_shortcutTable->setItem(row, 1, actionItem);
        m_shortcutTable->setItem(row, 2, keyItem);
    }

    const int customized = std::count_if(
        items.begin(), items.end(),
        [](const Shortcuts::Item& item) { return Shortcuts::isCustomized(item.id); });

    if (customized > 0)
    {
        m_shortcutHint->setText(
            QStringLiteral("已自定义 %1 个快捷键 · 双击修改 · 清空输入框可禁用")
                .arg(customized));
    }
    else
    {
        m_shortcutHint->setText(
            QStringLiteral("当前全部为默认键 · 双击修改 · 清空输入框可禁用"));
    }
}

int SettingsPage::selectedShortcutRow() const
{
    if (!m_shortcutTable)
    {
        return -1;
    }
    const auto ranges = m_shortcutTable->selectedRanges();
    if (ranges.isEmpty())
    {
        return -1;
    }
    return ranges.first().topRow();
}

void SettingsPage::editShortcut(int row)
{
    if (row < 0 || row >= m_shortcutIds.size())
    {
        return;
    }

    const QString id = m_shortcutIds.at(row);

    QString label;
    QString group;
    QKeySequence def;
    for (const Shortcuts::Item& item : Shortcuts::items())
    {
        if (item.id == id)
        {
            label = item.label;
            group = item.group;
            def = item.defaultKey;
            break;
        }
    }

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("修改快捷键 · %1").arg(label));
    dialog.setModal(true);
    dialog.setMinimumWidth(420);

    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(18, 18, 18, 14);
    layout->setSpacing(10);

    auto* hint = new QLabel(QStringLiteral("按下想用的组合键；留空表示禁用。"));
    hint->setWordWrap(true);
    hint->setObjectName(QStringLiteral("Muted"));

    auto* edit = new QKeySequenceEdit(Shortcuts::key(id));
    edit->setMinimumHeight(36);

    auto* warning = new QLabel;
    warning->setWordWrap(true);
    warning->setStyleSheet(QStringLiteral("color:#e06c75;"));
    warning->hide();

    auto* defaults = new QLabel(
        QStringLiteral("默认：%1 · 范围：%2")
            .arg(def.toString(QKeySequence::NativeText), group));
    defaults->setObjectName(QStringLiteral("Muted"));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));

    layout->addWidget(hint);
    layout->addWidget(edit);
    layout->addWidget(warning);
    layout->addWidget(defaults);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]()
    {
        const QKeySequence seq = edit->keySequence();
        const QString conflict = Shortcuts::conflictWith(id, seq);
        if (!conflict.isEmpty())
        {
            warning->setText(QStringLiteral("这个键已经给了「%1」，先给它改别的键。")
                                 .arg(conflict));
            warning->show();
            return;
        }
        dialog.accept();
    });

    connect(edit, &QKeySequenceEdit::keySequenceChanged, &dialog,
        [warning](const QKeySequence&) { warning->hide(); });

    if (dialog.exec() == QDialog::Accepted)
    {
        Shortcuts::setKey(id, edit->keySequence());
        refreshShortcuts();
        if (onShortcutsChanged)
        {
            onShortcutsChanged();
        }
    }
}

void SettingsPage::resetShortcut(int row)
{
    if (row < 0 || row >= m_shortcutIds.size())
    {
        return;
    }
    Shortcuts::resetKey(m_shortcutIds.at(row));
    refreshShortcuts();
    if (onShortcutsChanged)
    {
        onShortcutsChanged();
    }
}

void SettingsPage::resetAllShortcuts()
{
    const auto answer = QMessageBox::question(
        this, QStringLiteral("恢复默认快捷键"),
        QStringLiteral("把所有快捷键恢复成默认键？自定义的改键会丢掉。"));
    if (answer != QMessageBox::Yes)
    {
        return;
    }

    Shortcuts::resetAll();
    refreshShortcuts();
    if (onShortcutsChanged)
    {
        onShortcutsChanged();
    }
}

void SettingsPage::setDarkTheme(bool dark)
{
    if (m_dark == dark)
    {
        return;
    }
    m_dark = dark;
    applyStyle();
    refreshShortcuts();
}

bool SettingsPage::isDarkTheme() const
{
    return m_dark;
}

void SettingsPage::scrollToShortcuts()
{
    if (m_scroll && m_shortcutTable)
    {
        m_scroll->ensureWidgetVisible(m_shortcutTable, 0, 20);
    }
}

void SettingsPage::openShortcutEditor(const QString& id)
{
    const int row = m_shortcutIds.indexOf(id);
    if (row < 0)
    {
        return;
    }

    m_shortcutTable->selectRow(row);
    scrollToShortcuts();
    editShortcut(row);
}

void SettingsPage::syncLiveDisplayMode()
{
    if (!m_liveDisplay)
    {
        return;
    }

    const QSignalBlocker blocker(m_liveDisplay);
    const int index = m_liveDisplay->findData(AppSettings::instance().liveDisplayMode());
    if (index >= 0)
    {
        m_liveDisplay->setCurrentIndex(index);
    }
}

QWidget* SettingsPage::toggleRow(QCheckBox* box)
{
    auto* row = new QWidget;
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    layout->addWidget(box);
    layout->addStretch();

    auto* state = new QLabel(row);
    state->setObjectName(QStringLiteral("ToggleState"));
    layout->addWidget(state);

    const auto sync = [box, state]()
    {
        state->setText(box->isChecked() ? QStringLiteral("已开启")
                                        : QStringLiteral("已关闭"));
    };

    sync();
    connect(box, &QCheckBox::toggled, row, [sync](bool) { sync(); });

    return row;
}

void SettingsPage::applyStyle()
{
    const QString panel = m_dark ? QStringLiteral("#2a2f3a") : QStringLiteral("#f4f6fa");
    const QString cardBg = m_dark ? QStringLiteral("#242936") : QStringLiteral("#ffffff");
    const QString text = m_dark ? QStringLiteral("#e6e9f0") : QStringLiteral("#1c2230");
    const QString border = m_dark ? QStringLiteral("#3a4150") : QStringLiteral("#d8dee9");
    const QString accent = QStringLiteral("#5b6ee1");
    const QString muted = m_dark ? QStringLiteral("#8b93a7") : QStringLiteral("#6b7488");

    setStyleSheet(QStringLiteral(R"(
        QLabel#PageTitle {
            color: %1;
            font-size: 22px;
            font-weight: 600;
        }
        QLabel#Muted {
            color: %2;
        }
        QLabel#SectionTitle {
            color: %1;
            font-size: 15px;
            font-weight: 600;
        }
        QFrame#SettingsCard {
            background: %3;
            border: 1px solid %4;
            border-radius: 10px;
        }
        QScrollArea, QScrollArea > QWidget > QWidget {
            background: transparent;
        }
        QComboBox, QPushButton {
            background: %5;
            color: %1;
            border: 1px solid %4;
            border-radius: 6px;
            padding: 6px 12px;
            min-height: 18px;
        }
        QComboBox {
            min-width: 220px;
        }
        QComboBox QAbstractItemView {
            background: %5;
            color: %1;
            border: 1px solid %4;
            selection-background-color: %6;
            selection-color: #ffffff;
        }
        QPushButton:hover {
            border-color: %6;
        }
        QPushButton:disabled {
            color: %2;
            border-color: %4;
        }
        QCheckBox {
            color: %1;
            spacing: 8px;
        }
        QLabel#ToggleState {
            color: %2;
            font-size: 12px;
        }
        QCheckBox::indicator {
            width: 16px;
            height: 16px;
            border: 1px solid %4;
            border-radius: 4px;
            background: %5;
        }
        QCheckBox::indicator:checked {
            background: %6;
            border-color: %6;
        }
        QTableWidget {
            background: %5;
            color: %1;
            border: 1px solid %4;
            border-radius: 8px;
            gridline-color: %4;
            selection-background-color: %6;
            selection-color: #ffffff;
        }
        QHeaderView::section {
            background: %4;
            color: %1;
            border: none;
            border-bottom: 1px solid %4;
            padding: 7px 10px;
        }
        QKeySequenceEdit {
            background: %5;
            color: %1;
            border: 1px solid %6;
            border-radius: 6px;
            padding: 6px 10px;
        }
    )")
        .arg(text, muted, cardBg, border, panel, accent));
}
