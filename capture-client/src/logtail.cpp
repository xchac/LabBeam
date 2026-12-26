#include "logtail.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTime>
#include <QTimeZone>
#include <QtGlobal>

#include <utility>

namespace labbeam {
namespace {

// 日志时间戳格式固定为 `yyyy-MM-dd HH:mm:ss.zzz`（23 个字符，本地时间）。
constexpr int kTimestampLength = 23;
// 用于识别文件替换的前缀快照长度。
constexpr qint64 kHeadSignatureBytes = 4096;
// loadRecent 反向扫描时每次读取的块大小。
constexpr qint64 kScanBlockBytes = 64 * 1024;

void setError(QString* error, const QString& message)
{
    if (error) {
        *error = message;
    }
}

// 去掉行尾的 CR/LF 以及文件开头的 UTF-8 BOM；日志行在内存中不带换行符。
QString normalizeLine(const QString& raw)
{
    QString text = raw;
    while (text.endsWith(QLatin1Char('\n')) || text.endsWith(QLatin1Char('\r'))) {
        text.chop(1);
    }
    if (text.startsWith(QChar(0xFEFF))) {
        text.remove(0, 1);
    }
    return text;
}

QString formatPath(const QString& path)
{
    return QDir::toNativeSeparators(path);
}

// 解析日志时间戳；格式不符或日期时间非法时返回无效 QDateTime。
QDateTime parseLocalTimestamp(const QString& text)
{
    if (text.size() != kTimestampLength || text.at(4) != QLatin1Char('-')
        || text.at(7) != QLatin1Char('-') || text.at(10) != QLatin1Char(' ')
        || text.at(13) != QLatin1Char(':') || text.at(16) != QLatin1Char(':')
        || text.at(19) != QLatin1Char('.')) {
        return QDateTime();
    }
    const QDate date = QDate::fromString(text.left(10), QStringLiteral("yyyy-MM-dd"));
    const QTime time = QTime::fromString(text.mid(11), QStringLiteral("HH:mm:ss.zzz"));
    if (!date.isValid() || !time.isValid()) {
        return QDateTime();
    }
    // 日志时间戳为本地时间。
    return QDateTime(date, time, QTimeZone::LocalTime);
}

LogLevel levelFromText(const QString& text)
{
    const QString level = text.trimmed().toLower();
    if (level == QLatin1String("debug")) {
        return LogLevel::Debug;
    }
    if (level == QLatin1String("warning")) {
        return LogLevel::Warning;
    }
    if (level == QLatin1String("critical") || level == QLatin1String("fatal")) {
        return LogLevel::Critical;
    }
    // info 及未知级别字符串统一按 Info 处理。
    return LogLevel::Info;
}

// 把已确认以 '\n' 结尾的一段字节按物理行解析为条目。
QVector<LogEntry> parseCompleteLines(const QByteArray& bytes)
{
    QVector<LogEntry> entries;
    qsizetype start = 0;
    while (start < bytes.size()) {
        const qsizetype newline = bytes.indexOf('\n', start);
        if (newline < 0) {
            break; // 调用方保证只传入完整行
        }
        const QString line = QString::fromUtf8(bytes.constData() + start, newline - start);
        LogEntry entry;
        parseLogLine(line, &entry);
        entries.append(entry);
        start = newline + 1;
    }
    return entries;
}

// 从 completeEnd 向前扫描，返回末尾 maxLines 个完整行窗口的起始字节偏移。
// completeEnd 必须是某个完整行结束后的位置（即其后到文件末尾是半行或为空）。
qint64 findRecentWindowStart(QFile& file, qint64 completeEnd, int maxLines)
{
    if (maxLines <= 0 || completeEnd <= 0) {
        return completeEnd;
    }
    // 需要找到窗口前一行末尾的换行符：从后往前数第 maxLines+1 个 '\n'。
    const qint64 targetNewlines = static_cast<qint64>(maxLines) + 1;
    qint64 newlinesSeen = 0;
    qint64 pos = completeEnd;
    while (pos > 0) {
        const qint64 blockStart = qMax<qint64>(0, pos - kScanBlockBytes);
        const qint64 length = pos - blockStart;
        if (!file.seek(blockStart)) {
            return -1;
        }
        const QByteArray block = file.read(length);
        if (block.size() != length || file.error() != QFileDevice::NoError) {
            return -1;
        }
        for (qsizetype i = block.size() - 1; i >= 0; --i) {
            if (block.at(i) == '\n') {
                ++newlinesSeen;
                if (newlinesSeen == targetNewlines) {
                    return blockStart + i + 1;
                }
            }
        }
        pos = blockStart;
    }
    return 0;
}

// 记录已消费前缀开头若干字节的快照，供下次 readNew 识别文件替换。
// 该操作为辅助手段：失败时只清空快照，不影响日志读取结果。
void refreshHeadSignature(QFile& file, qint64 consumed, QByteArray* signature)
{
    signature->clear();
    if (consumed <= 0) {
        return;
    }
    const qint64 bytes = qMin<qint64>(consumed, kHeadSignatureBytes);
    if (file.seek(0)) {
        const QByteArray head = file.read(bytes);
        if (head.size() == bytes) {
            *signature = head;
        }
    }
}

} // namespace

QString logLevelLabel(LogLevel level)
{
    switch (level) {
    case LogLevel::Debug:
        return QStringLiteral("调试");
    case LogLevel::Info:
        return QStringLiteral("信息");
    case LogLevel::Warning:
        return QStringLiteral("警告");
    case LogLevel::Critical:
        return QStringLiteral("错误");
    }
    return QStringLiteral("信息");
}

bool parseLogLine(const QString& line, LogEntry* entry)
{
    if (!entry) {
        return false;
    }

    // 先按无效行初始化，保证失败时调用方拿到的仍是一条可显示的原文条目。
    entry->timestamp = QDateTime();
    entry->level = LogLevel::Info;
    entry->message = normalizeLine(line);
    entry->timestampValid = false;

    const QString text = entry->message;
    if (!text.startsWith(QLatin1Char('['))) {
        return false;
    }
    const qsizetype closeTimestamp = text.indexOf(QLatin1Char(']'), 1);
    if (closeTimestamp < 0) {
        return false;
    }
    // 时间戳括号之后必须恰好是 " ["，再跟级别括号。
    if (closeTimestamp + 2 >= text.size() || text.at(closeTimestamp + 1) != QLatin1Char(' ')
        || text.at(closeTimestamp + 2) != QLatin1Char('[')) {
        return false;
    }
    const qsizetype closeLevel = text.indexOf(QLatin1Char(']'), closeTimestamp + 3);
    if (closeLevel < 0) {
        return false;
    }

    const QDateTime timestamp = parseLocalTimestamp(text.mid(1, closeTimestamp - 1));
    if (!timestamp.isValid()) {
        return false;
    }

    // 级别括号之后：文件末尾（空消息）或一个空格加消息体。
    QString message;
    if (closeLevel + 1 < text.size()) {
        if (text.at(closeLevel + 1) != QLatin1Char(' ')) {
            return false;
        }
        message = text.mid(closeLevel + 2);
    }

    entry->timestamp = timestamp;
    entry->level = levelFromText(text.mid(closeTimestamp + 3, closeLevel - closeTimestamp - 3));
    entry->message = message;
    entry->timestampValid = true;
    return true;
}

LogTailReader::LogTailReader(QString filePath)
    : filePath_(std::move(filePath))
{
}

void LogTailReader::setFilePath(const QString& path)
{
    if (filePath_ != path) {
        filePath_ = path;
        reset();
    }
}

QString LogTailReader::filePath() const
{
    return filePath_;
}

void LogTailReader::reset()
{
    offset_ = 0;
    pending_.clear();
    headSignature_.clear();
}

QVector<LogEntry> LogTailReader::loadRecent(int maxLines, QString* error)
{
    if (error) {
        error->clear();
    }
    reset();

    QVector<LogEntry> entries;
    if (filePath_.isEmpty()) {
        return entries;
    }

    const QFileInfo info(filePath_);
    if (!info.exists()) {
        return entries; // 文件不存在不算错误
    }
    if (!info.isFile()) {
        setError(error, QStringLiteral("日志路径不是文件：%1").arg(formatPath(filePath_)));
        return entries;
    }

    QFile file(filePath_);
    if (!file.open(QIODevice::ReadOnly)) {
        if (!QFileInfo::exists(filePath_)) {
            return entries; // 检查与打开之间文件被删除，仍按不存在处理
        }
        setError(error, QStringLiteral("无法打开日志文件 %1：%2")
                            .arg(formatPath(filePath_), file.errorString()));
        return entries;
    }

    const qint64 size = file.size();
    if (size <= 0) {
        return entries;
    }

    // 文件末尾若没有换行，则最后一行是写入中的半行；completeEnd 即该半行的行首。
    qint64 completeEnd = size;
    if (!file.seek(size - 1)) {
        setError(error, QStringLiteral("读取日志文件 %1 失败：%2")
                            .arg(formatPath(filePath_), file.errorString()));
        reset();
        return entries;
    }
    const QByteArray lastByte = file.read(1);
    if (lastByte.size() != 1 || file.error() != QFileDevice::NoError) {
        setError(error, QStringLiteral("读取日志文件 %1 失败：%2")
                            .arg(formatPath(filePath_), file.errorString()));
        reset();
        return entries;
    }
    if (lastByte.at(0) != '\n') {
        // 从末尾向前找最后一个换行。
        completeEnd = 0;
        qint64 pos = size;
        bool found = false;
        while (pos > 0 && !found) {
            const qint64 blockStart = qMax<qint64>(0, pos - kScanBlockBytes);
            const qint64 length = pos - blockStart;
            if (!file.seek(blockStart)) {
                setError(error, QStringLiteral("读取日志文件 %1 失败：%2")
                                    .arg(formatPath(filePath_), file.errorString()));
                reset();
                return entries;
            }
            const QByteArray block = file.read(length);
            if (block.size() != length || file.error() != QFileDevice::NoError) {
                setError(error, QStringLiteral("读取日志文件 %1 失败：%2")
                                    .arg(formatPath(filePath_), file.errorString()));
                reset();
                return entries;
            }
            const qsizetype newline = block.lastIndexOf('\n');
            if (newline >= 0) {
                completeEnd = blockStart + newline + 1;
                found = true;
            }
            pos = blockStart;
        }
    }

    // 半行内容只做缓存展示；readNew 会从 offset_（半行行首）重新读取原始字节。
    if (completeEnd < size) {
        if (!file.seek(completeEnd)) {
            setError(error, QStringLiteral("读取日志文件 %1 失败：%2")
                                .arg(formatPath(filePath_), file.errorString()));
            reset();
            return entries;
        }
        const QByteArray tail = file.read(size - completeEnd);
        if (tail.size() != size - completeEnd || file.error() != QFileDevice::NoError) {
            setError(error, QStringLiteral("读取日志文件 %1 失败：%2")
                                .arg(formatPath(filePath_), file.errorString()));
            reset();
            return entries;
        }
        pending_ = QString::fromUtf8(tail);
    }

    qint64 windowStart = completeEnd;
    if (maxLines > 0 && completeEnd > 0) {
        windowStart = findRecentWindowStart(file, completeEnd, maxLines);
        if (windowStart < 0) {
            setError(error, QStringLiteral("读取日志文件 %1 失败：%2")
                                .arg(formatPath(filePath_), file.errorString()));
            reset();
            return entries;
        }
    }

    if (windowStart < completeEnd && completeEnd > 0) {
        const qint64 length = completeEnd - windowStart;
        if (!file.seek(windowStart)) {
            setError(error, QStringLiteral("读取日志文件 %1 失败：%2")
                                .arg(formatPath(filePath_), file.errorString()));
            reset();
            return entries;
        }
        const QByteArray window = file.read(length);
        if (window.size() != length || file.error() != QFileDevice::NoError) {
            setError(error, QStringLiteral("读取日志文件 %1 失败：%2")
                                .arg(formatPath(filePath_), file.errorString()));
            reset();
            return entries;
        }
        entries = parseCompleteLines(window);
    }

    // readNew 从半行行首（或文件末尾）继续；此前的字节视为已消费。
    offset_ = completeEnd;
    refreshHeadSignature(file, offset_, &headSignature_);
    return entries;
}

QVector<LogEntry> LogTailReader::readNew(QString* error)
{
    if (error) {
        error->clear();
    }

    QVector<LogEntry> entries;
    if (filePath_.isEmpty()) {
        return entries;
    }

    const QFileInfo info(filePath_);
    if (!info.exists()) {
        // 文件被删除时忘记旧偏移，之后重建的文件从头读取。
        reset();
        return entries; // 文件不存在不算错误
    }
    if (!info.isFile()) {
        setError(error, QStringLiteral("日志路径不是文件：%1").arg(formatPath(filePath_)));
        return entries;
    }

    QFile file(filePath_);
    if (!file.open(QIODevice::ReadOnly)) {
        if (!QFileInfo::exists(filePath_)) {
            reset();
            return entries;
        }
        setError(error, QStringLiteral("无法打开日志文件 %1：%2")
                            .arg(formatPath(filePath_), file.errorString()));
        return entries;
    }

    const qint64 size = file.size();
    bool restart = false;

    // 截断：文件比已消费的位置还短。
    if (offset_ > 0 && size < offset_) {
        restart = true;
    } else if (offset_ > 0 && !headSignature_.isEmpty()) {
        // 替换：已消费前缀的开头字节与上次快照不一致。
        if (file.seek(0)) {
            const QByteArray head = file.read(headSignature_.size());
            if (head != headSignature_) {
                restart = true;
            }
        }
    }
    if (restart) {
        offset_ = 0;
        pending_.clear();
        headSignature_.clear();
    }

    // 没有新增字节（含半行被截掉、只剩已消费内容的情况）：清空半行缓存即可。
    if (size <= offset_) {
        pending_.clear();
        return entries;
    }

    if (!file.seek(offset_)) {
        setError(error, QStringLiteral("读取日志文件 %1 失败：%2")
                            .arg(formatPath(filePath_), file.errorString()));
        return entries;
    }
    const qint64 available = size - offset_;
    if (available <= 0) {
        pending_.clear();
        return entries;
    }
    const QByteArray chunk = file.read(available);
    if (chunk.size() != available || file.error() != QFileDevice::NoError) {
        setError(error, QStringLiteral("读取日志文件 %1 失败：%2")
                            .arg(formatPath(filePath_), file.errorString()));
        return entries;
    }

    const qsizetype lastNewline = chunk.lastIndexOf('\n');
    if (lastNewline < 0) {
        // 仍然只有半行：偏移停在该行行首，等下一次读取重新处理整行。
        pending_ = QString::fromUtf8(chunk);
        return entries;
    }

    // 只有以换行结束的完整行才推进偏移，尾部半行留待下次。
    const qint64 completeBytes = static_cast<qint64>(lastNewline) + 1;
    entries = parseCompleteLines(chunk.left(completeBytes));
    offset_ += completeBytes;
    pending_ = QString::fromUtf8(chunk.mid(completeBytes));
    refreshHeadSignature(file, offset_, &headSignature_);
    return entries;
}

} // namespace labbeam
