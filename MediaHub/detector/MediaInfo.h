
#pragma once

#include <QString>

enum class MediaType
{
    Unknown,
    WebPage,
    Video,
    Live
};

struct MediaInfo
{
    MediaType type = MediaType::Unknown;

    QString pageTitle;
    QString currentUrl;

    int videoCount = 0;
    int playingVideoCount = 0;

    bool hasVideo = false;
    bool hasVideoMetadata = false;
    bool hasLiveEvidence = false;

    bool isPlaying = false;
    bool isPaused = false;

    double duration = 0.0;
    int videoWidth = 0;
    int videoHeight = 0;

    QString status;
    QString reason;

    QString typeText() const
    {
        switch (type)
        {
        case MediaType::WebPage:
            return QStringLiteral("普通网页");
        case MediaType::Video:
            return QStringLiteral("点播视频");
        case MediaType::Live:
            return QStringLiteral("疑似直播");
        default:
            return QStringLiteral("无法判断");
        }
    }

    QString playbackText() const
    {
        if (!hasVideo)
            return QStringLiteral("未发现视频");

        if (isPlaying)
            return QStringLiteral("正在播放");

        if (isPaused)
            return QStringLiteral("已暂停");

        return QStringLiteral("视频未播放");
    }
};
