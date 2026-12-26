#pragma once

#include <QDateTime>
#include <QString>
#include <QVector>

namespace labbeam {

// 输出类型：本地 FLV 文件 / RTMP 推流。
enum class OutputKind { LocalFlv, Rtmp };
// 输出会话状态：进行中 / 已完成 / 失败 / 异常中断。
enum class OutputStatus { Recording, Completed, Failed, Interrupted };

// 一次输出会话（从开始推流/录制到停止）的完整记录。
struct OutputSession {
    QString id;
    OutputKind kind = OutputKind::LocalFlv;
    QString target;                 // 本地路径或完整 RTMP URL
    QDateTime startedAt;            // UTC
    QDateTime endedAt;              // UTC；未结束为无效
    OutputStatus status = OutputStatus::Recording;
    double durationSeconds = 0.0;
    quint64 framesEncoded = 0;
    quint64 packetsWritten = 0;
    quint64 bytesWritten = 0;       // 写出媒体负载字节（不含容器开销）
    quint64 fileBytes = 0;          // 本地 FLV 最终文件大小；RTMP 为 0
    quint64 rawDropped = 0;
    quint64 packetDropped = 0;
    quint64 audioPcmDropped = 0;
    quint64 timelineClamps = 0;
    bool audioActive = false;
    quint64 audioFramesEncoded = 0;
    quint64 audioPacketsWritten = 0;
    int captureWidth = 0;
    int captureHeight = 0;
    int fps = 0;
    int outputWidth = 0;
    int outputHeight = 0;
    QString error;                  // 失败/中断时的错误摘要
};

// 输出类型中文标签：本地 FLV / RTMP 推流。
QString outputKindLabel(OutputKind kind);
// 输出状态中文标签：进行中 / 已完成 / 失败 / 异常中断。
QString outputStatusLabel(OutputStatus status);

// 输出历史存储：内存中按"最新在前"保存最多 80 条会话，
// 通过 QSaveFile 以 JSON 文件 `{"version":1,"sessions":[...]}` 原子持久化。
// begin/update/finish/clear 只改内存，不自动写盘；由调用方显式 save()。
class OutputHistoryStore {
public:
    static QString defaultFilePath(); // AppLocalDataLocation/output-history.json
    explicit OutputHistoryStore(QString filePath = {});

    // 读取 JSON。旧记录若仍为 Recording，加载时改为 Interrupted、标记 changed=true，
    // 并自动写回文件（避免每次启动重复标记；写回失败时返回 false）。
    // 文件不存在视为空历史（返回 true、无错误）；文件损坏/条目缺失时尽量跳过坏条目，
    // 返回 false 并在 *error 说明。
    bool load(QString* error = nullptr, bool* changed = nullptr);
    // 原子写入（QSaveFile）；目录不存在时创建。
    bool save(QString* error = nullptr) const;
    QString filePath() const;

    const QVector<OutputSession>& sessions() const; // 最新在前
    OutputSession* find(const QString& id);
    const OutputSession* find(const QString& id) const;

    // 插入新会话（id 为空则生成 UUID；startedAt 无效则用当前 UTC；status=Recording；
    // 补齐输出尺寸默认 1280x720；裁剪到最多 capacity 条）。不自动写盘。
    QString begin(OutputSession session);
    // 按 id 替换；找不到返回 false。不自动写盘。
    bool update(const OutputSession& session);
    // 按 id 替换并把 status=Recording 视为调用方错误（保持传入状态）；不自动写盘。
    // 实现上只做按 id 替换，不会擅自把 Recording 改成 Completed。
    bool finish(const OutputSession& session);
    void clear(); // 只清内存
    int capacity() const; // 80

private:
    QString filePath_;
    QVector<OutputSession> sessions_;
};

} // namespace labbeam
