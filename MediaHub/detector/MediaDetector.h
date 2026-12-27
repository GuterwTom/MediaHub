
#pragma once

#include "MediaInfo.h"

#include <QJsonObject>
#include <QString>

class MediaDetector
{
public:
    static QString detectionScript();

    // 实时取帧实验脚本（见 Browser/LiveFrameProbe.js）。
    // 返回一个 IIFE，执行后得到 Promise，resolve 出测量结果。
    static QString liveFrameProbeScript();

    static MediaInfo parseResult(const QString& result);

private:
    static MediaInfo parseObject(const QJsonObject& object);
};
