
#include "AppSettings.h"

AppSettings& AppSettings::instance()
{
    static AppSettings settings;
    return settings;
}

AppSettings::AppSettings()
    : m_settings(QSettings::NativeFormat,
                 QSettings::UserScope,
                 organizationName(),
                 applicationName())
{
}

bool AppSettings::darkTheme() const
{
    return m_settings.value(QStringLiteral("appearance/darkTheme"), true).toBool();
}

void AppSettings::setDarkTheme(bool dark)
{
    m_settings.setValue(QStringLiteral("appearance/darkTheme"), dark);
}

QString AppSettings::imageModelId() const
{
    return m_settings.value(QStringLiteral("image/modelId"),
                            QStringLiteral("auto")).toString();
}

void AppSettings::setImageModelId(const QString& id)
{
    m_settings.setValue(QStringLiteral("image/modelId"), id);
}

QString AppSettings::videoModelId() const
{
    return m_settings.value(QStringLiteral("video/modelId"),
                            QStringLiteral("realesr-animevideov3-x4")).toString();
}

void AppSettings::setVideoModelId(const QString& id)
{
    m_settings.setValue(QStringLiteral("video/modelId"), id);
}

int AppSettings::videoOutputHeight() const
{
    return m_settings.value(QStringLiteral("video/outputHeight"), 1440).toInt();
}

void AppSettings::setVideoOutputHeight(int height)
{
    m_settings.setValue(QStringLiteral("video/outputHeight"), height);
}

int AppSettings::realtimeMaxInputHeight() const
{
    return m_settings.value(QStringLiteral("realtime/maxInputHeight"), 360).toInt();
}

void AppSettings::setRealtimeMaxInputHeight(int height)
{
    m_settings.setValue(QStringLiteral("realtime/maxInputHeight"), height);
}

int AppSettings::realtimeOutputHeight() const
{
    return m_settings.value(QStringLiteral("realtime/outputHeight"), 1440).toInt();
}

void AppSettings::setRealtimeOutputHeight(int height)
{
    m_settings.setValue(QStringLiteral("realtime/outputHeight"), height);
}

int AppSettings::liveCaptureFps() const
{
    return m_settings.value(QStringLiteral("live/captureFps"), 60).toInt();
}

void AppSettings::setLiveCaptureFps(int fps)
{
    m_settings.setValue(QStringLiteral("live/captureFps"), fps);
}

int AppSettings::liveDisplayMode() const
{
    const int mode = m_settings.value(QStringLiteral("live/displayMode"), 0).toInt();
    return (mode < 0 || mode > 2) ? 0 : mode;
}

void AppSettings::setLiveDisplayMode(int mode)
{
    m_settings.setValue(QStringLiteral("live/displayMode"), mode);
}

QString AppSettings::liveSubtitleFont() const
{
    const QString font = m_settings.value(QStringLiteral("live/subtitleFont")).toString();
    return font.isEmpty() ? QStringLiteral("Microsoft YaHei") : font;
}

void AppSettings::setLiveSubtitleFont(const QString& font)
{
    m_settings.setValue(QStringLiteral("live/subtitleFont"), font);
}

int AppSettings::liveSubtitleFontSize() const
{
    const int size = m_settings.value(QStringLiteral("live/subtitleFontSize"), 54).toInt();
    return qBound(12, size, 200);
}

void AppSettings::setLiveSubtitleFontSize(int size)
{
    m_settings.setValue(QStringLiteral("live/subtitleFontSize"), qBound(12, size, 200));
}

int AppSettings::liveSubtitleMarginBottom() const
{
    const int margin = m_settings.value(QStringLiteral("live/subtitleMarginBottom"), 60).toInt();
    return qBound(0, margin, 600);
}

void AppSettings::setLiveSubtitleMarginBottom(int margin)
{
    m_settings.setValue(QStringLiteral("live/subtitleMarginBottom"), qBound(0, margin, 600));
}

void AppSettings::sync()
{
    m_settings.sync();
}
