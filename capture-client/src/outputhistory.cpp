#include "outputhistory.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUuid>
#include <QtGlobal>

#include <utility>

namespace labbeam {
namespace {

constexpr int kCapacity = 80;
constexpr int kFormatVersion = 1;
constexpr int kDefaultOutputWidth = 1280;
constexpr int kDefaultOutputHeight = 720;

void setError(QString* error, const QString& message)
{
    if (error) {
        *error = message;
    }
}

QString formatPath(const QString& path)
{
    return QDir::toNativeSeparators(path);
}

QString outputKindToJson(OutputKind kind)
{
    return kind == OutputKind::Rtmp ? QStringLiteral("rtmp") : QStringLiteral("local_flv");
}

bool outputKindFromJson(const QString& text, OutputKind* kind)
{
    // 容忍常见写法的差异（大小写、下划线/连字符）。
    QString key = text.trimmed().toLower();
    key.remove(QLatin1Char('_'));
    key.remove(QLatin1Char('-'));
    if (key == QLatin1String("localflv") || key == QLatin1String("flv")
        || key == QLatin1String("local")) {
        *kind = OutputKind::LocalFlv;
        return true;
    }
    if (key == QLatin1String("rtmp")) {
        *kind = OutputKind::Rtmp;
        return true;
    }
    return false;
}

QString outputStatusToJson(OutputStatus status)
{
    switch (status) {
    case OutputStatus::Recording:
        return QStringLiteral("recording");
    case OutputStatus::Completed:
        return QStringLiteral("completed");
    case OutputStatus::Failed:
        return QStringLiteral("failed");
    case OutputStatus::Interrupted:
        return QStringLiteral("interrupted");
    }
    return QStringLiteral("interrupted");
}

bool outputStatusFromJson(const QString& text, OutputStatus* status)
{
    const QString key = text.trimmed().toLower();
    if (key == QLatin1String("recording")) {
        *status = OutputStatus::Recording;
        return true;
    }
    if (key == QLatin1String("completed")) {
        *status = OutputStatus::Completed;
        return true;
    }
    if (key == QLatin1String("failed")) {
        *status = OutputStatus::Failed;
        return true;
    }
    if (key == QLatin1String("interrupted")) {
        *status = OutputStatus::Interrupted;
        return true;
    }
    return false;
}

// 写出 UTC ISO 时间（带毫秒和 Z）。
QString formatUtc(const QDateTime& time)
{
    return time.toUTC().toString(Qt::ISODateWithMs);
}

// 解析 JSON 中的 UTC 时间；缺少时区信息时按 UTC 解释。
QDateTime parseUtc(const QJsonValue& value)
{
    if (!value.isString()) {
        return QDateTime();
    }
    const QString text = value.toString().trimmed();
    if (text.isEmpty()) {
        return QDateTime();
    }
    QDateTime parsed = QDateTime::fromString(text, Qt::ISODateWithMs);
    if (!parsed.isValid()) {
        parsed = QDateTime::fromString(text, Qt::ISODate);
    }
    if (!parsed.isValid()) {
        return QDateTime();
    }
    // 判断字符串是否带时区：Z 或时间部分的 +/- 偏移。
    const bool hasZone = text.endsWith(QLatin1Char('Z'), Qt::CaseInsensitive)
                         || text.contains(QLatin1Char('+'))
                         || text.mid(10).contains(QLatin1Char('-'));
    if (!hasZone) {
        // 无时区信息：把日期时间字段直接当作 UTC，而不是本机时区。
        return QDateTime(parsed.date(), parsed.time(), QTimeZone::UTC);
    }
    return parsed.toUTC();
}

QJsonValue timeToJson(const QDateTime& time)
{
    if (!time.isValid()) {
        return QJsonValue(QJsonValue::Null);
    }
    return QJsonValue(formatUtc(time));
}

QString stringValue(const QJsonObject& object, const char* key)
{
    return object.value(QLatin1String(key)).toString();
}

// 读取无符号整数字段；缺失或类型不符时回退到默认值。
quint64 uint64Value(const QJsonObject& object, const char* key, bool* badType = nullptr)
{
    const QJsonValue value = object.value(QLatin1String(key));
    if (value.isUndefined() || value.isNull()) {
        return 0;
    }
    if (value.isDouble()) {
        const double number = value.toDouble();
        if (number <= 0.0) {
            return 0;
        }
        // 超过 2^53 的整数在 JSON 双精度中无法精确表示，按 double 截断即可。
        return static_cast<quint64>(number);
    }
    if (badType) {
        *badType = true;
    }
    return 0;
}

int intValue(const QJsonObject& object, const char* key)
{
    const QJsonValue value = object.value(QLatin1String(key));
    if (value.isDouble()) {
        return value.toInt();
    }
    return 0;
}

bool boolValue(const QJsonObject& object, const char* key)
{
    return object.value(QLatin1String(key)).toBool(false);
}

QJsonObject sessionToJson(const OutputSession& session)
{
    QJsonObject object;
    object.insert(QStringLiteral("id"), session.id);
    object.insert(QStringLiteral("kind"), outputKindToJson(session.kind));
    object.insert(QStringLiteral("target"), session.target);
    object.insert(QStringLiteral("startedAt"), timeToJson(session.startedAt));
    object.insert(QStringLiteral("endedAt"), timeToJson(session.endedAt));
    object.insert(QStringLiteral("status"), outputStatusToJson(session.status));
    object.insert(QStringLiteral("durationSeconds"), session.durationSeconds);
    object.insert(QStringLiteral("framesEncoded"), static_cast<double>(session.framesEncoded));
    object.insert(QStringLiteral("packetsWritten"), static_cast<double>(session.packetsWritten));
    object.insert(QStringLiteral("bytesWritten"), static_cast<double>(session.bytesWritten));
    object.insert(QStringLiteral("fileBytes"), static_cast<double>(session.fileBytes));
    object.insert(QStringLiteral("rawDropped"), static_cast<double>(session.rawDropped));
    object.insert(QStringLiteral("packetDropped"), static_cast<double>(session.packetDropped));
    object.insert(QStringLiteral("audioPcmDropped"), static_cast<double>(session.audioPcmDropped));
    object.insert(QStringLiteral("timelineClamps"), static_cast<double>(session.timelineClamps));
    object.insert(QStringLiteral("audioActive"), session.audioActive);
    object.insert(QStringLiteral("audioFramesEncoded"),
                  static_cast<double>(session.audioFramesEncoded));
    object.insert(QStringLiteral("audioPacketsWritten"),
                  static_cast<double>(session.audioPacketsWritten));
    object.insert(QStringLiteral("captureWidth"), session.captureWidth);
    object.insert(QStringLiteral("captureHeight"), session.captureHeight);
    object.insert(QStringLiteral("fps"), session.fps);
    object.insert(QStringLiteral("outputWidth"), session.outputWidth);
    object.insert(QStringLiteral("outputHeight"), session.outputHeight);
    object.insert(QStringLiteral("error"), session.error);
    return object;
}

// 把 JSON 对象还原为 OutputSession。id、startedAt、kind、status 是必需字段，
// 缺失或非法时视为坏条目并跳过；其余字段缺失时使用默认值。
bool sessionFromJson(const QJsonObject& object, OutputSession* session, QString* reason)
{
    const QJsonValue idValue = object.value(QStringLiteral("id"));
    const QString id = idValue.isString() ? idValue.toString().trimmed() : QString();
    if (id.isEmpty()) {
        *reason = QStringLiteral("缺少有效的 id");
        return false;
    }

    const QDateTime startedAt = parseUtc(object.value(QStringLiteral("startedAt")));
    if (!startedAt.isValid()) {
        *reason = QStringLiteral("缺少有效的 startedAt");
        return false;
    }

    const QJsonValue kindValue = object.value(QStringLiteral("kind"));
    OutputKind kind = OutputKind::LocalFlv;
    if (!kindValue.isString() || !outputKindFromJson(kindValue.toString(), &kind)) {
        *reason = QStringLiteral("kind 字段无效");
        return false;
    }

    const QJsonValue statusValue = object.value(QStringLiteral("status"));
    OutputStatus status = OutputStatus::Interrupted;
    if (!statusValue.isString() || !outputStatusFromJson(statusValue.toString(), &status)) {
        *reason = QStringLiteral("status 字段无效");
        return false;
    }

    OutputSession result;
    result.id = id;
    result.kind = kind;
    result.target = stringValue(object, "target");
    result.startedAt = startedAt;
    result.endedAt = parseUtc(object.value(QStringLiteral("endedAt")));
    result.status = status;
    const QJsonValue duration = object.value(QStringLiteral("durationSeconds"));
    result.durationSeconds = duration.isDouble() ? duration.toDouble() : 0.0;
    result.framesEncoded = uint64Value(object, "framesEncoded");
    result.packetsWritten = uint64Value(object, "packetsWritten");
    result.bytesWritten = uint64Value(object, "bytesWritten");
    result.fileBytes = uint64Value(object, "fileBytes");
    result.rawDropped = uint64Value(object, "rawDropped");
    result.packetDropped = uint64Value(object, "packetDropped");
    result.audioPcmDropped = uint64Value(object, "audioPcmDropped");
    result.timelineClamps = uint64Value(object, "timelineClamps");
    result.audioActive = boolValue(object, "audioActive");
    result.audioFramesEncoded = uint64Value(object, "audioFramesEncoded");
    result.audioPacketsWritten = uint64Value(object, "audioPacketsWritten");
    result.captureWidth = intValue(object, "captureWidth");
    result.captureHeight = intValue(object, "captureHeight");
    result.fps = intValue(object, "fps");
    result.outputWidth = intValue(object, "outputWidth");
    result.outputHeight = intValue(object, "outputHeight");
    result.error = stringValue(object, "error");
    *session = result;
    return true;
}

} // namespace

QString outputKindLabel(OutputKind kind)
{
    switch (kind) {
    case OutputKind::LocalFlv:
        return QStringLiteral("本地 FLV");
    case OutputKind::Rtmp:
        return QStringLiteral("RTMP 推流");
    }
    return QStringLiteral("本地 FLV");
}

QString outputStatusLabel(OutputStatus status)
{
    switch (status) {
    case OutputStatus::Recording:
        return QStringLiteral("进行中");
    case OutputStatus::Completed:
        return QStringLiteral("已完成");
    case OutputStatus::Failed:
        return QStringLiteral("失败");
    case OutputStatus::Interrupted:
        return QStringLiteral("异常中断");
    }
    return QStringLiteral("异常中断");
}

QString OutputHistoryStore::defaultFilePath()
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (directory.isEmpty()) {
        return QString();
    }
    return QDir(directory).filePath(QStringLiteral("output-history.json"));
}

OutputHistoryStore::OutputHistoryStore(QString filePath)
    : filePath_(filePath.isEmpty() ? defaultFilePath() : std::move(filePath))
{
}

bool OutputHistoryStore::load(QString* error, bool* changed)
{
    if (error) {
        error->clear();
    }
    if (changed) {
        *changed = false;
    }
    sessions_.clear();

    if (filePath_.isEmpty()) {
        setError(error, QStringLiteral("未设置输出历史文件路径"));
        return false;
    }

    const QFileInfo info(filePath_);
    if (!info.exists()) {
        // 首次运行没有历史文件属正常情况：空历史、不报错。
        return true;
    }
    if (!info.isFile()) {
        setError(error, QStringLiteral("输出历史路径不是文件：%1").arg(formatPath(filePath_)));
        return false;
    }

    QFile file(filePath_);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(error, QStringLiteral("无法打开输出历史文件 %1：%2")
                            .arg(formatPath(filePath_), file.errorString()));
        return false;
    }
    const QByteArray data = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        setError(error, QStringLiteral("读取输出历史文件 %1 失败：%2")
                            .arg(formatPath(filePath_), file.errorString()));
        return false;
    }
    // 先关闭读取句柄：Windows 上 QSaveFile 原子替换时不能有同进程未关闭的读句柄。
    file.close();

    if (data.trimmed().isEmpty()) {
        setError(error, QStringLiteral("输出历史文件为空或已损坏：%1").arg(formatPath(filePath_)));
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        setError(error, QStringLiteral("输出历史文件格式损坏：%1（%2）")
                            .arg(formatPath(filePath_),
                                 parseError.error != QJsonParseError::NoError
                                     ? parseError.errorString()
                                     : QStringLiteral("顶层不是 JSON 对象")));
        return false;
    }

    const QJsonObject root = document.object();
    QStringList problems;
    bool malformed = false;

    const QJsonValue versionValue = root.value(QStringLiteral("version"));
    if (versionValue.isUndefined()) {
        malformed = true;
        problems.append(QStringLiteral("缺少 version 字段"));
    } else if (!versionValue.isDouble() || versionValue.toInt(-1) != kFormatVersion) {
        malformed = true;
        problems.append(QStringLiteral("不支持的 version（期望 1）"));
    }

    const QJsonValue sessionsValue = root.value(QStringLiteral("sessions"));
    if (!sessionsValue.isArray()) {
        problems.append(QStringLiteral("缺少 sessions 数组"));
        setError(error, QStringLiteral("输出历史文件存在问题：%1").arg(problems.join(QStringLiteral("；"))));
        return false;
    }

    bool interrupted = false;
    int skipped = 0;
    const QJsonArray array = sessionsValue.toArray();
    for (const QJsonValue& value : array) {
        if (!value.isObject()) {
            ++skipped;
            malformed = true;
            continue;
        }
        OutputSession session;
        QString reason;
        if (!sessionFromJson(value.toObject(), &session, &reason)) {
            ++skipped;
            malformed = true;
            continue;
        }
        if (session.status == OutputStatus::Recording) {
            // 上次退出时仍在进行中的会话：本次启动视为异常中断。
            session.status = OutputStatus::Interrupted;
            interrupted = true;
        }
        if (sessions_.size() < kCapacity) {
            sessions_.append(session);
        }
        // 文件里超过容量上限的旧记录静默裁掉，不算损坏。
    }

    if (skipped > 0) {
        problems.append(QStringLiteral("已跳过 %1 个无效条目").arg(skipped));
    }

    if (changed) {
        *changed = interrupted;
    }
    if (malformed) {
        setError(error, QStringLiteral("输出历史文件存在问题：%1")
                            .arg(problems.isEmpty() ? QStringLiteral("部分条目无效")
                                                    : problems.join(QStringLiteral("；"))));
        return false;
    }
    if (interrupted) {
        // 将旧的“进行中”会话立即持久化为“异常中断”，避免每次启动重复标记。
        QString saveError;
        if (!save(&saveError)) {
            setError(error, saveError);
            return false;
        }
    }
    return true;
}

bool OutputHistoryStore::save(QString* error) const
{
    if (error) {
        error->clear();
    }
    if (filePath_.isEmpty()) {
        setError(error, QStringLiteral("未设置输出历史文件路径"));
        return false;
    }

    const QFileInfo info(filePath_);
    const QString directory = info.absolutePath();
    if (!directory.isEmpty() && !QDir().mkpath(directory)) {
        setError(error, QStringLiteral("无法创建输出历史目录：%1").arg(formatPath(directory)));
        return false;
    }

    QJsonArray array;
    for (const OutputSession& session : sessions_) {
        array.append(sessionToJson(session));
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), kFormatVersion);
    root.insert(QStringLiteral("sessions"), array);
    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);

    // QSaveFile 先写临时文件，commit() 时原子替换目标文件。
    QSaveFile file(filePath_);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setError(error, QStringLiteral("无法写入输出历史文件 %1：%2")
                            .arg(formatPath(filePath_), file.errorString()));
        return false;
    }
    if (file.write(data) != data.size()) {
        const QString reason = file.errorString();
        file.cancelWriting();
        setError(error, QStringLiteral("写入输出历史文件 %1 失败：%2")
                            .arg(formatPath(filePath_), reason));
        return false;
    }
    if (!file.commit()) {
        setError(error, QStringLiteral("无法保存输出历史文件 %1：%2")
                            .arg(formatPath(filePath_), file.errorString()));
        return false;
    }
    return true;
}

QString OutputHistoryStore::filePath() const
{
    return filePath_;
}

const QVector<OutputSession>& OutputHistoryStore::sessions() const
{
    return sessions_;
}

OutputSession* OutputHistoryStore::find(const QString& id)
{
    for (OutputSession& session : sessions_) {
        if (session.id == id) {
            return &session;
        }
    }
    return nullptr;
}

const OutputSession* OutputHistoryStore::find(const QString& id) const
{
    for (const OutputSession& session : sessions_) {
        if (session.id == id) {
            return &session;
        }
    }
    return nullptr;
}

QString OutputHistoryStore::begin(OutputSession session)
{
    if (session.id.trimmed().isEmpty()) {
        session.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    if (!session.startedAt.isValid()) {
        session.startedAt = QDateTime::currentDateTimeUtc();
    } else {
        session.startedAt = session.startedAt.toUTC();
    }
    // 新会话始终以"进行中"开始。
    session.status = OutputStatus::Recording;
    if (session.outputWidth <= 0) {
        session.outputWidth = kDefaultOutputWidth;
    }
    if (session.outputHeight <= 0) {
        session.outputHeight = kDefaultOutputHeight;
    }

    // 新会话插到最前，超出容量时裁掉末尾最旧的记录。
    sessions_.prepend(session);
    while (sessions_.size() > kCapacity) {
        sessions_.removeLast();
    }
    return session.id;
}

bool OutputHistoryStore::update(const OutputSession& session)
{
    for (OutputSession& existing : sessions_) {
        if (existing.id == session.id) {
            existing = session;
            return true;
        }
    }
    return false;
}

bool OutputHistoryStore::finish(const OutputSession& session)
{
    for (OutputSession& existing : sessions_) {
        if (existing.id == session.id) {
            // 按文档只做按 id 替换，不擅自改写 status；
            // 若调用方传入 status=Recording，属于调用方错误，原样保留。
            existing = session;
            return true;
        }
    }
    return false;
}

void OutputHistoryStore::clear()
{
    sessions_.clear();
}

int OutputHistoryStore::capacity() const
{
    return kCapacity;
}

} // namespace labbeam
