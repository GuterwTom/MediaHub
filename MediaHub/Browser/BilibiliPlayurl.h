
#pragma once

// B 站视频的真实播放地址解析。
//
// 背景：B 站播放器用的是 MSE，页面里的 <video>.currentSrc 是 blob:，
// mpv 拿不到。真实地址在 playurl 接口里：先按 WBI 规则签名，
// 再在页面上下文里 fetch（自动带上浏览器 Cookie，登录态才拿得到 1080P+），
// 拿到 dash.video / dash.audio 两条地址，分别交给 mpv 做主视频与音轨。
//
// 这里的 JS 是在页面里执行的，所以：
//   - fetch 默认带 credentials，等于用浏览器自己的登录态；
//   - 不用把 SESSDATA 之类的东西搬到 C++ 侧去拼请求。

#include <QString>
#include <QStringList>

namespace BilibiliPlayurl
{
    struct Media
    {
        bool ok = false;
        QString reason;      // 失败原因（给用户看的）
        QString videoUrl;    // DASH 视频流地址
        QString audioUrl;    // DASH 音频流地址（可能为空）

        // 音轨候选：baseUrl + backup_url 全收进来。
        // B 站音频常常和视频不在同一个 CDN 节点上，主地址偶发
        // "tls: IO error: End of file"，这时换 backup 就能出声，
        // 所以这里不做二选一，把能试的都留给播放器。
        QStringList audioUrls;
        QString title;
        QString qualityName; // 例如「1080P 高码率」
        int width = 0;
        int height = 0;
        double fps = 0.0;

        // 换源用：同一画质档的所有 CDN 节点（主地址 + backup），
        // 加上"同档其它编码 → 更低画质"的兜底地址，最多 6 条。
        QStringList videoUrls;
        QString codec;         // AVC / HEVC / AV1
        int bandwidth = 0;     // 码率（bps），画质好坏最直接的指标
        int qualityId = 0;     // B 站画质 id（80=1080P，112=1080P+，116=1080P60，120=4K…）
        QStringList qualityNames; // 这个视频可选的画质名（从低到高）
    };

    // 当前地址是否是 B 站的普通视频详情页（/video/BV...）。
    bool isVideoPage(const QString& url);

    // 在页面里执行、返回 JSON 字符串的脚本。
    QString buildResolveScript();

    // WebView2 的 ExecuteScript 不会等 Promise，所以按项目里已有的做法：
    // 先用 buildStartScript() 把 Promise 结果写进 window.__mhBili*，
    // 再用 buildPollScript() 轮询状态。
    QString buildStartScript();
    QString buildPollScript();

    // 解析 buildPollScript 的结果（{state, result} 的 JSON 字符串）。
    // state: running / done / none / error
    Media parseResult(bool scriptOk, const QString& raw);
}
