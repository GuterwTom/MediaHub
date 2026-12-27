
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

#include <algorithm>

// ============================================================
// PlaylistStore：视频播放记录（视频中心）
// ============================================================
//
// 记录"看过的视频"：标题、地址、上次播放到的位置、看了多久。
// 下一次打开视频中心时可以列出来，点一下继续看。
//
// 存储位置：%APPDATA%/MediaHub/playlist.json
class PlaylistStore
{
public:
    struct Entry
    {
        QString url;
        QString title;
        QString siteName;          // 域名，用于分组显示
        double positionSeconds = 0.0;  // 上次播放到的位置
        double durationSeconds = 0.0;  // 视频总时长
        QDateTime lastPlayed;

        double progressPercent() const
        {
            if (durationSeconds <= 0.0)
            {
                return 0.0;
            }

            return qBound(0.0, positionSeconds / durationSeconds * 100.0, 100.0);
        }
    };

    static PlaylistStore& instance();

    void recordPlayback(const QString& url,
                        const QString& title,
                        double positionSeconds,
                        double durationSeconds);

    const QList<Entry>& entries() const { return m_entries; }

    QList<Entry> search(const QString& keyword) const;

    bool remove(const QString& url);

    void clearAll();

    int count() const { return m_entries.size(); }

    void flush();

    static QString storageFilePath();

private:
    PlaylistStore();

    void loadFromDisk();
    void scheduleSave();
    void saveNow();

    // 按最后播放时间倒序排序。
    void sortEntries();

    QList<Entry> m_entries;

    bool m_dirty = false;
    bool m_saveScheduled = false;
};
