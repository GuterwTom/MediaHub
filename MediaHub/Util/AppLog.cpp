
#include "AppLog.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>

namespace
{
    QMutex& logMutex()
    {
        static QMutex mutex;
        return mutex;
    }
}

namespace AppLog
{
    void write(const char* tag, const QString& text)
    {
        // 多线程（mpv 事件线程、WGC 系统线程池）都会写，必须串行化，
        // 否则行会互相插进对方中间。
        QMutexLocker locker(&logMutex());

        QFile file(filePath());
        if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        {
            return;
        }

        QString padded = QString::fromLatin1(tag ? tag : "app").leftJustified(3, QLatin1Char(' '));

        file.write(QDateTime::currentDateTime()
                       .toString(QStringLiteral("HH:mm:ss.zzz"))
                       .toUtf8());
        file.write(" [");
        file.write(padded.toUtf8());
        file.write("] ");
        file.write(text.toUtf8());
        file.write("\n");
    }

    QString filePath()
    {
        return QDir::tempPath() + QStringLiteral("/mediahub.log");
    }

    void resetIfRequested()
    {
        if (!qEnvironmentVariableIsSet("MEDIAHUB_LOG_RESET"))
        {
            return;
        }

        QMutexLocker locker(&logMutex());
        QFile file(filePath());
        if (file.exists())
        {
            file.remove();
        }
    }
}
