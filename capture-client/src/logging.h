#pragma once

#include <QString>

namespace labbeam {

// Installs a Qt message handler that appends timestamped log lines to a file
// under QStandardPaths::AppLocalDataLocation and mirrors them to the previous
// handler (usually stderr / Qt Creator's application output).
void installLogging();

// Returns the log file path, or an empty string if the file could not be opened.
QString logFilePath();

} // namespace labbeam
