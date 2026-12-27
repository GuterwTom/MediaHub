
#include "HistoryStore.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace
{
    // 最多保留多少条历史。
    // 超过之后丢掉最旧的，避免文件无限增长。
    constexpr int kMaxEntries = 5000;

    // 连续的重复访问合并成一条记录，间隔小于这个值时更算"同一次访问"。
    constexpr int kMergeWindowSeconds = 30;

    // 判断是不是值得记录的网络地址。
    // 空白页、内部页、本地文件都不记，否则历史里全是噪音。
    bool isRecordableUrl(const QString& url)
    {
        if (url.isEmpty())
        {
            return false;
        }

        const QUrl parsed(url);

        if (!parsed.isValid() || parsed.scheme().isEmpty())
        {
            return false;
        }

        const QString scheme = parsed.scheme().toLower();

        if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))
        {
            return false;
        }

        // 有些站点会跳到 about:blank 之类的地址，不需要记。
        const QString host = parsed.host();
        if (host.isEmpty())
        {
            return false;
        }

        return true;
    }
}

HistoryStore& HistoryStore::instance()
{
    static HistoryStore store;
    return store;
}

HistoryStore::HistoryStore()
{
    loadFromDisk();
}

QString HistoryStore::storageFilePath()
{
    const QString directory = QStandardPaths::writableLocation(
        QStandardPaths::AppDataLocation);

    QDir().mkpath(directory);

    return directory + QStringLiteral("/history.json");
}

void HistoryStore::loadFromDisk()
{
    m_entries.clear();

    const QString path = storageFilePath();

    QFile file(path);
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
        qWarning() << "[MediaHub] 历史记录文件损坏，已忽略：" << parseError.errorString();
        return;
    }

    const QJsonArray array = doc.object().value(QStringLiteral("entries")).toArray();

    m_entries.reserve(array.size());

    for (const QJsonValue& value : array)
    {
        const QJsonObject item = value.toObject();

        Entry entry;
        entry.url = item.value(QStringLiteral("url")).toString();
        entry.title = item.value(QStringLiteral("title")).toString();
        entry.firstVisit = QDateTime::fromString(
            item.value(QStringLiteral("firstVisit")).toString(), Qt::ISODate);
        entry.lastVisit = QDateTime::fromString(
            item.value(QStringLiteral("lastVisit")).toString(), Qt::ISODate);
        entry.visitCount = item.value(QStringLiteral("visitCount")).toInt(1);

        if (entry.url.isEmpty())
        {
            continue;
        }

        if (!entry.lastVisit.isValid())
        {
            entry.lastVisit = QDateTime::currentDateTime();
        }

        if (!entry.firstVisit.isValid())
        {
            entry.firstVisit = entry.lastVisit;
        }

        m_entries.append(entry);
    }

    sortEntries();
}

void HistoryStore::recordVisit(const QString& url, const QString& title)
{
    if (!isRecordableUrl(url))
    {
        return;
    }

    const QDateTime now = QDateTime::currentDateTime();
    const QString cleanTitle = title.trimmed();

    // 已经有过这个地址：更新访问时间与次数，不新增一条。
    for (Entry& entry : m_entries)
    {
        if (entry.url != url)
        {
            continue;
        }

        // 短时间内的重复访问（例如页面内跳转又跳回来）不重复计数。
        if (entry.lastVisit.isValid()
            && entry.lastVisit.secsTo(now) < kMergeWindowSeconds)
        {
            if (!cleanTitle.isEmpty() && cleanTitle != entry.title)
            {
                entry.title = cleanTitle;
                scheduleSave();
            }
            return;
        }

        entry.lastVisit = now;
        entry.visitCount += 1;

        if (!cleanTitle.isEmpty())
        {
            entry.title = cleanTitle;
        }

        sortEntries();
        scheduleSave();
        return;
    }

    Entry entry;
    entry.url = url;
    entry.title = cleanTitle.isEmpty() ? url : cleanTitle;
    entry.firstVisit = now;
    entry.lastVisit = now;
    entry.visitCount = 1;

    m_entries.prepend(entry);

    // 超出上限就丢掉最后的（最旧的）。
    while (m_entries.size() > kMaxEntries)
    {
        m_entries.removeLast();
    }

    sortEntries();
    scheduleSave();
}

void HistoryStore::updateTitle(const QString& url, const QString& title)
{
    if (url.isEmpty() || title.trimmed().isEmpty())
    {
        return;
    }

    for (Entry& entry : m_entries)
    {
        if (entry.url == url && entry.title != title)
        {
            entry.title = title.trimmed();
            scheduleSave();
            return;
        }
    }
}

QList<HistoryStore::Entry> HistoryStore::search(const QString& keyword) const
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

bool HistoryStore::removeEntry(const QString& url)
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

void HistoryStore::clearAll()
{
    if (m_entries.isEmpty())
    {
        return;
    }

    m_entries.clear();
    scheduleSave();
}

void HistoryStore::sortEntries()
{
    std::stable_sort(
        m_entries.begin(),
        m_entries.end(),
        [](const Entry& a, const Entry& b)
        {
            return a.lastVisit > b.lastVisit;
        });
}

void HistoryStore::scheduleSave()
{
    m_dirty = true;

    if (m_saveScheduled)
    {
        return;
    }

    m_saveScheduled = true;

    // 延迟 500 ms 落盘：一次页面加载可能连续触发多次记录。
    QTimer::singleShot(500, [this]()
    {
        m_saveScheduled = false;

        if (m_dirty)
        {
            saveNow();
        }
    });
}

void HistoryStore::flush()
{
    if (m_dirty)
    {
        saveNow();
    }
}

void HistoryStore::saveNow()
{
    m_dirty = false;

    QJsonArray array;

    for (const Entry& entry : m_entries)
    {
        QJsonObject item;
        item.insert(QStringLiteral("url"), entry.url);
        item.insert(QStringLiteral("title"), entry.title);
        item.insert(QStringLiteral("firstVisit"),
                    entry.firstVisit.toString(Qt::ISODate));
        item.insert(QStringLiteral("lastVisit"),
                    entry.lastVisit.toString(Qt::ISODate));
        item.insert(QStringLiteral("visitCount"), entry.visitCount);

        array.append(item);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("entries"), array);

    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);

    // 用 QSaveFile 保证写入过程崩溃时不会留下半个文件。
    QSaveFile file(storageFilePath());

    if (!file.open(QIODevice::WriteOnly))
    {
        qWarning() << "[MediaHub] 无法写入历史记录：" << file.errorString();
        return;
    }

    file.write(data);

    if (!file.commit())
    {
        qWarning() << "[MediaHub] 历史记录提交失败：" << file.errorString();
    }
}

void HistoryStore::reload()
{
    loadFromDisk();
}
