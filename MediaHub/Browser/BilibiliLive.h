#pragma once

// B 站直播间直链解析。
//
// 直播页面里的 <video> 同样是 MSE（blob:），mpv 打不开；
// 但直播的 playurl 接口会给出一条 http-flv / http-hls 的直链，
// mpv 可以直接播，还能顺带享受硬解 + Anime4K。
//
// 流程：页面里 /live/<房间号> → room_init 换成真实 room_id →
// getRoomPlayInfo 拿 stream/format/codec/url_info → 拼 host + base_url + extra。

#include <QString>
#include <QStringList>

namespace BilibiliLive
{
    struct Stream
    {
        bool ok = false;
        QString reason;      // 失败原因（给用户看）
        QStringList urls;    // http-flv / http-hls 候选（不同 CDN）
        QString title;
        QString format;      // flv / ts / fmp4
        int qn = 0;          // 10000 原画 / 400 蓝光 / 250 超清 / 150 高清
        int liveStatus = -1; // 0 未开播 / 1 直播中 / 2 轮播
    };

    // 当前地址是否是 B 站直播间页（live.bilibili.com/<号> 或 /live/<号>）。
    bool isLivePage(const QString& url);

    // 和 BilibiliPlayurl 一样：Promise 结果写进 window.__mhLive*，再轮询。
    QString buildStartScript();
    QString buildPollScript();

    Stream parseResult(bool scriptOk, const QString& raw);

    // 10000 → 原画，400 → 蓝光 …，仅用于界面展示。
    QString qualityName(int qn);
}
