
#pragma once

#include <QString>

// ============================================================
// ResumeStore：断点续播位置
// ============================================================
//
// 存储位置：HKCU\Software\MediaHub\resume\<url 的 sha1>
//   value = "位置秒|时长秒|保存时间戳|标题"
//
// 只对"值得续播"的片源生效：
//   - 位置 > 15 秒（开头几秒没意义，直接从头看）；
//   - 时长 > 2 分钟（短视频不续播）；
//   - 距离结尾 > 20 秒（快看完了就重置，别每次请求跳结尾）；
//   - 记录不超过 30 天。
//
// 本地文件也走同一套：同一个路径下次打开照样能接着看。
class ResumeStore
{
public:
    static ResumeStore& instance();

    // 记录位置。不满足上面的条件时自动清除该片的记录。
    void save(const QString& url, double position, double duration,
              const QString& title = QString());

    // 返回应该跳到的位置（秒）；不该续播时返回 0。
    double positionFor(const QString& url, double duration) const;

    // 还回来的提示文案，例如 "上次看到 12:34，已自动续播"。
    QString hintFor(const QString& url, double duration) const;

    void clear(const QString& url);
    void clearAll();

    int count() const;

    // 用户可以在设置里关掉。
    static bool enabled();
    static void setEnabled(bool on);

    static QString storageFilePath();
};
