#include "Browser/BilibiliLive.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QUrl>

namespace
{
    const char* kResolveScript = R"JS((function () {
  function done(o) { return JSON.stringify(o); }
  function jf(url) {
    return fetch(url, { credentials: 'include', headers: { 'Accept': 'application/json' } })
      .then(function (r) { return r.json(); });
  }

  // 房间号：优先地址里的数字（live.bilibili.com/12345、/live/12345），
  // 其次用页面自带的初始化数据。
  function pickRoom() {
    var m = location.pathname.match(/\/(?:blanc\/)?(\d+)/);
    if (m) return m[1];
    try {
      var st = window.__NEPTUNE_IS_MY_WAIFU__;
      if (st && st.roomInitRes && st.roomInitRes.data && st.roomInitRes.data.room_id) {
        return String(st.roomInitRes.data.room_id);
      }
    } catch (e) {}
    return '';
  }

  function run() {
    var out = {
      ok: false, reason: '', urls: [], title: document.title || '',
      format: '', qn: 0
    };

    var shortId = pickRoom();
    if (!shortId) {
      out.reason = '当前页面不是 B 站直播间（地址里没有房间号）';
      return done(out);
    }

    return jf('https://api.live.bilibili.com/room/v1/Room/room_init?id=' + shortId)
      .then(function (r) {
        var rid = (r && r.data && r.data.room_id) ? r.data.room_id : shortId;
        // 0 = 未开播，1 = 直播中，2 = 轮播。未开播时接口不会给流地址，
        // 先记下来，失败提示里能说清原因，而不是笼统的"没有可用地址"。
        out.liveStatus = (r && r.data && typeof r.data.live_status === 'number')
          ? r.data.live_status : -1;

        var api = 'https://api.live.bilibili.com/xlive/web-room/v2/index/getRoomPlayInfo'
          + '?room_id=' + rid
          + '&protocol=0,1&format=0,1,2&codec=0,1&qn=10000&platform=web&ptype=8';

        return jf(api).then(function (p) {
          if (!p || p.code !== 0) {
            out.reason = '取直播地址失败：'
              + (p ? (p.code + ' ' + (p.message || '')) : '接口无响应');
            return done(out);
          }

          var data = p.data || {};
          var playurl = ((data.playurl_info || {}).playurl) || {};
          var streams = playurl.stream || [];

          // 把所有 cdN 候选摊平：http_stream/flv 优先（延迟最低、最稳），
          // 同协议里按 current_qn 从高到低。
          var ranked = [];
          for (var si = 0; si < streams.length; si++) {
            var s = streams[si] || {};
            var fmts = s.format || [];
            for (var fi = 0; fi < fmts.length; fi++) {
              var f = fmts[fi] || {};
              var codecs = f.codec || [];
              for (var ci = 0; ci < codecs.length; ci++) {
                var c = codecs[ci] || {};
                var infos = c.url_info || [];
                for (var ii = 0; ii < infos.length; ii++) {
                  var info = infos[ii] || {};
                  var full = (info.host || '') + (c.base_url || '') + (info.extra || '');
                  if (!full) continue;
                  var score = (s.protocol_name === 'http_stream' ? 100000 : 0)
                            + (c.current_qn || 0);
                  ranked.push({
                    url: full, score: score,
                    format: f.format_name || s.protocol_name || '',
                    qn: c.current_qn || 0
                  });
                }
              }
            }
          }

          ranked.sort(function (a, b) { return b.score - a.score; });

          var seen = {};
          for (var k = 0; k < ranked.length && out.urls.length < 4; k++) {
            var item = ranked[k];
            if (seen[item.url]) continue;
            seen[item.url] = 1;
            out.urls.push(item.url);
            if (!out.format) {
              out.format = item.format;
              out.qn = item.qn;
            }
          }

          out.ok = out.urls.length > 0;
          if (!out.ok) {
            if (out.liveStatus === 0) {
              out.reason = '这个直播间当前没有开播（live_status=0），没有直播流可拉';
            } else if (out.liveStatus === 2) {
              out.reason = '这个直播间正在轮播（live_status=2），接口没给直播流地址';
            } else {
              out.reason = '接口没返回可用地址（可能是付费 / 地区限制直播间）';
            }
          }
          return done(out);
        });
      });
  }

  // run() 里有若干提前 return 的是字符串（done(out)），直接 .catch 会报
  // "run(...).catch is not a function"，所以统一包一层 Promise。
  return Promise.resolve().then(run).catch(function (e) {
    return done({ ok: false, reason: '脚本异常：' + (e && e.message ? e.message : String(e)) });
  });
})())JS";
}

bool BilibiliLive::isLivePage(const QString& url)
{
    const QUrl parsed(url);
    const QString host = parsed.host().toLower();

    if (host == QStringLiteral("live.bilibili.com"))
    {
        return true;
    }

    if (host.endsWith(QStringLiteral("bilibili.com")))
    {
        return parsed.path().startsWith(QStringLiteral("/live/"))
            || parsed.path().startsWith(QStringLiteral("/blanc/"));
    }

    return false;
}

QString BilibiliLive::buildStartScript()
{
    return QStringLiteral(R"JS(
(() => {
    window.__mhLiveState = 'running';
    window.__mhLiveResult = null;
    try {
        Promise.resolve(
)JS") + QString::fromUtf8(kResolveScript) + QStringLiteral(R"JS(
        ).then(
            r => { window.__mhLiveResult = r; window.__mhLiveState = 'done'; },
            e => { window.__mhLiveResult = { ok: false, reason: '脚本异常：' + String(e) };
                   window.__mhLiveState = 'done'; }
        );
        return 'started';
    } catch (e) {
        window.__mhLiveResult = { ok: false, reason: '脚本异常：' + String(e) };
        window.__mhLiveState = 'done';
        return 'threw';
    }
})()
)JS");
}

QString BilibiliLive::buildPollScript()
{
    return QStringLiteral(R"JS(
(() => {
    const state = window.__mhLiveState || 'none';
    let payload = '';
    if (state === 'done') {
        if (typeof window.__mhLiveResult === 'string') payload = window.__mhLiveResult;
        else {
            try { payload = JSON.stringify(window.__mhLiveResult); } catch (e) { payload = ''; }
        }
    }
    return JSON.stringify({ state: state, payload: payload });
})()
)JS");
}

BilibiliLive::Stream BilibiliLive::parseResult(bool scriptOk, const QString& raw)
{
    Stream stream;

    if (!scriptOk)
    {
        stream.reason = QStringLiteral("页面脚本执行失败（直播页可能还没加载完）。");
        return stream;
    }

    // 和 BilibiliPlayurl::parseResult 一样逐层剥：字符串 → 对象 → payload。
    QString text = raw;
    QJsonObject obj;

    for (int depth = 0; depth < 5; ++depth)
    {
        QJsonObject candidate = QJsonDocument::fromJson(text.toUtf8()).object();

        if (candidate.isEmpty())
        {
            QString inner = text.trimmed();
            if (inner.startsWith(QLatin1Char('"')) && inner.endsWith(QLatin1Char('"')))
            {
                inner = inner.mid(1, inner.size() - 2);
                inner.replace(QStringLiteral("\\\""), QStringLiteral("\""));
                inner.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
                inner.replace(QStringLiteral("\\/"), QStringLiteral("/"));
                candidate = QJsonDocument::fromJson(inner.toUtf8()).object();
            }
            if (candidate.isEmpty())
            {
                break;
            }
        }

        if (candidate.contains(QStringLiteral("payload")))
        {
            text = candidate.value(QStringLiteral("payload")).toString();
            if (text.isEmpty())
            {
                break;
            }
            continue;
        }

        obj = candidate;
        break;
    }

    if (obj.isEmpty())
    {
        stream.reason = QStringLiteral("解析结果为空：%1").arg(raw.left(200));
        return stream;
    }

    stream.ok = obj.value(QStringLiteral("ok")).toBool();
    stream.reason = obj.value(QStringLiteral("reason")).toString();
    stream.title = obj.value(QStringLiteral("title")).toString();
    stream.format = obj.value(QStringLiteral("format")).toString();
    stream.qn = obj.value(QStringLiteral("qn")).toInt();
    stream.liveStatus = obj.value(QStringLiteral("liveStatus")).toInt(-1);

    for (const QJsonValue& value : obj.value(QStringLiteral("urls")).toArray())
    {
        const QString url = value.toString();
        if (!url.isEmpty() && !stream.urls.contains(url))
        {
            stream.urls << url;
        }
    }

    if (stream.ok && stream.urls.isEmpty())
    {
        stream.ok = false;
        stream.reason = QStringLiteral("接口返回成功但没有可用地址。");
    }

    return stream;
}

QString BilibiliLive::qualityName(int qn)
{
    switch (qn)
    {
    case 10000: return QStringLiteral("原画");
    case 400:   return QStringLiteral("蓝光");
    case 250:   return QStringLiteral("超清");
    case 150:   return QStringLiteral("高清");
    case 80:    return QStringLiteral("流畅");
    default:    break;
    }
    return QString();
}
