#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QVector>

namespace labbeam {

// 日志级别：与 logging.cpp 使用 qFormatLogMessage 写出的 type 对应，
// 其中 fatal 归入 Critical（界面显示为"错误"）。
enum class LogLevel { Debug, Info, Warning, Critical };

// 一条日志（对应 capture.log 中的一个物理行）。无法匹配前缀的行
// 会作为续行/原文保留：timestampValid=false、level=Info、message=原始行。
struct LogEntry {
    QDateTime timestamp;        // 本地时间；无法解析时为无效 QDateTime
    LogLevel level = LogLevel::Info;
    QString message;            // 去掉时间戳/级别前缀后的消息体
    bool timestampValid = false;
};

// 级别中文标签：调试 / 信息 / 警告 / 错误。
QString logLevelLabel(LogLevel level);

// 解析单行日志（`[2026-12-27 04:18:34.115] [info] message`）。
// 解析成功返回 true；失败时仍会填充 entry（原文保留、timestampValid=false）。
bool parseLogLine(const QString& line, LogEntry* entry);

// 日志文件尾随读取器。每次读取都从 offset_（尚未成行的半行行首，或文件末尾）
// 开始，因此半行、UTF-8 多字节字符被写入过程截断等情况都不会丢数据或乱码。
class LogTailReader {
public:
    explicit LogTailReader(QString filePath = {});
    void setFilePath(const QString& path);
    QString filePath() const;

    // 加载文件末尾最多 maxLines 行完整日志，并把读取偏移定位到文件末尾。
    // 若最后一行尚未以换行结束（写入中的半行），偏移停在该行行首，
    // 后续 readNew() 再读取它。返回解析出的条目（旧→新）。
    // 文件不存在不算错误；读取错误写入 *error 并返回空。
    QVector<LogEntry> loadRecent(int maxLines, QString* error = nullptr);

    // 从上次偏移读取新增的完整行；文件被截断/替换时重置偏移并从头读取。
    // 返回解析出的条目（旧→新）。不完整行留待下次。
    // 文件不存在不算错误；读取错误写入 *error 并返回空。
    QVector<LogEntry> readNew(QString* error = nullptr);

    void reset(); // 清空偏移与半行缓存，不读文件
private:
    QString filePath_;
    qint64 offset_ = 0;
    QString pending_; // 尚未遇到换行的半行
    // 已消费内容（[0, offset_)）开头若干字节的快照，用于识别文件被替换。
    // 属于实现细节，不参与对外接口。
    QByteArray headSignature_;
};

} // namespace labbeam
