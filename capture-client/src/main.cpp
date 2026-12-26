#include "logging.h"
#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDebug>
#include <QFont>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QStyle>
#include <QStyleFactory>

int main(int argc, char* argv[])
{
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("LabBeamCapture"));
    QApplication::setApplicationDisplayName(QStringLiteral("LabBeam Capture"));
    QApplication::setOrganizationName(QStringLiteral("LabBeam"));
    QApplication::setApplicationVersion(QStringLiteral(LABBEAM_VERSION));

    if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
        QApplication::setStyle(fusion);
    }
    QFont applicationFont(QStringLiteral("Microsoft YaHei UI"));
    applicationFont.setPointSize(10);
    app.setFont(applicationFont);

    labbeam::installLogging();
    qInfo().noquote() << QStringLiteral("LabBeamCapture %1: application starting").arg(QStringLiteral(LABBEAM_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("LabBeam capture client - stage 1A local screen preview"));
    parser.addHelpOption();
    parser.addVersionOption();

    const QCommandLineOption fpsOption(
        QStringLiteral("fps"),
        QStringLiteral("Target capture rate in frames per second: 30, 60, or 120. Default: 30."),
        QStringLiteral("fps"),
        QStringLiteral("30"));
    const QCommandLineOption noAutoStartOption(
        QStringLiteral("no-autostart"),
        QStringLiteral("Do not start the preview automatically when the window opens."));
    const QCommandLineOption regionOption(
        QStringLiteral("region"),
        QStringLiteral("Capture region in physical pixels on the primary screen: x,y,w,h."),
        QStringLiteral("x,y,w,h"));

    parser.addOption(fpsOption);
    parser.addOption(noAutoStartOption);
    parser.addOption(regionOption);
    parser.process(app);

    labbeam::StartOptions options;
    options.autoStart = !parser.isSet(noAutoStartOption);

    bool fpsOk = false;
    const int parsedFps = parser.value(fpsOption).toInt(&fpsOk);
    const bool fpsAllowed = parsedFps == 30 || parsedFps == 60 || parsedFps == 120;
    if (fpsOk && fpsAllowed) {
        options.fps = parsedFps;
    } else {
        qWarning().noquote() << "Invalid --fps value (expected 30, 60, or 120), falling back to 30:"
                             << parser.value(fpsOption);
        options.fps = 30;
    }

    if (parser.isSet(regionOption)) {
        static const QRegularExpression regionExpression(
            QStringLiteral("^\\s*(-?\\d+)\\s*,\\s*(-?\\d+)\\s*,\\s*(\\d+)\\s*,\\s*(\\d+)\\s*$"));
        const QString raw = parser.value(regionOption);
        const QRegularExpressionMatch match = regionExpression.match(raw);
        bool ok = match.hasMatch();
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        if (ok) {
            x = match.captured(1).toInt(&ok);
            y = match.captured(2).toInt(&ok);
            width = match.captured(3).toInt(&ok);
            height = match.captured(4).toInt(&ok);
        }
        if (ok && x >= 0 && y >= 0 && width > 0 && height > 0) {
            options.hasRegion = true;
            options.region = QRect(x, y, width, height);
        } else {
            qWarning().noquote() << "Invalid --region value (expected x,y,w,h in physical pixels), ignoring:" << raw;
        }
    }

    labbeam::MainWindow window(options);
    window.show();
    const int exitCode = app.exec();
    qInfo().noquote() << QStringLiteral("LabBeamCapture exiting with code %1").arg(exitCode);
    return exitCode;
}
