#include "ResumeStore.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QSettings>
#include <QStringList>

#include <memory>

namespace
{
    // QSettings 不可拷贝，统一用 unique_ptr 构造。
    // 设了 MEDIAHUB_SETTINGS_DIR 时走该目录下的 ini（测试用，不污染真实注册表）。
    std::unique_ptr<QSettings> makeSettings()
    {
        const QString dir = qEnvironmentVariable("MEDIAHUB_SETTINGS_DIR");
        if (!dir.isEmpty())
        {
            QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir);
            return std::make_unique<QSettings>(QSettings::IniFormat, QSettings::UserScope,
                                               QStringLiteral("MediaHub"),
                                               QStringLiteral("MediaHub"));
        }

        return std::make_unique<QSettings>(QSettings::NativeFormat, QSettings::UserScope,
                                           QStringLiteral("MediaHub"),
                                           QStringLiteral("MediaHub"));
    }

    QString keyFor(const QString& url)
    {
        const QByteArray hash = QCryptographicHash::hash(
            url.toUtf8(), QCryptographicHash::Sha1).toHex();
        return QStringLiteral("resume/") + QString::fromLatin1(hash);
    }

    QString formatClock(double seconds)
    {
        const int total = static_cast<int>(seconds + 0.5);
        const int h = total / 3600;
        const int m = (total % 3600) / 60;
        const int s = total % 60;

        if (h > 0)
        {
            return QStringLiteral("%1:%2:%3")
                .arg(h)
                .arg(m, 2, 10, QLatin1Char('0'))
                .arg(s, 2, 10, QLatin1Char('0'));
        }
        return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'));
    }
}

ResumeStore& ResumeStore::instance()
{
    static ResumeStore store;
    return store;
}

void ResumeStore::save(const QString& url, double position, double duration,
                       const QString& title)
{
    if (!enabled() || url.isEmpty())
    {
        return;
    }

    const bool worthKeeping = duration > 120.0
        && position > 15.0
        && position < duration - 20.0;

    auto settings = makeSettings();
    const QString key = keyFor(url);

    if (!worthKeeping)
    {
        settings->remove(key);
        return;
    }

    const QString value = QStringLiteral("%1|%2|%3|%4")
        .arg(position, 0, 'f', 2)
        .arg(duration, 0, 'f', 2)
        .arg(QDateTime::currentSecsSinceEpoch())
        .arg(title);

    settings->setValue(key, value);
}

double ResumeStore::positionFor(const QString& url, double duration) const
{
    if (!enabled() || url.isEmpty() || duration <= 120.0)
    {
        return 0.0;
    }

    auto settings = makeSettings();
    const QString value = settings->value(keyFor(url)).toString();
    if (value.isEmpty())
    {
        return 0.0;
    }

    const QStringList parts = value.split(QLatin1Char('|'));
    if (parts.size() < 3)
    {
        return 0.0;
    }

    const double position = parts.at(0).toDouble();
    const qint64 savedAt = parts.at(2).toLongLong();

    // 记录太老（30 天）就当没有，避免半年前的进度突然生效。
    const qint64 age = QDateTime::currentSecsSinceEpoch() - savedAt;
    if (age > 30LL * 24 * 3600)
    {
        return 0.0;
    }

    if (position <= 15.0 || position >= duration - 20.0)
    {
        return 0.0;
    }

    return position;
}

QString ResumeStore::hintFor(const QString& url, double duration) const
{
    const double position = positionFor(url, duration);
    if (position <= 0.0)
    {
        return QString();
    }
    return QStringLiteral("上次看到 %1，已自动续播").arg(formatClock(position));
}

void ResumeStore::clear(const QString& url)
{
    auto settings = makeSettings();
    settings->remove(keyFor(url));
}

void ResumeStore::clearAll()
{
    auto settings = makeSettings();
    settings->beginGroup(QStringLiteral("resume"));
    settings->remove(QString());
    settings->endGroup();
}

int ResumeStore::count() const
{
    auto settings = makeSettings();
    settings->beginGroup(QStringLiteral("resume"));
    const int n = settings->childKeys().size();
    settings->endGroup();
    return n;
}

bool ResumeStore::enabled()
{
    auto settings = makeSettings();
    return settings->value(QStringLiteral("player/resumeEnabled"), true).toBool();
}

void ResumeStore::setEnabled(bool on)
{
    auto settings = makeSettings();
    settings->setValue(QStringLiteral("player/resumeEnabled"), on);
}

QString ResumeStore::storageFilePath()
{
    return QStringLiteral("HKEY_CURRENT_USER\\Software\\MediaHub\\resume");
}
