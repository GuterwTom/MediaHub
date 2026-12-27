
#include "Browser/BilibiliPlayurl.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QUrl>

namespace
{
    const char* kResolveScript = R"JS((function () {
  // ---- MD5（WBI 签名要用；只用 ASCII 输入） ----
  function md5(str) {
    var bytes = [];
    for (var i = 0; i < str.length; i++) bytes.push(str.charCodeAt(i) & 0xff);
    var bitLenLo = (bytes.length * 8) >>> 0;
    var bitLenHi = Math.floor(bytes.length * 8 / 4294967296) >>> 0;
    bytes.push(0x80);
    while (bytes.length % 64 !== 56) bytes.push(0);
    for (var i2 = 0; i2 < 4; i2++) bytes.push((bitLenLo >>> (8 * i2)) & 0xff);
    for (var i3 = 0; i3 < 4; i3++) bytes.push((bitLenHi >>> (8 * i3)) & 0xff);

    var K = [];
    for (var k = 0; k < 64; k++) K[k] = Math.floor(Math.abs(Math.sin(k + 1)) * 4294967296) >>> 0;
    var S = [7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
             5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
             4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
             6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21];

    var a0 = 0x67452301, b0 = 0xefcdab89, c0 = 0x98badcfe, d0 = 0x10325476;

    for (var off = 0; off < bytes.length; off += 64) {
      var M = [];
      for (var j = 0; j < 16; j++) {
        M[j] = (bytes[off + j * 4] | (bytes[off + j * 4 + 1] << 8) |
                (bytes[off + j * 4 + 2] << 16) | (bytes[off + j * 4 + 3] << 24)) >>> 0;
      }
      var A = a0, B = b0, C = c0, D = d0;
      for (var i4 = 0; i4 < 64; i4++) {
        var F, g;
        if (i4 < 16)      { F = (B & C) | (~B & D);        g = i4; }
        else if (i4 < 32) { F = (D & B) | (~D & C);        g = (5 * i4 + 1) % 16; }
        else if (i4 < 48) { F = B ^ C ^ D;                 g = (3 * i4 + 5) % 16; }
        else              { F = C ^ (B | (~D >>> 0));      g = (7 * i4) % 16; }
        F = (F + A + K[i4] + M[g]) >>> 0;
        A = D; D = C; C = B;
        B = (B + (((F << S[i4]) | (F >>> (32 - S[i4]))) >>> 0)) >>> 0;
      }
      a0 = (a0 + A) >>> 0; b0 = (b0 + B) >>> 0;
      c0 = (c0 + C) >>> 0; d0 = (d0 + D) >>> 0;
    }

    function hex(n) {
      var s = '';
      for (var i5 = 0; i5 < 4; i5++) s += ((n >>> (8 * i5)) & 0xff).toString(16).padStart(2, '0');
      return s;
    }
    return hex(a0) + hex(b0) + hex(c0) + hex(d0);
  }

  function done(o) { return JSON.stringify(o); }

  function jsonFetch(url) {
    return fetch(url, { credentials: 'include', headers: { 'Accept': 'application/json' } })
      .then(function (r) { return r.json(); });
  }

  function pick(obj) {
    if (!obj) return '';
    if (obj.baseUrl) return obj.baseUrl;
    if (obj.base_url) return obj.base_url;
    if (obj.backupUrl && obj.backupUrl.length) return obj.backupUrl[0];
    if (obj.backup_url && obj.backup_url.length) return obj.backup_url[0];
    return '';
  }

  function run() {
    var out = {
      ok: false, reason: '', video: '', audio: '', title: document.title || '',
      quality: '', qualityName: '', width: 0, height: 0, fps: 0
    };

    // 支持两类页面：
    //   /video/BVxxx       普通投稿
    //   /bangumi/play/xxx  番剧/影视（PGC，接口和返回结构都不一样）
    var mm = location.pathname.match(/\/video\/(BV[0-9A-Za-z]+)/);
    var bvid = mm ? mm[1] : '';
    var epId = 0;
    var isPgc = /^\/bangumi\/play\//.test(location.pathname);

    if (!bvid && !isPgc) {
      out.reason = '当前页面不是 B 站视频页（/video/BV… 或 /bangumi/play/…）';
      return done(out);
    }

    if (isPgc) {
      // 番剧页把当前集信息放在 __INITIAL_STATE__ 里；ss 页取第一集。
      try {
        var stp = window.__INITIAL_STATE__ || {};
        var epi = stp.epInfo || {};
        epId = epi.ep_id || 0;
        var qs = new URLSearchParams(location.search);
        if (!epId && qs.get('ep_id')) epId = parseInt(qs.get('ep_id'), 10) || 0;
        if (!epId && stp.epList && stp.epList.length) {
          var e0 = stp.epList[0] || {};
          epId = e0.ep_id || e0.id || 0;
        }
        if (epi.title || epi.long_title) out.title = epi.title || epi.long_title;
      } catch (e) {}

      if (!epId) {
        out.reason = '番剧页拿不到 ep_id（可能需要先登录，或页面结构变了）';
        return done(out);
      }
    }

    // cid：优先按地址里的 p 取多 P 对应的分集
    var cid = 0;
    try {
      var st = window.__INITIAL_STATE__;
      if (st) {
        var vd = st.videoData || {};
        var pages = vd.pages;
        var pIndex = parseInt((new URLSearchParams(location.search)).get('p') || st.p || '1', 10) || 1;
        if (pages && pages[pIndex - 1] && pages[pIndex - 1].cid) cid = pages[pIndex - 1].cid;
        else if (vd.cid) cid = vd.cid;
        else if (st.epInfo && st.epInfo.cid) cid = st.epInfo.cid;
        else if (st.cid) cid = st.cid;
      }
    } catch (e) {}

    var step = cid
      ? Promise.resolve()
      : (isPgc
          ? Promise.resolve()   // 番剧没有 cid 也能用 ep_id 取流
          : jsonFetch('https://api.bilibili.com/x/web-interface/view?bvid=' + bvid).then(function (v) {
              if (v && v.code === 0 && v.data) cid = v.data.cid;
            }));

    return step.then(function () {
      if (!cid && !isPgc) { out.reason = '拿不到这个视频的 cid（页面结构可能变了）'; return done(out); }

      // WBI：nav 接口给出 img_key / sub_key，再按固定置换表混出 32 位 key
      return jsonFetch('https://api.bilibili.com/x/web-interface/nav').then(function (nav) {
        var mixin = '';
        try {
          var img = (((nav.data || {}).wbi_img || {}).img_url || '').split('/').pop().split('.')[0];
          var sub = (((nav.data || {}).wbi_img || {}).sub_url || '').split('/').pop().split('.')[0];
          if (img && sub) {
            var tab = [46,47,18,2,53,8,23,32,15,50,10,31,58,3,45,35,27,43,5,49,33,9,42,19,
                       29,28,14,39,12,38,41,13,37,48,7,16,24,55,40,61,26,17,0,1,60,51,30,4,
                       22,25,54,21,56,59,6,63,57,62,11,36,20,34,44,52];
            var raw = img + sub;
            mixin = tab.map(function (idx) { return raw.charAt(idx); }).join('').slice(0, 32);
          }
        } catch (e) {}

        var params = isPgc
          ? { ep_id: String(epId), cid: String(cid || 0), qn: '127', fnval: '4048',
              fnver: '0', fourk: '1', platform: 'pc',
              wts: String(Math.round(Date.now() / 1000)) }
          : { bvid: bvid, cid: String(cid), qn: '127', fnval: '4048',
              fnver: '0', fourk: '1', platform: 'pc',
              wts: String(Math.round(Date.now() / 1000)) };
        var keys = Object.keys(params).sort();
        var query = keys.map(function (k) {
          var v = String(params[k]).replace(/[!'()*]/g, '');
          return encodeURIComponent(k) + '=' + encodeURIComponent(v);
        }).join('&');

        var url = (isPgc ? 'https://api.bilibili.com/pgc/player/web/wbi/playurl?'
                         : 'https://api.bilibili.com/x/player/wbi/playurl?') + query;
        if (mixin) url += '&w_rid=' + md5(query + mixin);

        return jsonFetch(url).then(function (r) {
          if (!r || r.code !== 0) {
            out.reason = '取播放地址失败：' + (r ? (r.code + ' ' + (r.message || '')) : '接口无响应');
            if (r && (r.code === -101 || r.code === -400)) out.reason += '（可能需要登录或已过期）';
            return done(out);
          }

          // 番剧的返回在 result 里，普通投稿在 data 里。
          var d = (isPgc ? (r.result || {}) : (r.data || {}));
          var dash = d.dash;
          if (!dash || !dash.video || !dash.video.length) {
            out.reason = isPgc
              ? '这个番剧没有 DASH 流（可能要大会员 / 地区限制 / 接口被限）'
              : '这个视频没有 DASH 流（番剧/付费内容或接口被限）';
            return done(out);
          }

          // ---- 选源：先锁最高画质档，再在同档里挑码率最高的那条 ----
          // 同一个清晰度（id 一样）B 站会给多条流：不同编码（AVC / HEVC / AV1）、
          // 不同码率。以前只按"分辨率→帧率→id"排，经常拿到同档里码率最低的
          // AVC 版本，画面上就是"1080P 但是糊"。这里按码率优先，
          // 码率相同再按编码效率（AV1 > HEVC > AVC）挑。
          function codecOf(t) {
            t = String(t || '').toLowerCase();
            if (t.indexOf('av01') === 0) return 'AV1';
            if (t.indexOf('hev') === 0 || t.indexOf('hvc') === 0) return 'HEVC';
            if (t.indexOf('avc') === 0) return 'AVC';
            return t;
          }
          function codecRank(c) {
            return c === 'AV1' ? 3 : (c === 'HEVC' ? 2 : (c === 'AVC' ? 1 : 0));
          }
          function bwOf(x) { return x.bandwidth || 0; }

          var all = dash.video.slice();
          var maxId = 0;
          for (var i0 = 0; i0 < all.length; i0++) {
            if ((all[i0].id || 0) > maxId) maxId = all[i0].id || 0;
          }
          var tier = all.filter(function (x) { return (x.id || 0) === maxId; });
          tier.sort(function (a, b) {
            return (bwOf(b) - bwOf(a)) ||
                   (codecRank(codecOf(b.codecs)) - codecRank(codecOf(a.codecs))) ||
                   ((b.frameRate || 0) - (a.frameRate || 0));
          });
          var v = tier[0] || all[0];

          out.video = pick(v);
          out.width = v.width || 0;
          out.height = v.height || 0;
          out.fps = parseFloat(v.frameRate) || 0;
          out.quality = v.id;
          out.bandwidth = bwOf(v);
          out.codec = codecOf(v.codecs);

          // 换源候选：主地址 + 备用 CDN；都用完了再退到"同档其它编码"、
          // 最后才退到更低画质档。这样某个节点被拒或某个编码解不出来时，
          // 播放器能自己换一条，不用用户重开。
          out.videoList = [];
          function pushUrl(u) {
            if (!u) return;
            if (out.videoList.indexOf(u) < 0) out.videoList.push(u);
          }
          function urlsOf(obj) {
            var cands = [];
            if (obj.baseUrl) cands.push(obj.baseUrl);
            if (obj.base_url) cands.push(obj.base_url);
            var bk = obj.backupUrl || obj.backup_url || [];
            if (typeof bk === 'string') bk = [bk];
            for (var bi = 0; bi < bk.length; bi++) cands.push(bk[bi]);
            return cands;
          }
          var primary = urlsOf(v);
          for (var pi = 0; pi < primary.length && out.videoList.length < 4; pi++) pushUrl(primary[pi]);
          var others = tier.slice(1).concat(all.filter(function (x) { return (x.id || 0) < maxId; }));
          others.sort(function (a, b) { return bwOf(b) - bwOf(a); });
          for (var oi = 0; oi < others.length && out.videoList.length < 6; oi++) {
            var ou = urlsOf(others[oi]);
            if (ou.length) pushUrl(ou[0]);
          }

          try {
            var aq = d.accept_quality || [];
            var ad = d.accept_description || [];
            var qi = aq.indexOf(v.id);
            if (qi >= 0 && ad[qi]) out.qualityName = ad[qi];
            out.qualityNames = [];
            for (var n = 0; n < aq.length && n < ad.length; n++) {
              if (ad[n]) out.qualityNames.push(ad[n]);
            }
          } catch (e) {}

          var audios = [];
          if (dash.audio) audios = audios.concat(dash.audio);
          if (dash.dolby && dash.dolby.audio) {
            audios = audios.concat(Array.isArray(dash.dolby.audio) ? dash.dolby.audio : [dash.dolby.audio]);
          }
          if (dash.flac && dash.flac.audio) audios.push(dash.flac.audio);
          audios.sort(function (a, b) { return (b.bandwidth || 0) - (a.bandwidth || 0); });
          if (audios.length) out.audio = pick(audios[0]);

          // 音轨候选池：同一个音频流通常有 baseUrl + 若干个 backup_url，
          // 它们指向不同 CDN 节点。主地址被节点拒（TLS 断流）时，
          // 播放器会自动挑下一个继续试，不用用户手动重开。
          out.audioList = [];
          for (var ai = 0; ai < audios.length; ai++) {
            var a = audios[ai] || {};
            var cands = [];
            if (a.baseUrl) cands.push(a.baseUrl);
            if (a.base_url) cands.push(a.base_url);
            var backups = a.backupUrl || a.backup_url || [];
            if (typeof backups === 'string') backups = [backups];
            for (var bi = 0; bi < backups.length; bi++) cands.push(backups[bi]);
            for (var ci = 0; ci < cands.length && out.audioList.length < 6; ci++) {
              var u = cands[ci];
              if (u && out.audioList.indexOf(u) < 0) out.audioList.push(u);
            }
          }

          out.ok = !!out.video;
          if (!out.ok) out.reason = '解析出来是空地址';
          return done(out);
        });
      });
    });
  }

  return run().catch(function (e) {
    return done({ ok: false, reason: '脚本异常：' + (e && e.message ? e.message : String(e)) });
  });
})())JS";
}

bool BilibiliPlayurl::isVideoPage(const QString& url)
{
    const QUrl parsed(url);
    const QString host = parsed.host().toLower();
    if (!host.endsWith(QStringLiteral("bilibili.com")))
    {
        return false;
    }

    const QString path = parsed.path();
    return path.startsWith(QStringLiteral("/video/"))
        || path.startsWith(QStringLiteral("/bangumi/play/"));   // 番剧/影视（PGC）
}

QString BilibiliPlayurl::buildResolveScript()
{
    return QString::fromLatin1(kResolveScript);
}

QString BilibiliPlayurl::buildStartScript()
{
    return QStringLiteral(R"JS(
(() => {
    window.__mhBiliState = 'running';
    window.__mhBiliResult = null;
    try {
        Promise.resolve(
)JS") + buildResolveScript() + QStringLiteral(R"JS(
        ).then(
            r => { window.__mhBiliResult = r; window.__mhBiliState = 'done'; },
            e => { window.__mhBiliResult = { ok: false, reason: '脚本异常：' + String(e) };
                   window.__mhBiliState = 'done'; }
        );
        return 'started';
    } catch (e) {
        window.__mhBiliResult = { ok: false, reason: '脚本异常：' + String(e) };
        window.__mhBiliState = 'done';
        return 'threw';
    }
})()
)JS");
}

QString BilibiliPlayurl::buildPollScript()
{
    return QStringLiteral(R"JS(
(() => {
    const state = window.__mhBiliState || 'none';
    let payload = '';
    if (state === 'done') {
        try { payload = JSON.stringify(window.__mhBiliResult); } catch (e) { payload = ''; }
        // result 本身是 JSON 字符串（脚本里 done() 的返回值），这里再包一层。
        if (typeof window.__mhBiliResult === 'string') {
            payload = window.__mhBiliResult;
        }
    }
    return JSON.stringify({ state: state, payload: payload });
})()
)JS");
}

BilibiliPlayurl::Media BilibiliPlayurl::parseResult(bool scriptOk, const QString& raw)
{
    Media media;

    if (!scriptOk)
    {
        media.reason = QStringLiteral("页面脚本执行失败（页面可能还没加载完）。");
        return media;
    }

    // 入参是 buildPollScript 的返回值：{"state":"done","payload":"<结果 JSON>"}。
    // ExecuteScript 会再包一层字符串序列化，而且 payload 本身可能又是字符串，
    // 所以这里逐层剥：字符串 → 对象 → 有 payload 就继续剥 → 直到拿到真正的结果对象。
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
        media.reason = QStringLiteral("解析结果为空：%1").arg(raw.left(200));
        return media;
    }

    media.ok = obj.value(QStringLiteral("ok")).toBool();
    media.reason = obj.value(QStringLiteral("reason")).toString();
    media.videoUrl = obj.value(QStringLiteral("video")).toString();
    media.audioUrl = obj.value(QStringLiteral("audio")).toString();

    for (const QJsonValue& value : obj.value(QStringLiteral("audioList")).toArray())
    {
        const QString url = value.toString();
        if (!url.isEmpty() && !media.audioUrls.contains(url))
        {
            media.audioUrls << url;
        }
    }
    if (media.audioUrls.isEmpty() && !media.audioUrl.isEmpty())
    {
        media.audioUrls << media.audioUrl;
    }
    media.title = obj.value(QStringLiteral("title")).toString();
    media.qualityName = obj.value(QStringLiteral("qualityName")).toString();
    media.width = obj.value(QStringLiteral("width")).toInt();
    media.height = obj.value(QStringLiteral("height")).toInt();
    media.fps = obj.value(QStringLiteral("fps")).toDouble();

    media.codec = obj.value(QStringLiteral("codec")).toString();
    media.bandwidth = obj.value(QStringLiteral("bandwidth")).toInt();
    media.qualityId = obj.value(QStringLiteral("quality")).toInt();

    for (const QJsonValue& value : obj.value(QStringLiteral("videoList")).toArray())
    {
        const QString url = value.toString();
        if (!url.isEmpty() && !media.videoUrls.contains(url))
        {
            media.videoUrls << url;
        }
    }
    if (media.videoUrls.isEmpty() && !media.videoUrl.isEmpty())
    {
        media.videoUrls << media.videoUrl;
    }
    for (const QJsonValue& value : obj.value(QStringLiteral("qualityNames")).toArray())
    {
        const QString name = value.toString();
        if (!name.isEmpty())
        {
            media.qualityNames << name;
        }
    }

    if (media.ok && media.videoUrl.isEmpty())
    {
        media.ok = false;
        media.reason = QStringLiteral("接口返回成功但视频地址为空。");
    }

    return media;
}
