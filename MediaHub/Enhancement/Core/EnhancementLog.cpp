#include "EnhancementLog.h"

#include <QDebug>
#include <QString>

namespace MediaHub::Enhancement
{
    namespace EnhancementLog
    {
        void write(Level level, const std::string& message)
        {
            const QString text = QStringLiteral("[MediaHub/AI] %1");

            switch (level)
            {
            case Level::Debug:
                qDebug().noquote() << text.arg(QString::fromStdString(message));
                break;

            case Level::Info:
                qInfo().noquote() << text.arg(QString::fromStdString(message));
                break;

            case Level::Warning:
                qWarning().noquote() << text.arg(QString::fromStdString(message));
                break;

            case Level::Error:
            default:
                qCritical().noquote() << text.arg(QString::fromStdString(message));
                break;
            }
        }
    }
}
