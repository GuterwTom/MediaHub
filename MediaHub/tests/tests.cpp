
// ============================================================
// MediaHub 自检测试（不依赖 Qt Test，直接编成控制台程序）
// ============================================================
//
// 覆盖三类"改坏了不容易发现"的纯逻辑：
//   1. 快捷键：默认键、改键、冲突检测、按键匹配；
//   2. 断点续播：什么该记、什么该忽略；
//   3. 网页 CSS → Qt 逻辑像素的换算（算错增强层就盖歪）。
//
// 运行：out\build\ninja-rel\tests\MediaHubTests.exe
// 退出码 0 = 全过。
//
// 测试会把设置写到临时目录（MEDIAHUB_SETTINGS_DIR），
// 不会动开发机注册表里的真实设置。

#include "../Realtime/ViewportMap.h"
#include "../Storage/ResumeStore.h"
#include "../Storage/ShortcutRegistry.h"

#include <QCoreApplication>
#include <QDir>
#include <QKeyEvent>
#include <QSet>
#include <QTemporaryDir>

#include <cstdio>

namespace
{
    int g_failures = 0;
    int g_checks = 0;

    void check(bool ok, const char* what)
    {
        ++g_checks;
        if (!ok)
        {
            ++g_failures;
            std::printf("  FAIL  %s\n", what);
        }
    }

    void section(const char* name)
    {
        std::printf("%s\n", name);
    }

    bool near(double a, double b, double eps = 0.01)
    {
        return qAbs(a - b) <= eps;
    }

    QKeyEvent press(Qt::Key key, Qt::KeyboardModifiers mods = Qt::NoModifier)
    {
        return QKeyEvent(QEvent::KeyPress, key, mods);
    }

    void testShortcuts()
    {
        section("[快捷键]");

        const QVector<Shortcuts::Item>& items = Shortcuts::items();
        check(items.size() >= 20, "动作数量 >= 20");

        QSet<QString> ids;
        for (const auto& item : items)
        {
            ids.insert(item.id);
            check(!item.id.isEmpty() && !item.label.isEmpty(), "id/label 非空");
        }
        check(ids.size() == items.size(), "id 不重复");

        // 默认键：Ctrl+T 新建标签、F11 全屏。
        QKeyEvent ctrlT = press(Qt::Key_T, Qt::ControlModifier);
        check(Shortcuts::matches(QStringLiteral("browser.newTab"), &ctrlT),
              "Ctrl+T 命中新建标签");
        QKeyEvent ctrlShiftT = press(Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        check(!Shortcuts::matches(QStringLiteral("browser.newTab"), &ctrlShiftT),
              "Ctrl+Shift+T 不命中新建标签");

        QKeyEvent f11 = press(Qt::Key_F11);
        check(Shortcuts::matches(QStringLiteral("browser.fullscreen"), &f11),
              "F11 命中全屏");

        QKeyEvent space = press(Qt::Key_Space);
        check(Shortcuts::matches(QStringLiteral("player.playPause"), &space),
              "空格命中播放/暂停");
        QKeyEvent shiftLeft = press(Qt::Key_Left, Qt::ShiftModifier);
        check(Shortcuts::matches(QStringLiteral("player.seekBackBig"), &shiftLeft),
              "Shift+← 命中后退 30 秒");
        check(!Shortcuts::matches(QStringLiteral("player.seekBack"), &shiftLeft),
              "Shift+← 不命中后退 5 秒");

        // 改键：F9 → 全屏。
        const QKeySequence f9(QStringLiteral("F9"));
        Shortcuts::setKey(QStringLiteral("browser.fullscreen"), f9);
        check(Shortcuts::isCustomized(QStringLiteral("browser.fullscreen")), "标记为已自定义");
        QKeyEvent keyF9 = press(Qt::Key_F9);
        check(Shortcuts::matches(QStringLiteral("browser.fullscreen"), &keyF9),
              "改键后 F9 命中全屏");
        check(!Shortcuts::matches(QStringLiteral("browser.fullscreen"), &f11),
              "改键后 F11 不再命中");

        check(Shortcuts::conflictWith(QStringLiteral("browser.newTab"), f9)
                  == QStringLiteral("网页 / 窗口全屏"),
              "冲突检测报出占用者");
        check(Shortcuts::conflictWith(QStringLiteral("browser.newTab"),
                                      QKeySequence(QStringLiteral("Ctrl+Alt+9"))).isEmpty(),
              "空闲键不报冲突");

        // 跨组重键不算冲突（浏览器和播放器窗口不同时出现）。
        check(Shortcuts::conflictWith(QStringLiteral("browser.newTab"),
                                      QKeySequence(QStringLiteral("Space"))).isEmpty(),
              "跨组重键不报冲突");

        // 空序列 = 禁用。
        Shortcuts::setKey(QStringLiteral("browser.newTab"), QKeySequence());
        check(!Shortcuts::matches(QStringLiteral("browser.newTab"), &ctrlT),
              "清空后不再命中");

        Shortcuts::resetAll();
        check(!Shortcuts::isCustomized(QStringLiteral("browser.fullscreen")), "resetAll 清掉自定义");
        check(Shortcuts::matches(QStringLiteral("browser.fullscreen"), &f11), "resetAll 恢复 F11");
        check(Shortcuts::matches(QStringLiteral("browser.newTab"), &ctrlT), "resetAll 恢复 Ctrl+T");
    }

    void testResume()
    {
        section("[断点续播]");

        ResumeStore& store = ResumeStore::instance();
        store.clearAll();

        check(ResumeStore::enabled(), "默认开启续播");

        const QString url = QStringLiteral("https://example.com/video/1");

        store.save(url, 300.0, 1800.0, QStringLiteral("测试片源"));
        check(near(store.positionFor(url, 1800.0), 300.0), "正常记录能读回");

        // 开头 15 秒内不记。
        store.save(url, 5.0, 1800.0, QString());
        check(near(store.positionFor(url, 1800.0), 0.0), "开头 5 秒不记");

        // 短视频不记。
        const QString shortUrl = QStringLiteral("https://example.com/short");
        store.save(shortUrl, 40.0, 60.0, QString());
        check(near(store.positionFor(shortUrl, 60.0), 0.0), "短于 2 分钟不记");

        // 距结尾 20 秒内不记。
        store.save(url, 1795.0, 1800.0, QString());
        check(near(store.positionFor(url, 1800.0), 0.0), "接近结尾不记");

        // 关掉开关就全部忽略。
        store.save(url, 300.0, 1800.0, QString());
        ResumeStore::setEnabled(false);
        check(near(store.positionFor(url, 1800.0), 0.0), "关闭开关后不续播");
        ResumeStore::setEnabled(true);
        check(near(store.positionFor(url, 1800.0), 300.0), "重新开启后记录还在");

        check(!store.hintFor(url, 1800.0).isEmpty(), "有续播提示文案");

        store.clearAll();
        check(near(store.positionFor(url, 1800.0), 0.0), "clearAll 清空记录");
    }

    void testViewportMap()
    {
        section("[坐标换算]");

        const QRect widget(0, 0, 1000, 500);

        // 视口 2000x1000（125% 缩放的典型情况）→ 换算后减半。
        const QRect r = ViewportMap::cssRectToWidget(200.0, 100.0, 1000.0, 500.0,
                                                     2000.0, 1000.0, widget);
        check(r == QRect(100, 50, 500, 250), "CSS 矩形按视口等比换算");

        // 超出控件范围要裁掉。
        const QRect clipped = ViewportMap::cssRectToWidget(-100.0, -100.0, 4000.0, 2000.0,
                                                           2000.0, 1000.0, widget);
        check(clipped == widget, "超出部分裁到控件范围");

        // 视口尺寸无效时按 1:1。
        check(near(ViewportMap::scaleFor(0.0, 1000.0), 1.0), "视口为 0 时按 1:1");

        check(!ViewportMap::isUsable(QRect(0, 0, 63, 63)), "63px 不算可用");
        check(ViewportMap::isUsable(QRect(0, 0, 64, 64)), "64px 算可用");

        // 页面滚动后视频跑到视口外：原始矩形保留完整尺寸，不裁成窄条。
        const QRect raw = ViewportMap::cssRectToWidgetRaw(200.0, -600.0, 1000.0, 500.0,
                                                          2000.0, 1000.0, widget);
        check(raw == QRect(100, -300, 500, 250), "滚出视口时保留原始尺寸");
        check(!ViewportMap::fitsInside(raw, widget), "滚出视口的矩形不算完整可见");

        // 只剩半截露在视口里，也算"没完整可见"，不该当增强目标。
        const QRect half = ViewportMap::cssRectToWidgetRaw(200.0, 800.0, 1000.0, 500.0,
                                                           2000.0, 1000.0, widget);
        check(!ViewportMap::fitsInside(half, widget), "半截露出视口不算完整可见");

        check(ViewportMap::fitsInside(QRect(1, 1, 600, 400), widget), "完整在视口里算可见");
        const QRect edge = ViewportMap::cssRectToWidgetRaw(0.0, 0.0, 2000.0, 1000.0,
                                                           2000.0, 1000.0, widget);
        check(ViewportMap::fitsInside(edge, widget), "贴边铺满算可见（容 2px 误差）");
    }
}

int main(int argc, char** argv)
{
    // 把设置写到临时目录，绝不碰真实注册表。
    QTemporaryDir settingsDir;
    if (settingsDir.isValid())
    {
        qputenv("MEDIAHUB_SETTINGS_DIR", settingsDir.path().toUtf8());
    }

    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("MediaHub"));
    QCoreApplication::setApplicationName(QStringLiteral("MediaHubTests"));

    testShortcuts();
    testResume();
    testViewportMap();

    std::printf("\n%d 项检查，%d 项失败\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
