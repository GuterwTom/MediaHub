#pragma once

#include <QString>

#include <string>

namespace MediaHub::Enhancement
{
    // AI 增强模块的统一日志出口。
    //
    // 主程序和命令行测试程序都会链接这个静态库，因此不能直接用 std::cout：
    // GUI 程序的 stdout 是分离的、看不到，日志会全部丢掉。
    // 这里统一走 Qt 的 qInfo/qWarning，可被 qInstallMessageHandler 接管。
    namespace EnhancementLog
    {
        enum class Level
        {
            Debug,
            Info,
            Warning,
            Error
        };

        void write(Level level, const std::string& message);

        inline void debug(const std::string& message) { write(Level::Debug, message); }
        inline void info(const std::string& message) { write(Level::Info, message); }
        inline void warning(const std::string& message) { write(Level::Warning, message); }
        inline void error(const std::string& message) { write(Level::Error, message); }
    }
}
