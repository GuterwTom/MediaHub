
#include "ThemeManager.h"

#include <QWidget>

#include <windows.h>
#include <dwmapi.h>

QString ThemeManager::getStyleSheet(bool dark)
{
    if (dark)
    {
        return R"(
            QWidget {
                background-color: #17191f;
                color: #e6e8ee;
                font-family: "Microsoft YaHei UI";
                font-size: 10pt;
            }

            QMainWindow {
                background-color: #17191f;
            }

            QFrame#Sidebar {
                background-color: #111319;
                border: none;
            }

            QLabel#Logo {
                color: #8b9cff;
                font-size: 19pt;
                font-weight: bold;
            }

            QLabel {
                background-color: transparent;
            }

            QPushButton {
                background-color: transparent;
                border: none;
                border-radius: 7px;
                padding: 10px;
                text-align: left;
            }

            QPushButton:hover {
                background-color: #292d38;
            }

            QPushButton:checked {
                background-color: #303b60;
                color: #a9b8ff;
            }

            /* 侧栏 / 工具栏 / 标签栏里的按钮必须给"和父容器一样的实色"，
               不能留 transparent：透明按钮在切换主题或窗口重绘时会留下
               一块块灰底方块（白底主题下特别明显）。 */
            QFrame#Sidebar QPushButton {
                background-color: #111319;
            }

            QFrame#Sidebar QPushButton:hover {
                background-color: #232733;
            }

            QFrame#Sidebar QPushButton:checked {
                background-color: #303b60;
            }

            QWidget#Toolbar QPushButton {
                background-color: #17191f;
            }

            QWidget#Toolbar QPushButton:hover {
                background-color: #292d38;
            }

            /* 上面那条"工具条按钮一律实色"的元素计数比
               QPushButton#PrimaryButton 更高（1 个 id + 2 个元素 > 1 个 id + 1 个元素），
               会把主按钮的蓝底盖掉、只剩白色文字 —— 白底主题里就整颗看不见。
               这里用"工具条前缀 + id"再叠一层，拿回高优先级的蓝底。 */
            QWidget#Toolbar QPushButton#PrimaryButton {
                background-color: #5865f2;
                color: white;
                font-weight: bold;
                text-align: center;
            }

            QWidget#Toolbar QPushButton#PrimaryButton:hover {
                background-color: #6975ff;
            }

            QWidget#Toolbar QPushButton#GhostButton {
                background-color: #262b36;
                border: 1px solid #3a414f;
            }

            QWidget#Toolbar QPushButton#GhostButton:hover {
                background-color: #303646;
            }

            /* 开关型按钮（高画质 / 画面增强）：关着是普通工具条底 + 细边框，
               开着变绿底白字加粗。原来只有全局 QPushButton:checked 那条，
               但 QWidget#Toolbar QPushButton（1 id + 2 元素）优先级更高，
               把选中态的背景色整条盖掉了 —— 开没开在界面上完全看不出来。 */
            QWidget#Toolbar QPushButton#SwitchButton {
                background-color: #17191f;
                border: 1px solid #3a414f;
            }

            QWidget#Toolbar QPushButton#SwitchButton:hover {
                background-color: #292d38;
            }

            QWidget#Toolbar QPushButton#SwitchButton:checked {
                background-color: #1f7a4d;
                border: 1px solid #35d18a;
                color: #ffffff;
                font-weight: bold;
            }

            QWidget#Toolbar QPushButton#SwitchButton:checked:hover {
                background-color: #249059;
            }

            QWidget#TabBarStrip QPushButton {
                background-color: #17191f;
            }

            QLineEdit {
                background-color: #252934;
                border: 1px solid #353b49;
                border-radius: 8px;
                padding: 9px 12px;
                selection-background-color: #5865f2;
            }

            QLineEdit:focus {
                border: 1px solid #7888ff;
            }

            QPushButton#PrimaryButton {
                background-color: #5865f2;
                color: white;
                font-weight: bold;
                text-align: center;
            }

            QPushButton#PrimaryButton:hover {
                background-color: #6975ff;
            }

            /* 列表/入口页里的普通按钮：全局 QPushButton 是透明无边（给侧栏用的），
               直接放在内容面板上会看成一行文字，得显式给个框。 */
            QPushButton#GhostButton {
                background-color: #262b36;
                border: 1px solid #3a414f;
                border-radius: 8px;
                padding: 7px 14px;
                text-align: center;
            }

            QPushButton#GhostButton:hover {
                background-color: #303646;
            }

            QPushButton#GhostButton:checked {
                background-color: #2b5138;
                border: 1px solid #3f7a52;
                color: #d8f5e2;
            }

            QPushButton#GhostButton:checked:hover {
                background-color: #326042;
            }

            QFrame#ContentPanel {
                background-color: #1d2029;
                border: 1px solid #303542;
                border-radius: 12px;
            }

            QLabel#PageTitle {
                font-size: 18pt;
                font-weight: bold;
            }

            QLabel#Muted {
                color: #9299aa;
            }

            /* 网页区域与下方面板之间的分隔条：做成一条可见的粗横条，
               拖拽时高亮，避免"看不见也不知道能拖"。 */
            QSplitter#BrowserSplitter::handle:vertical {
                height: 10px;
                background-color: #1d2029;
                border-top: 1px solid #303542;
                border-bottom: 1px solid #303542;
            }

            QSplitter#BrowserSplitter::handle:vertical:hover,
            QSplitter#BrowserSplitter::handle:vertical:pressed {
                background-color: #5865f2;
            }

            QWidget#BrowserLowerPanel {
                background-color: #1d2029;
            }

            QStatusBar {
                background-color: #111319;
                color: #aab0bf;
                border-top: 1px solid #303542;
            }

            QStatusBar::item {
                border: none;
            }
        )";
    }

    return R"(
        QWidget {
            background-color: #f4f5f8;
            color: #252936;
            font-family: "Microsoft YaHei UI";
            font-size: 10pt;
        }

        QMainWindow {
            background-color: #f4f5f8;
        }

        QFrame#Sidebar {
            background-color: #ffffff;
            border: none;
        }

        QSplitter#BrowserSplitter::handle:vertical {
            height: 10px;
            background-color: #ffffff;
            border-top: 1px solid #dfe3ea;
            border-bottom: 1px solid #dfe3ea;
        }

        QSplitter#BrowserSplitter::handle:vertical:hover,
        QSplitter#BrowserSplitter::handle:vertical:pressed {
            background-color: #5865f2;
        }

        QWidget#BrowserLowerPanel {
            background-color: #ffffff;
        }

        QLabel#Logo {
            color: #5865d9;
            font-size: 19pt;
            font-weight: bold;
        }

        /* QLabel 也是 QWidget，会被上面的 QWidget 规则刷上底色，
           在白底主题里就表现为"文字外面套一个灰方块"。文字控件一律透明。 */
        QLabel {
            background-color: transparent;
        }

        QPushButton {
            background-color: transparent;
            border: none;
            border-radius: 7px;
            padding: 10px;
            text-align: left;
        }

        QPushButton:hover {
            background-color: #e9ebf2;
        }

        QPushButton:checked {
            background-color: #e4e8ff;
            color: #4657d5;
        }

        /* 同深色主题：这些按钮用实色，避免透明背景在白底上留下灰方块。 */
        QFrame#Sidebar QPushButton {
            background-color: #ffffff;
        }

        QFrame#Sidebar QPushButton:hover {
            background-color: #eef1f8;
        }

        QFrame#Sidebar QPushButton:checked {
            background-color: #e4e8ff;
        }

        QWidget#Toolbar QPushButton {
            background-color: #f4f5f8;
        }

        QWidget#Toolbar QPushButton:hover {
            background-color: #e9ebf2;
        }

        /* 同深色主题：不给这两条，"访问"会被工具条的实色底盖掉蓝底，
           白字落在 #f4f5f8 上等于隐形。 */
        QWidget#Toolbar QPushButton#PrimaryButton {
            background-color: #5865f2;
            color: white;
            font-weight: bold;
            text-align: center;
        }

        QWidget#Toolbar QPushButton#PrimaryButton:hover {
            background-color: #6975ff;
        }

        QWidget#Toolbar QPushButton#GhostButton {
            background-color: #ffffff;
            border: 1px solid #d7dce6;
        }

        QWidget#Toolbar QPushButton#GhostButton:hover {
            background-color: #eef1f7;
        }

        /* 开关型按钮：浅色主题下开着的用绿底白字，关着是白底灰边。 */
        QWidget#Toolbar QPushButton#SwitchButton {
            background-color: #ffffff;
            border: 1px solid #d7dce6;
        }

        QWidget#Toolbar QPushButton#SwitchButton:hover {
            background-color: #eef1f7;
        }

        QWidget#Toolbar QPushButton#SwitchButton:checked {
            background-color: #12915c;
            border: 1px solid #0f7a4d;
            color: #ffffff;
            font-weight: bold;
        }

        QWidget#Toolbar QPushButton#SwitchButton:checked:hover {
            background-color: #0f7a4d;
        }

        QWidget#TabBarStrip QPushButton {
            background-color: #f4f5f8;
        }

        QLineEdit {
            background-color: #ffffff;
            border: 1px solid #d8dce6;
            border-radius: 8px;
            padding: 9px 12px;
        }

        QLineEdit:focus {
            border: 1px solid #7888ff;
        }

        QPushButton#PrimaryButton {
            background-color: #5865f2;
            color: white;
            font-weight: bold;
            text-align: center;
        }

        QPushButton#PrimaryButton:hover {
            background-color: #6975ff;
        }

        QPushButton#GhostButton {
            background-color: #ffffff;
            border: 1px solid #d7dce6;
            border-radius: 8px;
            padding: 7px 14px;
            text-align: center;
        }

        QPushButton#GhostButton:hover {
            background-color: #eef1f7;
        }

        QPushButton#GhostButton:checked {
            background-color: #e2f5e8;
            border: 1px solid #7fbf96;
            color: #1d6b3a;
        }

        QPushButton#GhostButton:checked:hover {
            background-color: #d3efdc;
        }

        QFrame#ContentPanel {
            background-color: #ffffff;
            border: 1px solid #e0e3eb;
            border-radius: 12px;
        }

        QLabel#PageTitle {
            font-size: 18pt;
            font-weight: bold;
        }

        QLabel#Muted {
            color: #777f90;
        }

        QStatusBar {
            background-color: #ffffff;
            color: #687080;
            border-top: 1px solid #dfe2e9;
        }

        QStatusBar::item {
            border: none;
        }
    )";
}

// Windows 原生标题栏默认跟系统（浅色）走，程序是深色主题时顶部会留一条白边。
// DwmSetWindowAttribute(WINDOW_ATTRIBUTE_USE_IMERSIVE_DARK_MODE) 可以把它染黑，
// 20 是 Win10 20H1+ 的属性号，19 是早期预览版编号，两个都试一遍。
void ThemeManager::applyDarkTitleBar(QWidget* window, bool dark)
{
    if (!window)
    {
        return;
    }

    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd)
    {
        return;
    }

    BOOL value = dark ? TRUE : FALSE;
    if (FAILED(DwmSetWindowAttribute(hwnd, 20, &value, sizeof(value))))
    {
        DwmSetWindowAttribute(hwnd, 19, &value, sizeof(value));
    }

    // Win11 22000+ 还能直接指定标题栏配色（属性 35 = 标题栏颜色，36 = 标题文字颜色）。
    // 只用 20 号属性时，QDialog 这类窗口偶尔不跟着变（实测「高画质播放」窗口
    // 一直是白标题栏），显式给颜色最稳。
    COLORREF caption = dark ? RGB(20, 22, 28) : RGB(246, 247, 250);
    COLORREF captionText = dark ? RGB(226, 230, 238) : RGB(30, 33, 40);
    if (FAILED(DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption))))
    {
        // 老系统没有这个属性，忽略即可（20 号属性已经生效）。
    }
    DwmSetWindowAttribute(hwnd, 36, &captionText, sizeof(captionText));

    // 通知系统按新主题重画非客户区，否则要等窗口挪动一下才变。
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE |
                 SWP_NOZORDER | SWP_NOACTIVATE);
}
