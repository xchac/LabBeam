#include "logging.h"

#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QtGlobal>

#include <cstdio>

namespace labbeam {
namespace {

QMutex g_mutex;
QFile* g_file = nullptr;
QString g_path;
QtMessageHandler g_previousHandler = nullptr;

void messageHandler(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    const QString line = qFormatLogMessage(type, context, message) + QLatin1Char('\n');

    {
        QMutexLocker locker(&g_mutex);
        if (g_file && g_file->isOpen()) {
            g_file->write(line.toUtf8());
            g_file->flush();
        }
    }

    if (g_previousHandler) {
        g_previousHandler(type, context, message);
    } else {
        const QByteArray local = line.toLocal8Bit();
        std::fwrite(local.constData(), 1, static_cast<std::size_t>(local.size()), stderr);
        std::fflush(stderr);
    }
}

} // namespace

void installLogging()
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!directory.isEmpty()) {
        QDir().mkpath(directory);
        g_path = directory + QStringLiteral("/capture.log");
        g_file = new QFile(g_path);
        if (!g_file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            delete g_file;
            g_file = nullptr;
            g_path.clear();
        }
    }

    qSetMessagePattern(QStringLiteral("[%{time yyyy-MM-dd HH:mm:ss.zzz}] [%{type}] %{message}"));
    g_previousHandler = qInstallMessageHandler(messageHandler);
}

QString logFilePath()
{
    QMutexLocker locker(&g_mutex);
    return g_path;
}

} // namespace labbeam
