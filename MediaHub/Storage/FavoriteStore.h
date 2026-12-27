
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

// ============================================================
// FavoriteStore：收藏（网站 / 视频 / 直播间）
// ============================================================
//
// 存储位置：%APPDATA%/MediaHub/favorites.json
//
// 和浏览历史不同，收藏是用户主动存的，所以：
//   - 允许备注（用户自己写一句话）；
//   - 同一地址重复收藏不新增，但更新类型/标题/备注；
//   - 删除可以由用户手动触发。
class FavoriteStore
{
public:
    enum class Kind
    {
        Site = 0,
        Video,
        Live
    };

    struct Entry
    {
        QString url;
        QString title;
        QString note;
        Kind kind = Kind::Site;
        QDateTime addedAt;
    };

    static FavoriteStore& instance();

    // 添加或更新一条收藏。url 为空时忽略。
    // 返回 true 表示新增成功，false 表示已存在（已更新）。
    bool add(const QString& url,
             const QString& title,
             Kind kind,
             const QString& note = QString());

    const QList<Entry>& entries() const { return m_entries; }

    // 按类型筛选；kind == Kind::Site 时返回全部（因为 Site 是默认类型）。
    // 若要只筛选某一类，用 filterByKind。
    QList<Entry> filterByKind(Kind kind) const;

    QList<Entry> search(const QString& keyword) const;

    bool remove(const QString& url);

    void clearAll();

    int count() const { return m_entries.size(); }

    void flush();

    static QString storageFilePath();

    static QString kindText(Kind kind);
    static QString kindIcon(Kind kind);

private:
    FavoriteStore();

    void loadFromDisk();
    void scheduleSave();
    void saveNow();

    QList<Entry> m_entries;

    bool m_dirty = false;
    bool m_saveScheduled = false;
};
