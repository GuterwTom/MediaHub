
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

// ============================================================
// HistoryStore：浏览历史
// ============================================================
//
// 存储位置：%APPDATA%/MediaHub/history.json
//
// 设计取舍：
//   - 全部记录一次性读进内存（QList）。浏览历史的规模是几千条级别，
//     整体也就几百 KB，没必要上数据库。
//   - 每次变更都整体落盘。写入是异步的（QTimer 合并短时间内的多次变更），
//     避免每打开一个页面就同步写一次磁盘。
//   - 同一个地址再次访问时不新增记录，而是更新访问时间并把访问次数加一，
//     这样历史列表不会被同一个站点刷屏。
class HistoryStore
{
public:
    struct Entry
    {
        QString url;
        QString title;
        QDateTime firstVisit;
        QDateTime lastVisit;
        int visitCount = 1;
    };

    static HistoryStore& instance();

    // 记录一次访问。url 为空或不是 http(s) 时直接忽略。
    // title 为空时用已有的标题（如果有）。
    void recordVisit(const QString& url, const QString& title);

    // 更新某条记录的标题（页面标题加载得比较晚时用）。
    void updateTitle(const QString& url, const QString& title);

    // 按最后访问时间倒序返回全部记录。
    const QList<Entry>& entries() const { return m_entries; }

    // 按关键词过滤（匹配标题或地址）。关键词为空时返回全部。
    QList<Entry> search(const QString& keyword) const;

    // 删除单条记录，返回是否真的删掉了。
    bool removeEntry(const QString& url);

    // 清空全部记录。
    void clearAll();

    int count() const { return m_entries.size(); }

    // 立即把内存里的记录写盘（程序退出前调用）。
    void flush();

    // 存储文件路径，界面上给用户看"记录存在哪"。
    static QString storageFilePath();

    // 从磁盘重新载入。主要给测试用。
    void reload();

private:
    HistoryStore();

    void scheduleSave();
    void saveNow();
    void loadFromDisk();

    // 按最后访问时间倒序排序。
    void sortEntries();

    QList<Entry> m_entries;

    // 合并短时间内的多次变更，减少磁盘写入次数。
    bool m_dirty = false;
    bool m_saveScheduled = false;
};
