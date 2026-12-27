
#pragma once

#include <QString>

class QWidget;

class ThemeManager
{
public:
    static QString getStyleSheet(bool dark);

    // 把 Windows 原生标题栏切成深色 / 浅色（只影响非客户区）。
    static void applyDarkTitleBar(QWidget* window, bool dark);
};
