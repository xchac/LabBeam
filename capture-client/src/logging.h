#pragma once

#include <QString>

namespace labbeam {

// 安装 Qt 消息处理器：把带时间戳的日志行追加写入位于
// QStandardPaths::AppLocalDataLocation 下的文件，同时转发给之前的处理器
// （通常是 stderr 或 Qt Creator 的应用程序输出）。
void installLogging();

// 返回日志文件路径；若文件无法打开则返回空字符串。
QString logFilePath();

} // namespace labbeam
