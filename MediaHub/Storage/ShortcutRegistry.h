
#pragma once

#include <QKeySequence>
#include <QString>
#include <QVector>

class QKeyEvent;

// ============================================================
// ShortcutRegistry：可自定义的快捷键
// ============================================================
//
// 设计：
//   - 每个动作有一个稳定 id（不入界面，不受文案改动影响）；
//   - 默认键在代码里写死，用户改过的键存进 QSettings（HKCU\Software\MediaHub\shortcuts）；
//   - 界面只负责"列出动作 + 改键"，真正的匹配在事件处理里按 id 查。
//   - 分「浏览器」「播放器」两组，两组可以重键（窗口不同，互不影响）。
namespace Shortcuts
{
    struct Item
    {
        QString id;
        QString group;
        QString label;
        QKeySequence defaultKey;
    };

    // 全部动作（顺序即界面显示顺序）。
    const QVector<Item>& items();

    // 找不到 id 时返回空序列。
    QKeySequence key(const QString& id);
    QString keyText(const QString& id);
    bool isCustomized(const QString& id);

    // 设置为空序列表示"禁用这个快捷键"。
    void setKey(const QString& id, const QKeySequence& seq);

    // 恢复一个 / 全部动作的默认键。
    void resetKey(const QString& id);
    void resetAll();

    // 检查这个键是否已被同组的另一个动作占用；没冲突返回空串，否则返回占用者标签。
    QString conflictWith(const QString& id, const QKeySequence& seq);

    // 事件匹配：键 + 修饰键都要对上（空序列永不匹配）。
    bool matches(const QString& id, const QKeyEvent* event);

    // 把 QKeyEvent 转成可比较的序列。
    QKeySequence fromEvent(const QKeyEvent* event);
}
