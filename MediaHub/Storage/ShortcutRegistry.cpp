
#include "ShortcutRegistry.h"

#include <QKeyEvent>
#include <QSettings>
#include <QHash>

#include <memory>

namespace Shortcuts
{
    namespace
    {
        // 统一出口：正常走注册表；设了 MEDIAHUB_SETTINGS_DIR 时改用该目录下的
        // ini 文件（测试用，避免把开发机的真实快捷键设置改掉）。
        std::unique_ptr<QSettings> makeSettings()
        {
            const QString dir = qEnvironmentVariable("MEDIAHUB_SETTINGS_DIR");
            if (!dir.isEmpty())
            {
                QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir);
                return std::make_unique<QSettings>(QSettings::IniFormat,
                                                   QSettings::UserScope,
                                                   QStringLiteral("MediaHub"),
                                                   QStringLiteral("MediaHub"));
            }
            return std::make_unique<QSettings>(QSettings::NativeFormat,
                                               QSettings::UserScope,
                                               QStringLiteral("MediaHub"),
                                               QStringLiteral("MediaHub"));
        }

        const QVector<Item>& defaultItems()
        {
            static const QVector<Item> list = {
                // ---- 浏览器 ----
                { QStringLiteral("browser.newTab"),
                  QStringLiteral("浏览器"),
                  QStringLiteral("新建标签页"),
                  QKeySequence(QStringLiteral("Ctrl+T")) },
                { QStringLiteral("browser.closeTab"),
                  QStringLiteral("浏览器"),
                  QStringLiteral("关闭当前标签页"),
                  QKeySequence(QStringLiteral("Ctrl+W")) },
                { QStringLiteral("browser.nextTab"),
                  QStringLiteral("浏览器"),
                  QStringLiteral("下一个标签页"),
                  QKeySequence(QStringLiteral("Ctrl+Tab")) },
                { QStringLiteral("browser.prevTab"),
                  QStringLiteral("浏览器"),
                  QStringLiteral("上一个标签页"),
                  QKeySequence(QStringLiteral("Ctrl+Shift+Tab")) },
                { QStringLiteral("browser.reload"),
                  QStringLiteral("浏览器"),
                  QStringLiteral("刷新页面"),
                  QKeySequence(QStringLiteral("F5")) },
                { QStringLiteral("browser.focusAddress"),
                  QStringLiteral("浏览器"),
                  QStringLiteral("定位到地址栏"),
                  QKeySequence(QStringLiteral("Ctrl+L")) },
                { QStringLiteral("browser.fullscreen"),
                  QStringLiteral("浏览器"),
                  QStringLiteral("网页 / 窗口全屏"),
                  QKeySequence(QStringLiteral("F11")) },
                { QStringLiteral("browser.exitFullscreen"),
                  QStringLiteral("浏览器"),
                  QStringLiteral("退出全屏"),
                  QKeySequence(QStringLiteral("Esc")) },
                { QStringLiteral("browser.highQuality"),
                  QStringLiteral("浏览器"),
                  QStringLiteral("高画质播放（当前视频）"),
                  QKeySequence(QStringLiteral("Ctrl+Shift+H")) },
                { QStringLiteral("browser.liveEnhance"),
                  QStringLiteral("浏览器"),
                  QStringLiteral("画面增强（网页视频）"),
                  QKeySequence(QStringLiteral("Ctrl+Shift+E")) },

                // ---- 播放器 ----
                { QStringLiteral("player.playPause"),
                  QStringLiteral("播放器"),
                  QStringLiteral("播放 / 暂停"),
                  QKeySequence(QStringLiteral("Space")) },
                { QStringLiteral("player.seekBack"),
                  QStringLiteral("播放器"),
                  QStringLiteral("后退 5 秒"),
                  QKeySequence(QStringLiteral("Left")) },
                { QStringLiteral("player.seekForward"),
                  QStringLiteral("播放器"),
                  QStringLiteral("前进 5 秒"),
                  QKeySequence(QStringLiteral("Right")) },
                { QStringLiteral("player.seekBackBig"),
                  QStringLiteral("播放器"),
                  QStringLiteral("后退 30 秒"),
                  QKeySequence(QStringLiteral("Shift+Left")) },
                { QStringLiteral("player.seekForwardBig"),
                  QStringLiteral("播放器"),
                  QStringLiteral("前进 30 秒"),
                  QKeySequence(QStringLiteral("Shift+Right")) },
                { QStringLiteral("player.volumeUp"),
                  QStringLiteral("播放器"),
                  QStringLiteral("音量 +5"),
                  QKeySequence(QStringLiteral("Up")) },
                { QStringLiteral("player.volumeDown"),
                  QStringLiteral("播放器"),
                  QStringLiteral("音量 -5"),
                  QKeySequence(QStringLiteral("Down")) },
                { QStringLiteral("player.mute"),
                  QStringLiteral("播放器"),
                  QStringLiteral("静音 / 恢复"),
                  QKeySequence(QStringLiteral("M")) },
                { QStringLiteral("player.speedDown"),
                  QStringLiteral("播放器"),
                  QStringLiteral("减速一档"),
                  QKeySequence(QStringLiteral("[")) },
                { QStringLiteral("player.speedUp"),
                  QStringLiteral("播放器"),
                  QStringLiteral("加速一档"),
                  QKeySequence(QStringLiteral("]")) },
                { QStringLiteral("player.subtitle"),
                  QStringLiteral("播放器"),
                  QStringLiteral("切换字幕轨"),
                  QKeySequence(QStringLiteral("C")) },
                { QStringLiteral("player.fullscreen"),
                  QStringLiteral("播放器"),
                  QStringLiteral("播放器全屏"),
                  QKeySequence(QStringLiteral("F")) },
                { QStringLiteral("player.exitFullscreen"),
                  QStringLiteral("播放器"),
                  QStringLiteral("退出播放器全屏"),
                  QKeySequence(QStringLiteral("Esc")) },
            };
            return list;
        }

        QHash<QString, QKeySequence>& overrideCache()
        {
            static QHash<QString, QKeySequence> cache;
            static bool loaded = false;

            if (!loaded)
            {
                auto settings = makeSettings();
                settings->beginGroup(QStringLiteral("shortcuts"));
                for (const QString& name : settings->childKeys())
                {
                    cache.insert(name, QKeySequence(settings->value(name).toString()));
                }
                settings->endGroup();
                loaded = true;
            }

            return cache;
        }

        void persist(const QString& id, const QKeySequence& seq)
        {
            auto settings = makeSettings();
            settings->setValue(QStringLiteral("shortcuts/") + id, seq.toString());
        }

        bool sameKey(const QKeySequence& a, const QKeySequence& b)
        {
            if (a.isEmpty() || b.isEmpty())
            {
                return false;
            }
            return a.toString(QKeySequence::PortableText)
                == b.toString(QKeySequence::PortableText);
        }
    }

    const QVector<Item>& items()
    {
        return defaultItems();
    }

    QKeySequence key(const QString& id)
    {
        const QHash<QString, QKeySequence>& cache = overrideCache();
        auto it = cache.constFind(id);
        if (it != cache.constEnd())
        {
            return it.value();
        }

        for (const Item& item : defaultItems())
        {
            if (item.id == id)
            {
                return item.defaultKey;
            }
        }
        return QKeySequence();
    }

    QString keyText(const QString& id)
    {
        const QKeySequence seq = key(id);
        return seq.isEmpty() ? QStringLiteral("（未设置）")
                             : seq.toString(QKeySequence::NativeText);
    }

    bool isCustomized(const QString& id)
    {
        return overrideCache().contains(id);
    }

    void setKey(const QString& id, const QKeySequence& seq)
    {
        overrideCache().insert(id, seq);
        persist(id, seq);
    }

    void resetKey(const QString& id)
    {
        overrideCache().remove(id);

        auto settings = makeSettings();
        settings->remove(QStringLiteral("shortcuts/") + id);
    }

    void resetAll()
    {
        overrideCache().clear();

        auto settings = makeSettings();
        settings->beginGroup(QStringLiteral("shortcuts"));
        settings->remove(QString());
        settings->endGroup();
    }

    QString conflictWith(const QString& id, const QKeySequence& seq)
    {
        if (seq.isEmpty())
        {
            return QString();
        }

        QString group;
        for (const Item& item : defaultItems())
        {
            if (item.id == id)
            {
                group = item.group;
                break;
            }
        }

        for (const Item& item : defaultItems())
        {
            if (item.id == id || item.group != group)
            {
                continue;
            }
            if (sameKey(key(item.id), seq))
            {
                return item.label;
            }
        }
        return QString();
    }

    QKeySequence fromEvent(const QKeyEvent* event)
    {
        if (!event)
        {
            return QKeySequence();
        }

        int key = event->key();
        if (key == 0 || key == Qt::Key_unknown)
        {
            return QKeySequence();
        }

        Qt::KeyboardModifiers mods = event->modifiers()
            & (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier
               | Qt::MetaModifier);

        // 纯修饰键本身不构成快捷键。
        if (key == Qt::Key_Control || key == Qt::Key_Shift
            || key == Qt::Key_Alt || key == Qt::Key_Meta)
        {
            return QKeySequence();
        }

        return QKeySequence(QKeyCombination(mods, static_cast<Qt::Key>(key)));
    }

    bool matches(const QString& id, const QKeyEvent* event)
    {
        const QKeySequence configured = key(id);
        if (configured.isEmpty())
        {
            return false;
        }
        return sameKey(configured, fromEvent(event));
    }
}
