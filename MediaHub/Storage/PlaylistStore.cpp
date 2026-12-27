
#include "PlaylistStore.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

namespace
{
    constexpr int kMaxPlaylistEntries = 500;
}

PlaylistStore& PlaylistStore::instance()
{
    static PlaylistStore store;
    return store;
}

PlaylistStore::PlaylistStore()
{
    loadFromDisk();
}

QString PlaylistStore::storageFilePath()
{
    const QString directory = QStandardPaths::writableLocation(
        QStandardPaths::AppDataLocation);

    QDir().mkpath(directory);

    return directory + QStringLiteral("/playlist.json");
}

void PlaylistStore::loadFromDisk()
{
    m_entries.clear();

    QFile file(storageFilePath());
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
    {
        return;
    }

    const QByteArray data = file.readAll();
    file.close();

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError)
    {
        qWarning() << "[MediaHub] 视频记录文件损坏，已忽略：" << parseError.errorString();
        return;
    }

    const QJsonArray array = doc.object().value(QStringLiteral("entries")).toArray();

    for (const QJsonValue& value : array)
    {
        const QJsonObject item = value.toObject();

        Entry entry;
        entry.url = item.value(QStringLiteral("url")).toString();
        entry.title = item.value(QStringLiteral("title")).toString();
        entry.siteName = item.value(QStringLiteral("siteName")).toString();
        entry.positionSeconds = item.value(QStringLiteral("positionSeconds")).toDouble(0.0);
        entry.durationSeconds = item.value(QStringLiteral("durationSeconds")).toDouble(0.0);
        entry.lastPlayed = QDateTime::fromString(
            item.value(QStringLiteral("lastPlayed")).toString(), Qt::ISODate);

        if (entry.url.isEmpty())
        {
            continue;
        }

        if (!entry.lastPlayed.isValid())
        {
            entry.lastPlayed = QDateTime::currentDateTime();
        }

        m_entries.append(entry);
    }

    std::stable_sort(
        m_entries.begin(),
        m_entries.end(),
        [](const Entry& a, const Entry& b) { return a.lastPlayed > b.lastPlayed; });
}

void PlaylistStore::recordPlayback(const QString& url,
                                   const QString& title,
                                   double positionSeconds,
                                   double durationSeconds)
{
    if (url.trimmed().isEmpty())
    {
        return;
    }

    const QUrl parsed(url);
    const QString site = parsed.host();

    for (Entry& entry : m_entries)
    {
        if (entry.url != url)
        {
            continue;
        }

        entry.lastPlayed = QDateTime::currentDateTime();

        if (!title.trimmed().isEmpty())
        {
            entry.title = title.trimmed();
        }

        entry.positionSeconds = qMax(0.0, positionSeconds);
        entry.durationSeconds = qMax(0.0, durationSeconds);

        sortEntries();
        scheduleSave();
        return;
    }

    Entry entry;
    entry.url = url;
    entry.title = title.trimmed().isEmpty() ? url : title.trimmed();
    entry.siteName = site;
    entry.positionSeconds = qMax(0.0, positionSeconds);
    entry.durationSeconds = qMax(0.0, durationSeconds);
    entry.lastPlayed = QDateTime::currentDateTime();

    m_entries.prepend(entry);

    while (m_entries.size() > kMaxPlaylistEntries)
    {
        m_entries.removeLast();
    }

    sortEntries();
    scheduleSave();
}

QList<PlaylistStore::Entry> PlaylistStore::search(const QString& keyword) const
{
    const QString needle = keyword.trimmed();

    if (needle.isEmpty())
    {
        return m_entries;
    }

    QList<Entry> result;

    for (const Entry& entry : m_entries)
    {
        if (entry.title.contains(needle, Qt::CaseInsensitive)
            || entry.url.contains(needle, Qt::CaseInsensitive))
        {
            result.append(entry);
        }
    }

    return result;
}

bool PlaylistStore::remove(const QString& url)
{
    for (int i = 0; i < m_entries.size(); ++i)
    {
        if (m_entries[i].url == url)
        {
            m_entries.removeAt(i);
            scheduleSave();
            return true;
        }
    }

    return false;
}

void PlaylistStore::clearAll()
{
    if (m_entries.isEmpty())
    {
        return;
    }

    m_entries.clear();
    scheduleSave();
}

void PlaylistStore::scheduleSave()
{
    m_dirty = true;

    if (m_saveScheduled)
    {
        return;
    }

    m_saveScheduled = true;

    QTimer::singleShot(500, [this]()
    {
        m_saveScheduled = false;

        if (m_dirty)
        {
            saveNow();
        }
    });
}

void PlaylistStore::flush()
{
    if (m_dirty)
    {
        saveNow();
    }
}

void PlaylistStore::sortEntries()
{
    std::stable_sort(
        m_entries.begin(),
        m_entries.end(),
        [](const Entry& a, const Entry& b) { return a.lastPlayed > b.lastPlayed; });
}

void PlaylistStore::saveNow()
{
    m_dirty = false;

    QJsonArray array;

    for (const Entry& entry : m_entries)
    {
        QJsonObject item;
        item.insert(QStringLiteral("url"), entry.url);
        item.insert(QStringLiteral("title"), entry.title);
        item.insert(QStringLiteral("siteName"), entry.siteName);
        item.insert(QStringLiteral("positionSeconds"), entry.positionSeconds);
        item.insert(QStringLiteral("durationSeconds"), entry.durationSeconds);
        item.insert(QStringLiteral("lastPlayed"), entry.lastPlayed.toString(Qt::ISODate));

        array.append(item);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("entries"), array);

    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);

    QSaveFile file(storageFilePath());

    if (!file.open(QIODevice::WriteOnly))
    {
        qWarning() << "[MediaHub] 无法写入视频记录：" << file.errorString();
        return;
    }

    file.write(data);

    if (!file.commit())
    {
        qWarning() << "[MediaHub] 视频记录提交失败：" << file.errorString();
    }
}
