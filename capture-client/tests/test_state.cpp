// 阶段 1D 数据层单元测试：日志尾随（logtail）与输出历史（outputhistory）。
// 仅依赖 QtCore；不启动界面、不访问网络。
//
// 由 CMake 的 `labbeam_state_tests` 目标构建（CTest：state_tests）；运行：
//   ctest --test-dir capture-client/build-state -R state_tests --output-on-failure

#include "logtail.h"
#include "outputhistory.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QTime>
#include <QTimeZone>
#include <QUuid>

#include <cmath>
#include <cstdio>
#include <string>

using namespace labbeam;

namespace {

int g_failures = 0;
QString g_workRoot;

void check(bool condition, const char* expression, int line)
{
    if (!condition) {
        ++g_failures;
        std::printf("FAIL line %d: %s\n", line, expression);
    }
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

void checkEqual(const QString& actual, const QString& expected, const char* what, int line)
{
    if (actual != expected) {
        ++g_failures;
        std::printf("FAIL line %d: %s\n  expected: %s\n  actual:   %s\n", line, what,
                    expected.toUtf8().constData(), actual.toUtf8().constData());
    }
}

#define CHECK_EQ(actual, expected) checkEqual((actual), (expected), #actual, __LINE__)

void checkNear(double actual, double expected, double tolerance, const char* what, int line)
{
    if (std::abs(actual - expected) > tolerance) {
        ++g_failures;
        std::printf("FAIL line %d: %s (expected %.6f, got %.6f)\n", line, what, expected, actual);
    }
}

#define CHECK_NEAR(actual, expected, tolerance) \
    checkNear((actual), (expected), (tolerance), #actual, __LINE__)

// 测试文件统一放在当前工作目录下的唯一目录，结束时由 main 清理。
QString testDir(const QString& name)
{
    const QString path = QDir(g_workRoot).filePath(name);
    if (!QDir().mkpath(path)) {
        ++g_failures;
        std::printf("FAIL: cannot create test directory %s\n", path.toUtf8().constData());
    }
    return path;
}

void writeFile(const QString& path, const QByteArray& data, bool append = false)
{
    const QString parent = QFileInfo(path).absolutePath();
    if (!parent.isEmpty()) {
        QDir().mkpath(parent);
    }
    QFile file(path);
    const QIODevice::OpenMode mode =
        append ? (QIODevice::WriteOnly | QIODevice::Append) : (QIODevice::WriteOnly | QIODevice::Truncate);
    if (!file.open(mode) || file.write(data) != data.size()) {
        ++g_failures;
        std::printf("FAIL: cannot write test file %s\n", path.toUtf8().constData());
    }
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        ++g_failures;
        std::printf("FAIL: cannot read test file %s\n", path.toUtf8().constData());
        return QByteArray();
    }
    return file.readAll();
}

QDateTime utcTime(int hour, int minute, int second, int millisecond)
{
    return QDateTime(QDate(2026, 12, 27), QTime(hour, minute, second, millisecond), QTimeZone::UTC);
}

QDateTime localTime(int hour, int minute, int second, int millisecond)
{
    return QDateTime(QDate(2026, 12, 27), QTime(hour, minute, second, millisecond), QTimeZone::LocalTime);
}

QString logLine(int hour, int minute, int second, const QString& level, const QString& message)
{
    const QString timestamp = QStringLiteral("2026-12-27 %1:%2:%3.115")
                                  .arg(hour, 2, 10, QLatin1Char('0'))
                                  .arg(minute, 2, 10, QLatin1Char('0'))
                                  .arg(second, 2, 10, QLatin1Char('0'));
    return QStringLiteral("[%1] [%2] %3").arg(timestamp, level, message);
}

QString indexedLogLine(int index)
{
    return QStringLiteral("[2026-12-27 04:18:34.115] [info] 第 %1 行").arg(index);
}

// ---------------------------------------------------------------------------
// logtail：单行解析
// ---------------------------------------------------------------------------

void testParseLogLine()
{
    LogEntry entry;

    // 基本格式：时间戳（本地时间）、级别、消息体（含中文）。
    CHECK(parseLogLine(QStringLiteral("[2026-12-27 04:18:34.115] [info] 你好，LabBeam"), &entry));
    CHECK(entry.timestampValid);
    CHECK(entry.timestamp.isValid());
    CHECK(entry.timestamp == localTime(4, 18, 34, 115));
    CHECK(entry.timestamp.timeRepresentation() == QTimeZone::LocalTime);
    CHECK(entry.level == LogLevel::Info);
    CHECK_EQ(entry.message, QStringLiteral("你好，LabBeam"));

    // 级别映射：debug / info / warning / critical / fatal，未知级别按 Info。
    struct LevelCase {
        const char* token;
        LogLevel expected;
    };
    const LevelCase levelCases[] = {
        {"debug", LogLevel::Debug},
        {"info", LogLevel::Info},
        {"warning", LogLevel::Warning},
        {"critical", LogLevel::Critical},
        {"fatal", LogLevel::Critical},
        {"unknown-level", LogLevel::Info},
    };
    for (const LevelCase& levelCase : levelCases) {
        const QString line = QStringLiteral("[2026-12-27 04:18:34.115] [%1] 级别测试")
                                 .arg(QLatin1String(levelCase.token));
        CHECK(parseLogLine(line, &entry));
        CHECK(entry.timestampValid);
        CHECK(entry.level == levelCase.expected);
        CHECK_EQ(entry.message, QStringLiteral("级别测试"));
    }
    // 大小写不敏感；fatal 归入 Critical。
    CHECK(parseLogLine(QStringLiteral("[2026-12-27 04:18:34.115] [FATAL] 大写"), &entry));
    CHECK(entry.level == LogLevel::Critical);
    CHECK(parseLogLine(QStringLiteral("[2026-12-27 04:18:34.115] [Warning] 混合大小写"), &entry));
    CHECK(entry.level == LogLevel::Warning);

    // 消息体保留前导空格、方括号与 timestamp 形状的文本。
    CHECK(parseLogLine(QStringLiteral("[2026-12-27 04:18:34.115] [info]  两个空格开头"), &entry));
    CHECK_EQ(entry.message, QStringLiteral(" 两个空格开头"));
    CHECK(parseLogLine(QStringLiteral("[2026-12-27 04:18:34.115] [info] [内容] 带着方括号"), &entry));
    CHECK_EQ(entry.message, QStringLiteral("[内容] 带着方括号"));

    // 空消息体（标准格式末尾有一个空格）。
    CHECK(parseLogLine(QStringLiteral("[2026-12-27 04:18:34.115] [info] "), &entry));
    CHECK(entry.timestampValid);
    CHECK(entry.message.isEmpty());

    // 行尾 CR/LF 不属于消息体（Windows 文本模式下日志可能带 CRLF）。
    CHECK(parseLogLine(QStringLiteral("[2026-12-27 04:18:34.115] [info] 回车\r\n"), &entry));
    CHECK_EQ(entry.message, QStringLiteral("回车"));

    // 无效行：返回 false，原文保留，按 Info 处理且时间戳无效。
    CHECK(!parseLogLine(QStringLiteral("普通续行文本"), &entry));
    CHECK(!entry.timestampValid);
    CHECK(!entry.timestamp.isValid());
    CHECK(entry.level == LogLevel::Info);
    CHECK_EQ(entry.message, QStringLiteral("普通续行文本"));

    CHECK(!parseLogLine(QStringLiteral("[2026-12-27 04:18:34.115] info 缺少级别括号"), &entry));
    CHECK(!entry.timestampValid);
    CHECK_EQ(entry.message, QStringLiteral("[2026-12-27 04:18:34.115] info 缺少级别括号"));

    CHECK(!parseLogLine(QStringLiteral("[不是时间戳] [info] 消息"), &entry));
    CHECK(!entry.timestampValid);
    CHECK_EQ(entry.message, QStringLiteral("[不是时间戳] [info] 消息"));

    CHECK(!parseLogLine(QStringLiteral("[2026-13-40 25:61:61.000] [info] 非法时间"), &entry));
    CHECK(!entry.timestampValid);
    CHECK_EQ(entry.message, QStringLiteral("[2026-13-40 25:61:61.000] [info] 非法时间"));

    CHECK(!parseLogLine(QString(), &entry));
    CHECK(!entry.timestampValid);
    CHECK(entry.message.isEmpty());
    CHECK(entry.level == LogLevel::Info);

    // 空指针不崩溃。
    CHECK(!parseLogLine(QStringLiteral("[2026-12-27 04:18:34.115] [info] 空指针"), nullptr));

    // 中文标签。
    CHECK_EQ(logLevelLabel(LogLevel::Debug), QStringLiteral("调试"));
    CHECK_EQ(logLevelLabel(LogLevel::Info), QStringLiteral("信息"));
    CHECK_EQ(logLevelLabel(LogLevel::Warning), QStringLiteral("警告"));
    CHECK_EQ(logLevelLabel(LogLevel::Critical), QStringLiteral("错误"));
}

// ---------------------------------------------------------------------------
// logtail：loadRecent 取末尾 N 行、续行、CRLF、大文件反向扫描、半行定位
// ---------------------------------------------------------------------------

void testLoadRecent()
{
    const QString dir = testDir(QStringLiteral("logtail-load"));
    const QString path = QDir(dir).filePath(QStringLiteral("capture.log"));

    // 6 行：含四类级别、debug/fatal、中文、无效续行；以 CRLF 写入。
    const QStringList physical = {
        logLine(4, 18, 30, QStringLiteral("debug"), QStringLiteral("调试消息")),
        logLine(4, 18, 31, QStringLiteral("info"), QStringLiteral("第一行")),
        QStringLiteral("第二行（续行）"),
        logLine(4, 18, 32, QStringLiteral("warning"), QStringLiteral("警告消息")),
        logLine(4, 18, 33, QStringLiteral("critical"), QStringLiteral("严重错误")),
        logLine(4, 18, 34, QStringLiteral("fatal"), QStringLiteral("致命错误")),
        logLine(4, 18, 35, QStringLiteral("info"), QStringLiteral("收尾")),
    };
    writeFile(path, (physical.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n")).toUtf8());

    LogTailReader reader(path);
    CHECK_EQ(reader.filePath(), path);

    QString error = QStringLiteral("旧错误");
    QVector<LogEntry> entries = reader.loadRecent(100, &error);
    CHECK(error.isEmpty());
    CHECK(entries.size() == 7);
    if (entries.size() == 7) {
        CHECK(entries[0].level == LogLevel::Debug);
        CHECK_EQ(entries[0].message, QStringLiteral("调试消息"));
        CHECK(entries[0].timestamp == localTime(4, 18, 30, 115));
        CHECK(entries[1].level == LogLevel::Info);
        // 续行：原文保留、无效时间戳、按 Info 处理。
        CHECK(!entries[2].timestampValid);
        CHECK(!entries[2].timestamp.isValid());
        CHECK(entries[2].level == LogLevel::Info);
        CHECK_EQ(entries[2].message, QStringLiteral("第二行（续行）"));
        CHECK(entries[3].level == LogLevel::Warning);
        CHECK(entries[4].level == LogLevel::Critical);
        CHECK(entries[5].level == LogLevel::Critical);
        CHECK_EQ(entries[5].message, QStringLiteral("致命错误"));
        CHECK(entries[6].level == LogLevel::Info);
        CHECK_EQ(entries[6].message, QStringLiteral("收尾"));
        CHECK(entries[6].timestampValid);
    }

    // 只取末尾 2 行；顺序旧→新。
    entries = reader.loadRecent(2, &error);
    CHECK(error.isEmpty());
    CHECK(entries.size() == 2);
    if (entries.size() == 2) {
        CHECK_EQ(entries[0].message, QStringLiteral("致命错误"));
        CHECK_EQ(entries[1].message, QStringLiteral("收尾"));
    }

    // 末尾 3 行从 warning 之后的 critical 开始。
    entries = reader.loadRecent(3, &error);
    CHECK(entries.size() == 3);
    if (entries.size() == 3) {
        CHECK_EQ(entries[0].message, QStringLiteral("严重错误"));
        CHECK_EQ(entries[1].message, QStringLiteral("致命错误"));
        CHECK_EQ(entries[2].message, QStringLiteral("收尾"));
    }

    // maxLines=0：不返回条目，也不报错。
    entries = reader.loadRecent(0, &error);
    CHECK(entries.isEmpty());
    CHECK(error.isEmpty());

    // loadRecent 之后 readNew 从文件末尾继续，只返回新增行。
    CHECK(reader.loadRecent(3, &error).size() == 3);
    writeFile(path,
              (logLine(4, 18, 36, QStringLiteral("info"), QStringLiteral("新增一")) + QStringLiteral("\r\n"))
                  .toUtf8(),
              true);
    entries = reader.readNew(&error);
    CHECK(error.isEmpty());
    CHECK(entries.size() == 1);
    if (entries.size() == 1) {
        CHECK_EQ(entries[0].message, QStringLiteral("新增一"));
        CHECK(entries[0].timestampValid);
    }
    CHECK(reader.readNew(&error).isEmpty());

    // 不存在、空文件、空路径都不算错误。
    LogTailReader missing(QDir(dir).filePath(QStringLiteral("not-there.log")));
    error = QStringLiteral("旧错误");
    CHECK(missing.loadRecent(10, &error).isEmpty());
    CHECK(error.isEmpty());
    CHECK(missing.readNew(&error).isEmpty());
    CHECK(error.isEmpty());

    const QString emptyPath = QDir(dir).filePath(QStringLiteral("empty.log"));
    writeFile(emptyPath, QByteArray());
    LogTailReader emptyReader(emptyPath);
    CHECK(emptyReader.loadRecent(10, &error).isEmpty());
    CHECK(error.isEmpty());
    CHECK(emptyReader.readNew(&error).isEmpty());
    CHECK(error.isEmpty());
    CHECK(LogTailReader().loadRecent(10).isEmpty());

    // 大文件（超过 64KB 的反向扫描块）：只取末尾 7 行，跨越块边界。
    const QString bigPath = QDir(dir).filePath(QStringLiteral("big.log"));
    QByteArray big;
    for (int i = 0; i < 2000; ++i) {
        big += indexedLogLine(i).toUtf8();
        big += '\n';
    }
    CHECK(big.size() > 64 * 1024);
    writeFile(bigPath, big);
    LogTailReader bigReader(bigPath);
    entries = bigReader.loadRecent(7, &error);
    CHECK(error.isEmpty());
    CHECK(entries.size() == 7);
    if (entries.size() == 7) {
        CHECK_EQ(entries.first().message, QStringLiteral("第 1993 行"));
        CHECK_EQ(entries.last().message, QStringLiteral("第 1999 行"));
        CHECK(entries.first().timestampValid);
        CHECK_EQ(entries[3].message, QStringLiteral("第 1996 行"));
    }
    // 末尾 7 行之后继续追加，readNew 只返回新行。
    writeFile(bigPath, (indexedLogLine(2000) + QStringLiteral("\n")).toUtf8(), true);
    entries = bigReader.readNew(&error);
    CHECK(entries.size() == 1);
    if (entries.size() == 1) {
        CHECK_EQ(entries[0].message, QStringLiteral("第 2000 行"));
    }
}

void testLoadRecentHalves()
{
    const QString dir = testDir(QStringLiteral("logtail-halves"));

    // 文件末尾有写入中的半行：loadRecent 不返回半行；补全后 readNew 返回整行。
    // 故意把 UTF-8 截断在汉字中间，验证不会出现乱码或丢字。
    const QString partialFull = logLine(4, 18, 34, QStringLiteral("info"), QStringLiteral("半行消息"));
    const QByteArray fullBytes = partialFull.toUtf8();
    CHECK(fullBytes.size() > 4);
    const QByteArray head = fullBytes.left(fullBytes.size() - 4);
    const QByteArray rest = fullBytes.mid(fullBytes.size() - 4);

    const QString path = QDir(dir).filePath(QStringLiteral("half.log"));
    writeFile(path,
              ((logLine(4, 18, 33, QStringLiteral("info"), QStringLiteral("完整行")) + QStringLiteral("\n")).toUtf8())
                  + head);

    LogTailReader reader(path);
    QString error;
    QVector<LogEntry> entries = reader.loadRecent(10, &error);
    CHECK(error.isEmpty());
    CHECK(entries.size() == 1);
    if (entries.size() == 1) {
        CHECK_EQ(entries[0].message, QStringLiteral("完整行"));
    }
    // 半行还没写完，readNew 不应返回它。
    CHECK(reader.readNew(&error).isEmpty());
    CHECK(error.isEmpty());

    writeFile(path, rest + QByteArrayLiteral("\n"), true);
    entries = reader.readNew(&error);
    CHECK(error.isEmpty());
    CHECK(entries.size() == 1);
    if (entries.size() == 1) {
        CHECK(entries[0].timestampValid);
        CHECK_EQ(entries[0].message, QStringLiteral("半行消息"));
        CHECK(entries[0].timestamp == localTime(4, 18, 34, 115));
    }
    CHECK(reader.readNew(&error).isEmpty());

    // loadRecent 只取末尾 1 行且文件以半行结尾：偏移停在半行行首，
    // 之后 readNew 只返回补全的半行，不重复返回完整行。
    const QString path2 = QDir(dir).filePath(QStringLiteral("half2.log"));
    writeFile(path2,
              ((logLine(4, 18, 31, QStringLiteral("info"), QStringLiteral("甲")) + QStringLiteral("\n")
                + logLine(4, 18, 32, QStringLiteral("info"), QStringLiteral("乙")) + QStringLiteral("\n"))
                   .toUtf8())
                  + QByteArray("par"));
    LogTailReader reader2(path2);
    entries = reader2.loadRecent(1, &error);
    CHECK(error.isEmpty());
    CHECK(entries.size() == 1);
    if (entries.size() == 1) {
        CHECK_EQ(entries[0].message, QStringLiteral("乙"));
    }
    CHECK(reader2.readNew(&error).isEmpty());
    writeFile(path2, QByteArrayLiteral("tial\n"), true);
    entries = reader2.readNew(&error);
    CHECK(entries.size() == 1);
    if (entries.size() == 1) {
        CHECK(!entries[0].timestampValid);
        CHECK_EQ(entries[0].message, QStringLiteral("partial"));
    }
}

// ---------------------------------------------------------------------------
// logtail：readNew 增量、半行、CRLF、截断/替换/删除重建、reset、错误
// ---------------------------------------------------------------------------

void testReadNew()
{
    const QString dir = testDir(QStringLiteral("logtail-readnew"));

    // 增量读取：完整行、无效行、CRLF。
    const QString path = QDir(dir).filePath(QStringLiteral("incremental.log"));
    writeFile(path,
              ((logLine(4, 18, 30, QStringLiteral("debug"), QStringLiteral("一")) + QStringLiteral("\n")
                + logLine(4, 18, 31, QStringLiteral("warning"), QStringLiteral("二")) + QStringLiteral("\n"))
                   .toUtf8()));
    LogTailReader reader(path);
    QString error = QStringLiteral("旧错误");
    QVector<LogEntry> entries = reader.readNew(&error);
    CHECK(error.isEmpty());
    CHECK(entries.size() == 2);
    if (entries.size() == 2) {
        CHECK(entries[0].level == LogLevel::Debug);
        CHECK_EQ(entries[0].message, QStringLiteral("一"));
        CHECK(entries[1].level == LogLevel::Warning);
        CHECK_EQ(entries[1].message, QStringLiteral("二"));
    }
    CHECK(reader.readNew(&error).isEmpty());
    CHECK(error.isEmpty());

    writeFile(path,
              QStringLiteral("续行原文\r\n").toUtf8()
                  + (logLine(4, 18, 32, QStringLiteral("info"), QStringLiteral("三")) + QStringLiteral("\r\n")).toUtf8(),
              true);
    entries = reader.readNew(&error);
    CHECK(entries.size() == 2);
    if (entries.size() == 2) {
        CHECK(!entries[0].timestampValid);
        CHECK_EQ(entries[0].message, QStringLiteral("续行原文"));
        CHECK(entries[1].timestampValid);
        CHECK_EQ(entries[1].message, QStringLiteral("三"));
    }
    CHECK(reader.readNew(&error).isEmpty());

    // 半行跨两次读取（UTF-8 在汉字中间被截断）。
    const QString halfPath = QDir(dir).filePath(QStringLiteral("half.log"));
    const QString fullLine = logLine(4, 18, 34, QStringLiteral("info"), QStringLiteral("跨次读取"));
    const QByteArray fullBytes = fullLine.toUtf8();
    writeFile(halfPath, fullBytes.left(fullBytes.size() - 5));
    LogTailReader halfReader(halfPath);
    CHECK(halfReader.readNew(&error).isEmpty());
    CHECK(error.isEmpty());
    writeFile(halfPath, fullBytes.mid(fullBytes.size() - 5) + QByteArrayLiteral("\n"), true);
    entries = halfReader.readNew(&error);
    CHECK(entries.size() == 1);
    if (entries.size() == 1) {
        CHECK(entries[0].timestampValid);
        CHECK_EQ(entries[0].message, QStringLiteral("跨次读取"));
    }
    CHECK(halfReader.readNew(&error).isEmpty());

    // 半行之后同一块里还有完整行：先返回完整行，半行等下一次。
    const QString mixedPath = QDir(dir).filePath(QStringLiteral("mixed.log"));
    writeFile(mixedPath, QByteArrayLiteral("first\nsec"));
    LogTailReader mixedReader(mixedPath);
    entries = mixedReader.readNew(&error);
    CHECK(entries.size() == 1);
    if (entries.size() == 1) {
        CHECK_EQ(entries[0].message, QStringLiteral("first"));
    }
    writeFile(mixedPath, QByteArrayLiteral("ond\nthird\n"), true);
    entries = mixedReader.readNew(&error);
    CHECK(entries.size() == 2);
    if (entries.size() == 2) {
        CHECK_EQ(entries[0].message, QStringLiteral("second"));
        CHECK_EQ(entries[1].message, QStringLiteral("third"));
    }

    // CRLF 正好被拆在两次读取之间：单独一个 '\r' 不算完整行。
    const QString crlfPath = QDir(dir).filePath(QStringLiteral("crlf.log"));
    const QByteArray crlfLine = (logLine(4, 18, 35, QStringLiteral("info"), QStringLiteral("回车行")) + QStringLiteral("\r"))
                                    .toUtf8();
    writeFile(crlfPath, crlfLine);
    LogTailReader crlfReader(crlfPath);
    CHECK(crlfReader.readNew(&error).isEmpty());
    writeFile(crlfPath, QByteArrayLiteral("\n"), true);
    entries = crlfReader.readNew(&error);
    CHECK(entries.size() == 1);
    if (entries.size() == 1) {
        CHECK(entries[0].timestampValid);
        CHECK_EQ(entries[0].message, QStringLiteral("回车行"));
    }

    // 文件被截断：重置偏移并从头读取。
    const QString truncatePath = QDir(dir).filePath(QStringLiteral("truncate.log"));
    writeFile(truncatePath,
              ((logLine(4, 18, 30, QStringLiteral("info"), QStringLiteral("旧一")) + QStringLiteral("\n")
                + logLine(4, 18, 31, QStringLiteral("info"), QStringLiteral("旧二")) + QStringLiteral("\n")
                + logLine(4, 18, 32, QStringLiteral("info"), QStringLiteral("旧三")) + QStringLiteral("\n"))
                   .toUtf8()));
    LogTailReader truncReader(truncatePath);
    CHECK(truncReader.readNew(&error).size() == 3);
    // 截断并写入一条新内容（比原偏移短）。
    writeFile(truncatePath,
              (logLine(4, 18, 33, QStringLiteral("info"), QStringLiteral("新一")) + QStringLiteral("\n")).toUtf8());
    entries = truncReader.readNew(&error);
    CHECK(error.isEmpty());
    CHECK(entries.size() == 1);
    if (entries.size() == 1) {
        CHECK_EQ(entries[0].message, QStringLiteral("新一"));
    }
    // 截断为空：不返回条目、不报错；再次写入后从头读取。
    writeFile(truncatePath, QByteArray());
    CHECK(truncReader.readNew(&error).isEmpty());
    CHECK(error.isEmpty());
    writeFile(truncatePath,
              ((logLine(4, 18, 34, QStringLiteral("info"), QStringLiteral("再一")) + QStringLiteral("\n")
                + logLine(4, 18, 35, QStringLiteral("info"), QStringLiteral("再二")) + QStringLiteral("\n"))
                   .toUtf8()));
    entries = truncReader.readNew(&error);
    CHECK(entries.size() == 2);
    if (entries.size() == 2) {
        CHECK_EQ(entries[0].message, QStringLiteral("再一"));
        CHECK_EQ(entries[1].message, QStringLiteral("再二"));
    }

    // 文件被替换（删除后重建，且新文件更长）：重置偏移并从头读取全部新行。
    const QString replacePath = QDir(dir).filePath(QStringLiteral("replace.log"));
    writeFile(replacePath, QByteArrayLiteral("old1\nold2\n"));
    LogTailReader replaceReader(replacePath);
    entries = replaceReader.readNew(&error);
    CHECK(entries.size() == 2);
    if (entries.size() == 2) {
        CHECK_EQ(entries[0].message, QStringLiteral("old1"));
        CHECK_EQ(entries[1].message, QStringLiteral("old2"));
    }
    CHECK(QFile::remove(replacePath));
    writeFile(replacePath, QByteArrayLiteral("new1\nnew2\nnew3\n"));
    entries = replaceReader.readNew(&error);
    CHECK(error.isEmpty());
    CHECK(entries.size() == 3);
    if (entries.size() == 3) {
        CHECK_EQ(entries[0].message, QStringLiteral("new1"));
        CHECK_EQ(entries[1].message, QStringLiteral("new2"));
        CHECK_EQ(entries[2].message, QStringLiteral("new3"));
    }

    // 删除后重建且更短：同样从头读取；文件不存在期间不报错。
    const QString deletePath = QDir(dir).filePath(QStringLiteral("delete.log"));
    writeFile(deletePath, QByteArrayLiteral("a\nb\nc\n"));
    LogTailReader deleteReader(deletePath);
    CHECK(deleteReader.readNew(&error).size() == 3);
    CHECK(QFile::remove(deletePath));
    CHECK(deleteReader.readNew(&error).isEmpty());
    CHECK(error.isEmpty());
    writeFile(deletePath, QByteArrayLiteral("x\ny\n"));
    entries = deleteReader.readNew(&error);
    CHECK(entries.size() == 2);
    if (entries.size() == 2) {
        CHECK_EQ(entries[0].message, QStringLiteral("x"));
        CHECK_EQ(entries[1].message, QStringLiteral("y"));
    }

    // reset：清空偏移与半行缓存；之后再读取会从头开始。
    const QString resetPath = QDir(dir).filePath(QStringLiteral("reset.log"));
    writeFile(resetPath, QByteArrayLiteral("abc"));
    LogTailReader resetReader(resetPath);
    CHECK(resetReader.readNew(&error).isEmpty());
    resetReader.reset();
    writeFile(resetPath, QByteArrayLiteral("def\n"), true);
    entries = resetReader.readNew(&error);
    CHECK(entries.size() == 1);
    if (entries.size() == 1) {
        // 若半行缓存未清空，这里会得到 "abcdef"（或重复缓存）；清空后从头读到 "abcdef"。
        CHECK_EQ(entries[0].message, QStringLiteral("abcdef"));
    }

    // setFilePath：切换路径后从新文件开头读取。
    const QString pathA = QDir(dir).filePath(QStringLiteral("a.log"));
    const QString pathB = QDir(dir).filePath(QStringLiteral("b.log"));
    writeFile(pathA, QByteArrayLiteral("a1\na2\n"));
    writeFile(pathB, QByteArrayLiteral("b1\nb2\nb3\n"));
    LogTailReader switchReader(pathA);
    CHECK(switchReader.readNew(&error).size() == 2);
    switchReader.setFilePath(pathB);
    CHECK_EQ(switchReader.filePath(), pathB);
    entries = switchReader.readNew(&error);
    CHECK(entries.size() == 3);
    if (entries.size() == 3) {
        CHECK_EQ(entries[0].message, QStringLiteral("b1"));
        CHECK_EQ(entries[2].message, QStringLiteral("b3"));
    }
    switchReader.setFilePath(pathB); // 相同路径不应重置偏移
    CHECK(switchReader.readNew(&error).isEmpty());

    // 错误路径（存在但不是文件）：写入 *error 并返回空。
    LogTailReader badReader(dir);
    error = QStringLiteral("旧错误");
    CHECK(badReader.loadRecent(10, &error).isEmpty());
    CHECK(!error.isEmpty());
    error = QStringLiteral("旧错误");
    CHECK(badReader.readNew(&error).isEmpty());
    CHECK(!error.isEmpty());
}

// ---------------------------------------------------------------------------
// outputhistory：基础行为、排序/容量、update/finish/find/clear
// ---------------------------------------------------------------------------

void testHistoryBasics()
{
    const QString dir = testDir(QStringLiteral("history-basics"));
    const QString path = QDir(dir).filePath(QStringLiteral("history.json"));
    OutputHistoryStore store(path);
    CHECK_EQ(store.filePath(), path);
    CHECK(store.capacity() == 80);
    CHECK(store.sessions().isEmpty());

    // 文件不存在：空历史、不报错。
    QString error = QStringLiteral("旧错误");
    bool changed = true;
    CHECK(store.load(&error, &changed));
    CHECK(error.isEmpty());
    CHECK(!changed);
    CHECK(store.sessions().isEmpty());

    // begin：空 id 生成 UUID；无效 startedAt 用当前 UTC；强制 Recording；补齐 1280x720。
    OutputSession first;
    first.kind = OutputKind::Rtmp;
    first.target = QStringLiteral("rtmp://127.0.0.1:1935/live/test");
    first.status = OutputStatus::Completed; // 应被 begin 强制为 Recording
    first.outputWidth = 0;
    first.outputHeight = 0;
    const QDateTime before = QDateTime::currentDateTimeUtc();
    const QString firstId = store.begin(first);
    const QDateTime after = QDateTime::currentDateTimeUtc();
    CHECK(!firstId.isEmpty());
    CHECK(!QUuid::fromString(firstId).isNull());
    const OutputSession* firstStored = store.find(firstId);
    CHECK(firstStored != nullptr);
    if (firstStored) {
        CHECK(firstStored->status == OutputStatus::Recording);
        CHECK(firstStored->startedAt.isValid());
        CHECK(firstStored->startedAt.timeSpec() == Qt::UTC);
        CHECK(firstStored->startedAt >= before);
        CHECK(firstStored->startedAt <= after);
        CHECK(firstStored->outputWidth == 1280);
        CHECK(firstStored->outputHeight == 720);
        CHECK(firstStored->kind == OutputKind::Rtmp);
        CHECK_EQ(firstStored->target, first.target);
    }

    // 指定 id、UTC startedAt、自定义/部分缺省输出尺寸。
    OutputSession second;
    second.id = QStringLiteral("session-b");
    second.kind = OutputKind::LocalFlv;
    second.target = QStringLiteral("D:/LabBeam/output/录制.flv");
    second.startedAt = localTime(4, 18, 34, 115);
    second.outputWidth = 1920;
    second.outputHeight = 0;
    CHECK_EQ(store.begin(second), QStringLiteral("session-b"));
    const OutputSession* secondStored = store.find(QStringLiteral("session-b"));
    CHECK(secondStored != nullptr);
    if (secondStored) {
        CHECK(secondStored->status == OutputStatus::Recording);
        // 本地时间输入应统一换算为 UTC，且表示同一时刻。
        CHECK(secondStored->startedAt == localTime(4, 18, 34, 115));
        CHECK(secondStored->startedAt.timeSpec() == Qt::UTC);
        CHECK(secondStored->outputWidth == 1920);
        CHECK(secondStored->outputHeight == 720);
    }

    // 新会话在前；已有会话顺序不变。
    OutputSession third;
    third.id = QStringLiteral("session-c");
    third.startedAt = utcTime(4, 19, 0, 0);
    store.begin(third);
    CHECK(store.sessions().size() == 3);
    if (store.sessions().size() == 3) {
        CHECK_EQ(store.sessions()[0].id, QStringLiteral("session-c"));
        CHECK_EQ(store.sessions()[1].id, QStringLiteral("session-b"));
        CHECK_EQ(store.sessions()[2].id, firstId);
    }
    CHECK(store.find(QStringLiteral("missing")) == nullptr);

    // update：按 id 替换，不改顺序；找不到返回 false。
    OutputSession updated = *store.find(QStringLiteral("session-b"));
    updated.status = OutputStatus::Completed;
    updated.endedAt = utcTime(4, 19, 10, 0);
    updated.durationSeconds = 35.5;
    updated.framesEncoded = 1065;
    updated.bytesWritten = 2'000'000;
    updated.fileBytes = 2'100'000;
    updated.error.clear();
    CHECK(store.update(updated));
    const OutputSession* updatedStored = store.find(QStringLiteral("session-b"));
    CHECK(updatedStored != nullptr);
    if (updatedStored) {
        CHECK(updatedStored->status == OutputStatus::Completed);
        CHECK(updatedStored->endedAt == utcTime(4, 19, 10, 0));
        CHECK_NEAR(updatedStored->durationSeconds, 35.5, 1e-9);
        CHECK(updatedStored->framesEncoded == 1065);
        CHECK(updatedStored->bytesWritten == 2'000'000);
    }
    CHECK(store.sessions()[0].id == third.id); // 顺序不变
    OutputSession unknown;
    unknown.id = QStringLiteral("missing");
    CHECK(!store.update(unknown));
    CHECK(store.sessions().size() == 3);

    // finish：按 id 替换；保持传入状态，不擅自改写 Recording。
    OutputSession finished = updated;
    finished.status = OutputStatus::Completed;
    finished.error = QStringLiteral("无");
    CHECK(store.finish(finished));
    const OutputSession* finishedStored = store.find(QStringLiteral("session-b"));
    CHECK(finishedStored != nullptr);
    if (finishedStored) {
        CHECK(finishedStored->status == OutputStatus::Completed);
        CHECK_EQ(finishedStored->error, QStringLiteral("无"));
    }
    // 传入 Recording 视为调用方错误：原样保持 Recording，不改成 Completed。
    OutputSession callerBug = *store.find(QStringLiteral("session-c"));
    callerBug.status = OutputStatus::Recording;
    callerBug.endedAt = utcTime(4, 20, 0, 0);
    CHECK(store.finish(callerBug));
    const OutputSession* bugStored = store.find(QStringLiteral("session-c"));
    CHECK(bugStored != nullptr);
    if (bugStored) {
        CHECK(bugStored->status == OutputStatus::Recording);
        CHECK(bugStored->endedAt == utcTime(4, 20, 0, 0));
    }
    OutputSession unknownFinish;
    unknownFinish.id = QStringLiteral("missing");
    CHECK(!store.finish(unknownFinish));
    CHECK(store.sessions().size() == 3);

    // const find 重载。
    const OutputHistoryStore& constStore = store;
    const OutputSession* constFound = constStore.find(QStringLiteral("session-b"));
    CHECK(constFound != nullptr);
    if (constFound) {
        CHECK_EQ(constFound->id, QStringLiteral("session-b"));
    }
    CHECK(constStore.find(QStringLiteral("missing")) == nullptr);

    // clear 只清内存。
    store.clear();
    CHECK(store.sessions().isEmpty());
    CHECK(store.find(QStringLiteral("session-b")) == nullptr);

    // 容量 80：超限裁掉末尾最旧记录，新会话始终在最前。
    const QString capPath = QDir(dir).filePath(QStringLiteral("cap.json"));
    OutputHistoryStore capStore(capPath);
    capStore.begin(OutputSession{});
    for (int i = 0; i < 85; ++i) {
        OutputSession session;
        session.id = QStringLiteral("cap-%1").arg(i);
        session.startedAt = utcTime(5, 0, 0, 0).addSecs(i);
        capStore.begin(session);
    }
    CHECK(capStore.sessions().size() == 80);
    if (capStore.sessions().size() == 80) {
        CHECK_EQ(capStore.sessions().first().id, QStringLiteral("cap-84"));
        CHECK_EQ(capStore.sessions().last().id, QStringLiteral("cap-5"));
    }
    CHECK(capStore.find(QStringLiteral("cap-4")) == nullptr);
    CHECK(capStore.find(QStringLiteral("cap-5")) != nullptr);
    CHECK(capStore.find(QStringLiteral("cap-84")) != nullptr);

    // 中文标签。
    CHECK_EQ(outputKindLabel(OutputKind::LocalFlv), QStringLiteral("本地 FLV"));
    CHECK_EQ(outputKindLabel(OutputKind::Rtmp), QStringLiteral("RTMP 推流"));
    CHECK_EQ(outputStatusLabel(OutputStatus::Recording), QStringLiteral("进行中"));
    CHECK_EQ(outputStatusLabel(OutputStatus::Completed), QStringLiteral("已完成"));
    CHECK_EQ(outputStatusLabel(OutputStatus::Failed), QStringLiteral("失败"));
    CHECK_EQ(outputStatusLabel(OutputStatus::Interrupted), QStringLiteral("异常中断"));
}

// ---------------------------------------------------------------------------
// outputhistory：JSON 往返、原子写、目录创建、默认路径
// ---------------------------------------------------------------------------

void checkSessionEqual(const OutputSession& actual, const OutputSession& expected, const char* label)
{
    const auto fail = [label](const char* field) {
        ++g_failures;
        std::printf("FAIL: session %s field %s differs\n", label, field);
    };
    const auto sameString = [&fail](const QString& a, const QString& b, const char* field) {
        if (a != b) {
            fail(field);
        }
    };
    const auto sameUInt = [&fail](quint64 a, quint64 b, const char* field) {
        if (a != b) {
            fail(field);
        }
    };
    const auto sameInt = [&fail](int a, int b, const char* field) {
        if (a != b) {
            fail(field);
        }
    };

    sameString(actual.id, expected.id, "id");
    if (actual.kind != expected.kind) {
        fail("kind");
    }
    sameString(actual.target, expected.target, "target");
    if (!actual.startedAt.isValid() || actual.startedAt != expected.startedAt) {
        fail("startedAt");
    }
    if (actual.startedAt.timeSpec() != Qt::UTC) {
        fail("startedAt(UTC)");
    }
    if (expected.endedAt.isValid()) {
        if (!actual.endedAt.isValid() || actual.endedAt != expected.endedAt) {
            fail("endedAt");
        }
        if (actual.endedAt.timeSpec() != Qt::UTC) {
            fail("endedAt(UTC)");
        }
    } else if (actual.endedAt.isValid()) {
        fail("endedAt(invalid)");
    }
    if (actual.status != expected.status) {
        fail("status");
    }
    if (std::abs(actual.durationSeconds - expected.durationSeconds) > 1e-9) {
        fail("durationSeconds");
    }
    sameUInt(actual.framesEncoded, expected.framesEncoded, "framesEncoded");
    sameUInt(actual.packetsWritten, expected.packetsWritten, "packetsWritten");
    sameUInt(actual.bytesWritten, expected.bytesWritten, "bytesWritten");
    sameUInt(actual.fileBytes, expected.fileBytes, "fileBytes");
    sameUInt(actual.rawDropped, expected.rawDropped, "rawDropped");
    sameUInt(actual.packetDropped, expected.packetDropped, "packetDropped");
    sameUInt(actual.audioPcmDropped, expected.audioPcmDropped, "audioPcmDropped");
    sameUInt(actual.timelineClamps, expected.timelineClamps, "timelineClamps");
    if (actual.audioActive != expected.audioActive) {
        fail("audioActive");
    }
    sameUInt(actual.audioFramesEncoded, expected.audioFramesEncoded, "audioFramesEncoded");
    sameUInt(actual.audioPacketsWritten, expected.audioPacketsWritten, "audioPacketsWritten");
    sameInt(actual.captureWidth, expected.captureWidth, "captureWidth");
    sameInt(actual.captureHeight, expected.captureHeight, "captureHeight");
    sameInt(actual.fps, expected.fps, "fps");
    sameInt(actual.outputWidth, expected.outputWidth, "outputWidth");
    sameInt(actual.outputHeight, expected.outputHeight, "outputHeight");
    sameString(actual.error, expected.error, "error");
}

void testHistoryJsonRoundTrip()
{
    const QString dir = testDir(QStringLiteral("history-json"));
    const QString path = QDir(dir).filePath(QStringLiteral("output-history.json"));
    OutputHistoryStore store(path);

    // 本地 FLV：完整字段。
    OutputSession flv;
    flv.kind = OutputKind::LocalFlv;
    flv.target = QStringLiteral("D:/LabBeam/output/录制 2026-12-27.flv");
    flv.startedAt = utcTime(4, 18, 34, 115);
    flv.endedAt = utcTime(4, 18, 46, 615);
    flv.durationSeconds = 12.5;
    flv.framesEncoded = 375;
    flv.packetsWritten = 250;
    flv.bytesWritten = 1'234'567;
    flv.fileBytes = 1'300'000;
    flv.rawDropped = 3;
    flv.packetDropped = 2;
    flv.audioPcmDropped = 5;
    flv.timelineClamps = 1;
    flv.audioActive = true;
    flv.audioFramesEncoded = 590;
    flv.audioPacketsWritten = 590;
    flv.captureWidth = 2560;
    flv.captureHeight = 1440;
    flv.fps = 30;
    flv.outputWidth = 1920;
    flv.outputHeight = 1080;
    const QString flvId = store.begin(flv);
    flv.id = flvId;
    flv.status = OutputStatus::Completed;
    CHECK(store.update(flv));

    // RTMP：失败会话，fileBytes 为 0，带错误摘要。
    OutputSession rtmp;
    rtmp.kind = OutputKind::Rtmp;
    rtmp.target = QStringLiteral("rtmp://127.0.0.1:1935/live/labbeam");
    rtmp.startedAt = utcTime(4, 20, 0, 0);
    rtmp.endedAt = utcTime(4, 20, 3, 250);
    rtmp.durationSeconds = 3.25;
    rtmp.framesEncoded = 97;
    rtmp.packetsWritten = 50;
    rtmp.bytesWritten = 120'000;
    rtmp.fileBytes = 0;
    rtmp.rawDropped = 1;
    rtmp.packetDropped = 1;
    rtmp.audioPcmDropped = 0;
    rtmp.timelineClamps = 0;
    rtmp.audioActive = false;
    rtmp.captureWidth = 2560;
    rtmp.captureHeight = 1440;
    rtmp.fps = 30;
    rtmp.outputWidth = 1280;
    rtmp.outputHeight = 720;
    rtmp.error = QStringLiteral("RTMP 推流中断：连接被重置");
    const QString rtmpId = store.begin(rtmp);
    rtmp.id = rtmpId;
    rtmp.status = OutputStatus::Failed;
    CHECK(store.update(rtmp));

    QString error = QStringLiteral("旧错误");
    CHECK(store.save(&error));
    CHECK(error.isEmpty());
    CHECK(QFileInfo::exists(path));
    // QSaveFile 原子提交后目录里只应留下目标文件，不应残留临时文件。
    const QStringList files = QDir(dir).entryList(QDir::Files);
    CHECK(files.size() == 1);
    if (files.size() == 1) {
        CHECK_EQ(files.first(), QStringLiteral("output-history.json"));
    }

    // 检查落盘 JSON 的结构与时间格式。
    const QByteArray jsonBytes = readFile(path);
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(jsonBytes, &parseError);
    CHECK(parseError.error == QJsonParseError::NoError);
    CHECK(document.isObject());
    const QJsonObject root = document.object();
    CHECK(root.value(QStringLiteral("version")).toInt() == 1);
    const QJsonArray jsonSessions = root.value(QStringLiteral("sessions")).toArray();
    CHECK(jsonSessions.size() == 2);
    if (jsonSessions.size() == 2) {
        // 最新在前：RTMP 会话后插入，排在第一位。
        const QJsonObject firstObject = jsonSessions.at(0).toObject();
        CHECK_EQ(firstObject.value(QStringLiteral("id")).toString(), rtmpId);
        const QString started = firstObject.value(QStringLiteral("startedAt")).toString();
        const QString ended = firstObject.value(QStringLiteral("endedAt")).toString();
        CHECK(started.endsWith(QLatin1Char('Z')));
        CHECK(ended.endsWith(QLatin1Char('Z')));
        CHECK(QDateTime::fromString(started, Qt::ISODateWithMs).isValid());
        CHECK(QDateTime::fromString(ended, Qt::ISODateWithMs).isValid());
        CHECK_EQ(started, QStringLiteral("2026-12-27T04:20:00.000Z"));
        CHECK_EQ(ended, QStringLiteral("2026-12-27T04:20:03.250Z"));
        CHECK_EQ(firstObject.value(QStringLiteral("status")).toString(), QStringLiteral("failed"));
        CHECK_EQ(firstObject.value(QStringLiteral("kind")).toString(), QStringLiteral("rtmp"));
        CHECK_EQ(firstObject.value(QStringLiteral("error")).toString(), rtmp.error);
        const QJsonObject secondObject = jsonSessions.at(1).toObject();
        CHECK_EQ(secondObject.value(QStringLiteral("id")).toString(), flvId);
        CHECK_EQ(secondObject.value(QStringLiteral("status")).toString(), QStringLiteral("completed"));
        CHECK_EQ(secondObject.value(QStringLiteral("kind")).toString(), QStringLiteral("local_flv"));
        CHECK_EQ(secondObject.value(QStringLiteral("startedAt")).toString(),
                 QStringLiteral("2026-12-27T04:18:34.115Z"));
        CHECK_EQ(secondObject.value(QStringLiteral("endedAt")).toString(),
                 QStringLiteral("2026-12-27T04:18:46.615Z"));
        CHECK(secondObject.value(QStringLiteral("fileBytes")).toDouble() == 1'300'000.0);
        CHECK(secondObject.value(QStringLiteral("audioActive")).toBool());
    }

    // 重新加载：顺序、全部字段、UTC 时间都应保持一致；旧 Recording 不存在，changed=false。
    OutputHistoryStore reloaded(path);
    error = QStringLiteral("旧错误");
    bool changed = true;
    CHECK(reloaded.load(&error, &changed));
    CHECK(error.isEmpty());
    CHECK(!changed);
    CHECK(reloaded.sessions().size() == 2);
    if (reloaded.sessions().size() == 2) {
        checkSessionEqual(reloaded.sessions()[0], rtmp, "rtmp");
        checkSessionEqual(reloaded.sessions()[1], flv, "flv");
    }

    // 覆盖保存：更新后再保存，重新加载应得到新内容，目录中仍只有目标文件。
    OutputSession updated = *reloaded.find(flvId);
    updated.fileBytes = 1'400'000;
    updated.error = QStringLiteral("文件大小已校正");
    CHECK(reloaded.update(updated));
    CHECK(reloaded.save(&error));
    CHECK(error.isEmpty());
    reloaded.clear();
    CHECK(reloaded.sessions().isEmpty());
    CHECK(reloaded.load(&error, &changed));
    CHECK(!changed);
    CHECK(reloaded.sessions().size() == 2);
    const OutputSession* updatedLoaded = reloaded.find(flvId);
    CHECK(updatedLoaded != nullptr);
    if (updatedLoaded) {
        CHECK(updatedLoaded->fileBytes == 1'400'000);
        CHECK_EQ(updatedLoaded->error, QStringLiteral("文件大小已校正"));
    }
    CHECK(QDir(dir).entryList(QDir::Files).size() == 1);

    // 目录不存在时保存会自动创建；空历史也能保存并加载。
    const QString nestedPath = QDir(dir).filePath(QStringLiteral("nested/deeper/history.json"));
    OutputHistoryStore nested(nestedPath);
    OutputSession one;
    one.id = QStringLiteral("nested-1");
    one.startedAt = utcTime(6, 0, 0, 0);
    nested.begin(one);
    CHECK(nested.save(&error));
    CHECK(error.isEmpty());
    CHECK(QFileInfo::exists(nestedPath));
    OutputHistoryStore nestedReloaded(nestedPath);
    CHECK(nestedReloaded.load(&error, &changed));
    CHECK(error.isEmpty());
    CHECK(changed);
    CHECK(nestedReloaded.sessions().size() == 1);
    if (nestedReloaded.sessions().size() == 1) {
        // 通过 begin 写入的会话仍是 Recording，重新加载后应变为 Interrupted。
        CHECK(nestedReloaded.sessions()[0].status == OutputStatus::Interrupted);
    }

    // defaultFilePath：AppLocalDataLocation/output-history.json；空构造使用默认路径。
    const QString defaultPath = OutputHistoryStore::defaultFilePath();
    CHECK(!defaultPath.isEmpty());
    CHECK(defaultPath.endsWith(QStringLiteral("/output-history.json")));
    CHECK(defaultPath.startsWith(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)));
    OutputHistoryStore defaultStore;
    CHECK_EQ(defaultStore.filePath(), defaultPath);
}

// ---------------------------------------------------------------------------
// outputhistory：旧 Recording 恢复、损坏/缺字段容错
// ---------------------------------------------------------------------------

void testHistoryRecoveryAndCorruption()
{
    const QString dir = testDir(QStringLiteral("history-recovery"));

    // 旧 Recording 加载为 Interrupted 并标记 changed=true；Completed 不受影响。
    const QString path = QDir(dir).filePath(QStringLiteral("recovery.json"));
    OutputHistoryStore store(path);
    OutputSession recording;
    recording.id = QStringLiteral("rec-1");
    recording.target = QStringLiteral("D:/LabBeam/output/中断.flv");
    recording.startedAt = utcTime(4, 18, 34, 115);
    recording.framesEncoded = 42;
    store.begin(recording);
    OutputSession completed;
    completed.id = QStringLiteral("done-1");
    completed.startedAt = utcTime(4, 10, 0, 0);
    store.begin(completed);
    OutputSession completedFinal = completed;
    completedFinal.status = OutputStatus::Completed;
    completedFinal.endedAt = utcTime(4, 10, 5, 500);
    completedFinal.fileBytes = 1000;
    CHECK(store.update(completedFinal));
    QString error;
    bool changed = true;
    CHECK(store.save(&error));
    CHECK(error.isEmpty());

    OutputHistoryStore reloaded(path);
    error = QStringLiteral("旧错误");
    changed = false;
    CHECK(reloaded.load(&error, &changed));
    CHECK(error.isEmpty());
    CHECK(changed);
    CHECK(reloaded.sessions().size() == 2);
    const OutputSession* recLoaded = reloaded.find(QStringLiteral("rec-1"));
    CHECK(recLoaded != nullptr);
    if (recLoaded) {
        CHECK(recLoaded->status == OutputStatus::Interrupted);
        // 其他字段保持不变。
        CHECK_EQ(recLoaded->target, recording.target);
        CHECK(recLoaded->startedAt == recording.startedAt);
        CHECK(recLoaded->framesEncoded == 42);
        CHECK(!recLoaded->endedAt.isValid());
    }
    const OutputSession* doneLoaded = reloaded.find(QStringLiteral("done-1"));
    CHECK(doneLoaded != nullptr);
    if (doneLoaded) {
        CHECK(doneLoaded->status == OutputStatus::Completed);
        CHECK(doneLoaded->endedAt == completedFinal.endedAt);
        CHECK(doneLoaded->fileBytes == 1000);
    }

    // 再次加载：已是 Interrupted，changed=false。
    changed = true;
    CHECK(reloaded.load(&error, &changed));
    CHECK(error.isEmpty());
    CHECK(!changed);
    if (const OutputSession* again = reloaded.find(QStringLiteral("rec-1"))) {
        CHECK(again->status == OutputStatus::Interrupted);
    }
    // changed 指针可为空。
    CHECK(reloaded.load(&error, nullptr));
    CHECK(error.isEmpty());

    // 损坏 JSON：返回 false、给出中文错误、不崩溃，内存为空。
    const QString corruptPath = QDir(dir).filePath(QStringLiteral("corrupt.json"));
    writeFile(corruptPath, QStringLiteral("{ 这不是合法的 JSON").toUtf8());
    OutputHistoryStore corrupt(corruptPath);
    error.clear();
    changed = true;
    CHECK(!corrupt.load(&error, &changed));
    CHECK(!error.isEmpty());
    CHECK(!changed);
    CHECK(corrupt.sessions().isEmpty());

    // 顶层不是对象。
    const QString arrayPath = QDir(dir).filePath(QStringLiteral("array.json"));
    writeFile(arrayPath, QByteArrayLiteral("[1,2,3]"));
    OutputHistoryStore arrayStore(arrayPath);
    CHECK(!arrayStore.load(&error));
    CHECK(!error.isEmpty());
    CHECK(arrayStore.sessions().isEmpty());

    // 空文件按损坏处理。
    const QString emptyPath = QDir(dir).filePath(QStringLiteral("empty.json"));
    writeFile(emptyPath, QByteArray());
    OutputHistoryStore emptyStore(emptyPath);
    error.clear();
    CHECK(!emptyStore.load(&error));
    CHECK(!error.isEmpty());
    CHECK(emptyStore.sessions().isEmpty());

    // 缺少 sessions 数组。
    const QString noSessionsPath = QDir(dir).filePath(QStringLiteral("no-sessions.json"));
    writeFile(noSessionsPath, QByteArrayLiteral("{\"version\":1}"));
    OutputHistoryStore noSessions(noSessionsPath);
    CHECK(!noSessions.load(&error));
    CHECK(!error.isEmpty());
    CHECK(noSessions.sessions().isEmpty());

    // 不支持的版本：返回 false，但尽量保留可解析的会话。
    const QByteArray validJson = readFile(path);
    QJsonDocument validDoc = QJsonDocument::fromJson(validJson);
    const QJsonObject validRoot = validDoc.object();
    QJsonObject futureRoot = validRoot;
    futureRoot.insert(QStringLiteral("version"), 2);
    const QString futurePath = QDir(dir).filePath(QStringLiteral("future.json"));
    writeFile(futurePath, QJsonDocument(futureRoot).toJson(QJsonDocument::Indented));
    OutputHistoryStore futureStore(futurePath);
    error.clear();
    CHECK(!futureStore.load(&error));
    CHECK(!error.isEmpty());
    CHECK(futureStore.sessions().size() == 2);
    if (const OutputSession* futureRec = futureStore.find(QStringLiteral("rec-1"))) {
        // 即使版本未知，旧 Recording 仍按中断恢复。
        CHECK(futureRec->status == OutputStatus::Interrupted);
    }

    // 混合坏条目：跳过非对象、缺必需字段与非法枚举值，合法条目照常加载。
    OutputHistoryStore goodSource(QDir(dir).filePath(QStringLiteral("source.json")));
    OutputSession goodA;
    goodA.id = QStringLiteral("good-a");
    goodA.kind = OutputKind::LocalFlv;
    goodA.target = QStringLiteral("D:/LabBeam/output/good-a.flv");
    goodA.startedAt = utcTime(7, 0, 0, 0);
    goodSource.begin(goodA);
    OutputSession goodAFinal = goodA;
    goodAFinal.status = OutputStatus::Completed;
    goodAFinal.endedAt = utcTime(7, 0, 5, 0);
    goodAFinal.fileBytes = 4096;
    CHECK(goodSource.update(goodAFinal));
    OutputSession goodB;
    goodB.id = QStringLiteral("good-b");
    goodB.kind = OutputKind::Rtmp;
    goodB.target = QStringLiteral("rtmp://127.0.0.1:1935/live/good-b");
    goodB.startedAt = utcTime(7, 1, 0, 0);
    goodSource.begin(goodB);
    OutputSession goodBFinal = goodB;
    goodBFinal.status = OutputStatus::Failed;
    goodBFinal.endedAt = utcTime(7, 1, 2, 0);
    goodBFinal.error = QStringLiteral("连接失败");
    CHECK(goodSource.update(goodBFinal));
    CHECK(goodSource.save(&error));
    CHECK(error.isEmpty());
    QJsonDocument sourceDoc = QJsonDocument::fromJson(readFile(goodSource.filePath()));
    const QJsonArray sourceSessions = sourceDoc.object().value(QStringLiteral("sessions")).toArray();
    CHECK(sourceSessions.size() == 2);

    QJsonArray mixed;
    mixed.append(sourceSessions.at(0)); // 合法会话
    mixed.append(QStringLiteral("垃圾条目")); // 非对象
    mixed.append(QJsonObject{}); // 空对象
    {
        QJsonObject noId = sourceSessions.at(1).toObject();
        noId.remove(QStringLiteral("id"));
        mixed.append(noId);
    }
    {
        QJsonObject badStatus = sourceSessions.at(1).toObject();
        badStatus.insert(QStringLiteral("status"), QStringLiteral("exploded"));
        mixed.append(badStatus);
    }
    {
        QJsonObject badStarted = sourceSessions.at(1).toObject();
        badStarted.remove(QStringLiteral("startedAt"));
        mixed.append(badStarted);
    }
    {
        // 只保留必需字段的最小条目：其余字段应回退到默认值。
        QJsonObject minimal = sourceSessions.at(1).toObject();
        const QStringList optionalKeys = {
            QStringLiteral("target"),       QStringLiteral("endedAt"),
            QStringLiteral("durationSeconds"), QStringLiteral("framesEncoded"),
            QStringLiteral("packetsWritten"), QStringLiteral("bytesWritten"),
            QStringLiteral("fileBytes"),    QStringLiteral("rawDropped"),
            QStringLiteral("packetDropped"), QStringLiteral("audioPcmDropped"),
            QStringLiteral("timelineClamps"), QStringLiteral("audioActive"),
            QStringLiteral("audioFramesEncoded"), QStringLiteral("audioPacketsWritten"),
            QStringLiteral("captureWidth"), QStringLiteral("captureHeight"),
            QStringLiteral("fps"),          QStringLiteral("outputWidth"),
            QStringLiteral("outputHeight"), QStringLiteral("error"),
        };
        for (const QString& key : optionalKeys) {
            minimal.remove(key);
        }
        minimal.insert(QStringLiteral("id"), QStringLiteral("minimal-1"));
        minimal.insert(QStringLiteral("status"), QStringLiteral("completed"));
        mixed.append(minimal);
    }
    QJsonObject mixedRoot;
    mixedRoot.insert(QStringLiteral("version"), 1);
    mixedRoot.insert(QStringLiteral("sessions"), mixed);
    const QString mixedPath = QDir(dir).filePath(QStringLiteral("mixed.json"));
    writeFile(mixedPath, QJsonDocument(mixedRoot).toJson(QJsonDocument::Indented));

    OutputHistoryStore mixedStore(mixedPath);
    error.clear();
    changed = true;
    CHECK(!mixedStore.load(&error, &changed));
    CHECK(!error.isEmpty());
    CHECK(!changed);
    CHECK(mixedStore.sessions().size() == 2);
    if (mixedStore.sessions().size() == 2) {
        checkSessionEqual(mixedStore.sessions()[0], goodBFinal, "good-b");
        const OutputSession* minimal = mixedStore.find(QStringLiteral("minimal-1"));
        CHECK(minimal != nullptr);
        if (minimal) {
            CHECK(minimal->kind == OutputKind::LocalFlv);
            CHECK(minimal->status == OutputStatus::Completed);
            CHECK(minimal->startedAt == goodA.startedAt);
            CHECK_EQ(minimal->target, QString());
            CHECK(!minimal->endedAt.isValid());
            CHECK(!minimal->audioActive);
            CHECK(minimal->framesEncoded == 0);
            CHECK(minimal->fileBytes == 0);
            CHECK(minimal->outputWidth == 0);
            CHECK(minimal->outputHeight == 0);
            CHECK(minimal->captureWidth == 0);
            CHECK_EQ(minimal->error, QString());
            CHECK_NEAR(minimal->durationSeconds, 0.0, 1e-9);
        }
    }

    // 手写 JSON（不经过 save）：缺 version 返回 false 但能加载会话；缺 endedAt 视为未结束。
    const QString manualPath = QDir(dir).filePath(QStringLiteral("manual.json"));
    writeFile(manualPath,
              QStringLiteral("{\"sessions\":[{\"id\":\"manual-1\",\"kind\":\"LocalFlv\","
                             "\"target\":\"D:/manual.flv\",\"startedAt\":\"2026-12-27T04:18:34.115Z\","
                             "\"status\":\"Recording\"}]}")
                  .toUtf8());
    OutputHistoryStore manualStore(manualPath);
    error.clear();
    changed = false;
    CHECK(!manualStore.load(&error, &changed));
    CHECK(!error.isEmpty());
    CHECK(changed);
    CHECK(manualStore.sessions().size() == 1);
    if (manualStore.sessions().size() == 1) {
        const OutputSession& manual = manualStore.sessions().first();
        CHECK_EQ(manual.id, QStringLiteral("manual-1"));
        CHECK(manual.kind == OutputKind::LocalFlv);
        CHECK(manual.startedAt == utcTime(4, 18, 34, 115));
        CHECK(manual.startedAt.timeSpec() == Qt::UTC);
        CHECK(!manual.endedAt.isValid());
        CHECK(manual.status == OutputStatus::Interrupted);
        CHECK(manual.outputWidth == 0);
    }
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    application.setApplicationName(QStringLiteral("LabBeamCapture"));
    application.setOrganizationName(QStringLiteral("LabBeam"));

    // 测试文件写在当前工作目录（构建目录）下的唯一临时目录，避免依赖 %TEMP%。
    g_workRoot = QDir(QDir::currentPath())
                     .filePath(QStringLiteral("labbeam-state-test-")
                               + QUuid::createUuid().toString(QUuid::Id128));
    if (!QDir().mkpath(g_workRoot)) {
        std::printf("FAIL: cannot create test root %s\n", g_workRoot.toUtf8().constData());
        return 1;
    }

    testParseLogLine();
    testLoadRecent();
    testLoadRecentHalves();
    testReadNew();
    testHistoryBasics();
    testHistoryJsonRoundTrip();
    testHistoryRecoveryAndCorruption();

    QDir(g_workRoot).removeRecursively();

    if (g_failures == 0) {
        std::printf("All state tests passed.\n");
        return 0;
    }
    std::printf("%d state test(s) failed.\n", g_failures);
    return 1;
}
