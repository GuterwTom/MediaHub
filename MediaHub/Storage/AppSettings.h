
#pragma once

#include <QSettings>
#include <QString>

// ============================================================
// AppSettings：应用设置的读写封装
// ============================================================
//
// 存储位置：Windows 注册表（QSettings::NativeFormat），
//          键为 HKEY_CURRENT_USER\Software\MediaHub。
//
// 用 QSettings 而不是自己写 JSON：
//   - 主题、窗口尺寸这类小配置用注册表天然合适；
//   - 不需要额外管理文件格式与版本。
class AppSettings
{
public:
    static AppSettings& instance();

    // 主题
    bool darkTheme() const;
    void setDarkTheme(bool dark);

    // 默认模型（图片增强）。空字符串表示"自动判断"。
    QString imageModelId() const;
    void setImageModelId(const QString& id);

    // 默认模型（视频增强）。
    QString videoModelId() const;
    void setVideoModelId(const QString& id);

    // 视频增强默认输出高度上限
    int videoOutputHeight() const;
    void setVideoOutputHeight(int height);

    // 实时增强默认参数
    int realtimeMaxInputHeight() const;
    void setRealtimeMaxInputHeight(int height);

    int realtimeOutputHeight() const;
    void setRealtimeOutputHeight(int height);

    // 网页「✦ 画面增强」的抓帧帧率：0=自动（按页面视频帧率估），
    // 30 / 60 = 固定帧率。默认 60（本机 GPU 扛得住，画面更跟手）。
    int liveCaptureFps() const;
    void setLiveCaptureFps(int fps);

    // 网页「✦ 画面增强」的显示方式：
    //   0 = 原位 1:1（只盖住网页里那块视频）
    //   1 = 适配窗口（按视频比例放大到网页区域能放下的最大尺寸）
    //   2 = 铺满网页区域（伪全屏）
    int liveDisplayMode() const;
    void setLiveDisplayMode(int mode);

    // 实时字幕的字幕样式（写进 ASS 头，libass 按 PlayRes 1920x1080 缩放）：
    //   字体名 / 字号 / 距底部边距。原来这三项写死成「微软雅黑 54 / 60」，
    //   4K 源上字太小、竖屏上又被裁，所以放到设置页让用户自己调。
    QString liveSubtitleFont() const;
    void setLiveSubtitleFont(const QString& font);
    int liveSubtitleFontSize() const;
    void setLiveSubtitleFontSize(int size);
    int liveSubtitleMarginBottom() const;
    void setLiveSubtitleMarginBottom(int margin);

    // 同步到磁盘（一般不需要手动调用，QSettings 会自动写）
    void sync();

    static QString organizationName() { return QStringLiteral("MediaHub"); }
    static QString applicationName() { return QStringLiteral("MediaHub"); }

private:
    AppSettings();

    QSettings m_settings;
};
