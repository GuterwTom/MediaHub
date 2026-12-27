
#pragma once

#include <QRect>
#include <QRectF>
#include <QtGlobal>

// ============================================================
// ViewportMap：网页 CSS 像素 → Qt 逻辑像素
// ============================================================
//
// 网页里量出来的 rect 是 CSS 像素（相对视口），Qt 控件拿到的是逻辑像素。
// 两者在 125% 缩放下差 1 倍，页面里还有自己的缩放（浏览器 zoom），
// 所以不能直接拿 CSS 数值当窗口坐标用，必须按视口尺寸等比换算。
//
// 这段逻辑原来写死在 MainWindow::toggleLiveEnhance 的异步回调里，
// 抽出来是为了能被测试直接覆盖（算错一格，增强层就会盖歪）。
namespace ViewportMap
{
    // 视口尺寸无效时返回 1.0（等比例，相当于不缩放）。
    inline double scaleFor(double viewportSize, double widgetSize)
    {
        if (viewportSize < 1.0 || widgetSize < 1.0)
        {
            return 1.0;
        }
        return widgetSize / viewportSize;
    }

    // 把 CSS 视口里的矩形换算到控件坐标，**不裁剪**。
    // 页面滚动时视频会跑出视口，裁剪后的矩形会变成一条窄边（800x90 这种），
    // 拿它当增强目标会得到一张被压扁的画面。所以先要原始矩形，
    // 再由调用方判断"是否整块都在视口里"，不在就干脆不盖。
    inline QRect cssRectToWidgetRaw(double x, double y, double w, double h,
                                    double viewportW, double viewportH,
                                    const QRect& widgetRect)
    {
        const double sx = scaleFor(viewportW, widgetRect.width());
        const double sy = scaleFor(viewportH, widgetRect.height());
        return QRect(qRound(x * sx), qRound(y * sy), qRound(w * sx), qRound(h * sy));
    }

    // 把 CSS 视口里的矩形换算到控件坐标，并裁到控件范围里。
    inline QRect cssRectToWidget(double x, double y, double w, double h,
                                 double viewportW, double viewportH,
                                 const QRect& widgetRect)
    {
        return cssRectToWidgetRaw(x, y, w, h, viewportW, viewportH, widgetRect)
            .intersected(widgetRect);
    }

    // 整块都落在控件里（允许 2px 的取整误差）才算"完整可见"。
    inline bool fitsInside(const QRect& r, const QRect& widgetRect)
    {
        const QRect slack = widgetRect.adjusted(-2, -2, 2, 2);
        return r.isValid() && slack.contains(r);
    }

    // 可用性判断：太小的框（量错了 / 视频还没布局）不算数。
    // 64 是经验值：再小的框盖上去也看不出来，而且多半是错误目标。
    inline bool isUsable(const QRect& r)
    {
        return r.width() >= 64 && r.height() >= 64;
    }
}
