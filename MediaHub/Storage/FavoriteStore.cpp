
#include "FavoriteStore.h"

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

namespace
{
    constexpr int kMaxFavorites = 2000;

    bool isValidUrl(const QString& url)
    {
        if (url.trimmed().isEmpty())
        {
            return false;
        }

        const QUrl parsed(url);

        if (!parsed.isValid() || parsed.scheme().isEmpty())
        {
            return false;
        }

        const QString scheme = parsed.scheme().toLower();

        // 只接受网络地址（http/https）。本地文件不进收藏。
        return scheme == QStringLiteral("http") || scheme == QStringLiteral("https");
    }
}

FavoriteStore& FavoriteStore::instance()
{
    static FavoriteStore store;
    return store;
}

FavoriteStore::FavoriteStore()
{
    loadFromDisk();
}

QString FavoriteStore::storageFilePath()
{
    const QString directory = QStandardPaths::writableLocation(
        QStandardPaths::AppDataLocation);

    QDir().mkpath(directory);

    return directory + QStringLiteral("/favorites.json");
}

QString FavoriteStore::kindText(Kind kind)
{
    switch (kind)
    {
    case Kind::Site:
        return QStringLiteral("网站");
    case Kind::Video:
        return QStringLiteral("视频");
    case Kind::Live:
        return QStringLiteral("直播");
    }

    return QStringLiteral("网站");
}

QString FavoriteStore::kindIcon(Kind kind)
{
    switch (kind)
    {
    case Kind::Site:
        return QStringLiteral("★");
    case Kind::Video:
        return QStringLiteral("▶");
    case Kind::Live:
        return QStringLiteral("◉");
    }

    return QStringLiteral("★");
}

void FavoriteStore::loadFromDisk()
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
        qWarning() << "[MediaHub] 收藏文件损坏，已忽略：" << parseError.errorString();
        return;
    }

    const QJsonArray array = doc.object().value(QStringLiteral("entries")).toArray();

    for (const QJsonValue& value : array)
    {
        const QJsonObject item = value.toObject();

        Entry entry;
        entry.url = item.value(QStringLiteral("url")).toString();
        entry.title = item.value(QStringLiteral("title")).toString();
        entry.note = item.value(QStringLiteral("note")).toString();
        entry.kind = static_cast<Kind>(
            item.value(QStringLiteral("kind")).toInt(0));
        entry.addedAt = QDateTime::fromString(
            item.value(QStringLiteral("addedAt")).toString(), Qt::ISODate);

        if (entry.url.isEmpty())
        {
            continue;
        }

        if (!entry.addedAt.isValid())
        {
            entry.addedAt = QDateTime::currentDateTime();
        }

        m_entries.append(entry);
    }

    // 按添加时间倒序
    std::stable_sort(
        m_entries.begin(),
        m_entries.end(),
        [](const Entry& a, const Entry& b) { return a.addedAt > b.addedAt; });
}

bool FavoriteStore::add(const QString& url,
                        const QString& title,
                        Kind kind,
                        const QString& note)
{
    if (!isValidUrl(url))
    {
        return false;
    }

    const QString cleanUrl = url.trimmed();
    const QString cleanTitle = title.trimmed();
    const QString cleanNote = note.trimmed();

    // 已存在：更新标题/类型/备注，不新增。
    for (Entry& entry : m_entries)
    {
        if (entry.url != cleanUrl)
        {
            continue;
        }

        if (!cleanTitle.isEmpty())
        {
            entry.title = cleanTitle;
        }

        entry.kind = kind;

        if (!cleanNote.isEmpty())
        {
            entry.note = cleanNote;
        }

        scheduleSave();
        return false;
    }

    Entry entry;
    entry.url = cleanUrl;
    entry.title = cleanTitle.isEmpty() ? cleanUrl : cleanTitle;
    entry.note = cleanNote;
    entry.kind = kind;
    entry.addedAt = QDateTime::currentDateTime();

    m_entries.prepend(entry);

    while (m_entries.size() > kMaxFavorites)
    {
        m_entries.removeLast();
    }

    scheduleSave();
    return true;
}

QList<FavoriteStore::Entry> FavoriteStore::filterByKind(Kind kind) const
{
    // 注意：这里对 Site 的语义是"筛选出网站类"，
    // 要"全部"请直接使用 entries()。
    QList<Entry> result;

    for (const Entry& entry : m_entries)
    {
        if (entry.kind == kind)
        {
            result.append(entry);
        }
    }

    return result;
}

QList<FavoriteStore::Entry> FavoriteStore::search(const QString& keyword) const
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
            || entry.url.contains(needle, Qt::CaseInsensitive)
            || entry.note.contains(needle, Qt::CaseInsensitive))
        {
            result.append(entry);
        }
    }

    return result;
}

bool FavoriteStore::remove(const QString& url)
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

void FavoriteStore::clearAll()
{
    if (m_entries.isEmpty())
    {
        return;
    }

    m_entries.clear();
    scheduleSave();
}

void FavoriteStore::scheduleSave()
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

void FavoriteStore::flush()
{
    if (m_dirty)
    {
        saveNow();
    }
}

void FavoriteStore::saveNow()
{
    m_dirty = false;

    QJsonArray array;

    for (const Entry& entry : m_entries)
    {
        QJsonObject item;
        item.insert(QStringLiteral("url"), entry.url);
        item.insert(QStringLiteral("title"), entry.title);
        item.insert(QStringLiteral("note"), entry.note);
        item.insert(QStringLiteral("kind"), static_cast<int>(entry.kind));
        item.insert(QStringLiteral("addedAt"), entry.addedAt.toString(Qt::ISODate));

        array.append(item);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("entries"), array);

    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);

    QSaveFile file(storageFilePath());

    if (!file.open(QIODevice::WriteOnly))
    {
        qWarning() << "[MediaHub] 无法写入收藏：" << file.errorString();
        return;
    }

    file.write(data);

    if (!file.commit())
    {
        qWarning() << "[MediaHub] 收藏提交失败：" << file.errorString();
    }
}
