
#pragma once

#include <QString>

// ============================================================
// AppLog：全应用统一日志文件
// ============================================================
//
// 位置：%TEMP%\mediahub.log
//
// 以前分三个文件（mediahub_ui.log / mediahub_mpv.log / mediahub_trt.log），
// 排查一个问题要同时开三个窗口对时间戳。现在统一成一份，每行带 tag：
//
//   18:20:11.482 [ui ] 窗口创建
//   18:20:11.905 [mpv] 文件加载完成
//   18:20:12.001 [trt] 引擎加载完毕
//
// 写入是"打开-追加-关闭"，崩溃后照样能读到已写出的内容（mpv 崩溃时这点最关键）。
namespace AppLog
{
    // tag 建议 3 个字符（ui / mpv / trt / wgc / live），不足会右补空格。
    void write(const char* tag, const QString& text);

    QString filePath();

    // 启动时清空一次（默认为 false：保留上一次崩溃的现场）。
    void resetIfRequested();
}
