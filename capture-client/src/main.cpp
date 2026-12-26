#include "headlessrunner.h"
#include "logging.h"
#include "mainwindow.h"
#include "mediapipeline.h"
#include "screencapturer.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDebug>
#include <QFont>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QStyle>
#include <QStyleFactory>

#include <algorithm>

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
    parser.setApplicationDescription(QStringLiteral("LabBeam capture client - screen preview + H.264/AAC local FLV recording"));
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
    const QCommandLineOption recordOption(
        QStringLiteral("record"),
        QStringLiteral("Local FLV output path. In GUI mode it prefills the recording path; in headless mode use it or --rtmp."),
        QStringLiteral("file.flv"));
    const QCommandLineOption rtmpOption(
        QStringLiteral("rtmp"),
        QStringLiteral("Headless RTMP output: room id (resolved to rtmp://127.0.0.1:1935/room_<id>) or a full rtmp(s):// URL."),
        QStringLiteral("room|url"));
    const QCommandLineOption durationOption(
        QStringLiteral("duration"),
        QStringLiteral("Headless recording duration in seconds (1-3600). Default: 10."),
        QStringLiteral("seconds"),
        QStringLiteral("10"));
    const QCommandLineOption headlessOption(
        QStringLiteral("headless"),
        QStringLiteral("Run capture -> H.264 -> FLV without any window (background acceptance mode). Requires --record."));
    const QCommandLineOption noActivateOption(
        QStringLiteral("no-activate"),
        QStringLiteral("Show the window without activating it (does not steal foreground focus)."));
    const QCommandLineOption noAudioOption(
        QStringLiteral("no-audio"),
        QStringLiteral("Disable microphone capture (video-only). Default: audio is attempted; if the mic fails, video still records."));

    parser.addOption(fpsOption);
    parser.addOption(noAutoStartOption);
    parser.addOption(regionOption);
    parser.addOption(recordOption);
    parser.addOption(rtmpOption);
    parser.addOption(durationOption);
    parser.addOption(headlessOption);
    parser.addOption(noActivateOption);
    parser.addOption(noAudioOption);
    parser.process(app);

    labbeam::StartOptions options;
    options.autoStart = !parser.isSet(noAutoStartOption);
    options.noActivate = parser.isSet(noActivateOption);
    options.audioEnabled = !parser.isSet(noAudioOption);
    if (parser.isSet(recordOption)) {
        options.recordPath = parser.value(recordOption).trimmed();
    }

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

    if (parser.isSet(headlessOption)) {
        const bool hasRecord = !options.recordPath.isEmpty();
        const bool hasRtmp = parser.isSet(rtmpOption) && !parser.value(rtmpOption).trimmed().isEmpty();
        if (hasRecord == hasRtmp) {
            qCritical() << "Headless mode requires exactly one of --record <file.flv> or --rtmp <room|url>";
            return 2;
        }
        QString headlessOutputUrl;
        if (hasRtmp) {
            const QString rawTarget = parser.value(rtmpOption).trimmed();
            if (labbeam::isRtmpOutputUrl(rawTarget)) {
                headlessOutputUrl = rawTarget;
            } else {
                static const QRegularExpression roomExpression(QStringLiteral("^[A-Za-z0-9_-]{1,32}$"));
                if (!roomExpression.match(rawTarget).hasMatch()) {
                    qCritical().noquote() << "Invalid RTMP room id (expected [A-Za-z0-9_-]{1,32}) or full rtmp(s):// URL:"
                                          << rawTarget;
                    return 2;
                }
                headlessOutputUrl = QStringLiteral("rtmp://127.0.0.1:1935/room_%1").arg(rawTarget);
            }
        } else {
            headlessOutputUrl = options.recordPath;
        }
        bool durationOk = false;
        const int durationSeconds = parser.value(durationOption).toInt(&durationOk);
        if (!durationOk || durationSeconds < 1 || durationSeconds > 3600) {
            qCritical().noquote() << "Invalid --duration (expected 1-3600 seconds):" << parser.value(durationOption);
            return 2;
        }

        const QRect fullScreen = labbeam::primaryScreenPhysicalRect();
        if (fullScreen.isEmpty()) {
            qCritical() << "No interactive desktop screen is available for headless capture";
            return 2;
        }
        QRect region = options.hasRegion ? options.region.intersected(fullScreen) : fullScreen;
        if (region.width() < 16 || region.height() < 16) {
            qCritical().noquote() << "Headless region is outside the primary screen or too small:" << options.region
                                  << "screen=" << fullScreen;
            return 2;
        }

        labbeam::HeadlessOptions headless;
        headless.region = region;
        headless.fps = options.fps;
        headless.durationSeconds = durationSeconds;
        headless.outputUrl = headlessOutputUrl;
        headless.audioEnabled = options.audioEnabled;
        qInfo().noquote() << QStringLiteral("LabBeamCapture %1: headless run, output=%2 region=%3,%4 %5x%6 fps=%7 duration=%8s audio=%9")
                                 .arg(QStringLiteral(LABBEAM_VERSION))
                                 .arg(headless.outputUrl)
                                 .arg(region.x())
                                 .arg(region.y())
                                 .arg(region.width())
                                 .arg(region.height())
                                 .arg(headless.fps)
                                 .arg(headless.durationSeconds)
                                 .arg(headless.audioEnabled ? QStringLiteral("on") : QStringLiteral("off"));
        return labbeam::runHeadless(headless);
    }

    if (parser.isSet(rtmpOption)) {
        qWarning() << "--rtmp is currently wired for --headless only; use the GUI output target selector for streaming.";
    }

    labbeam::MainWindow window(options);
    if (options.noActivate) {
        window.setAttribute(Qt::WA_ShowWithoutActivating, true);
    }
    window.show();
    const int exitCode = app.exec();
    qInfo().noquote() << QStringLiteral("LabBeamCapture exiting with code %1").arg(exitCode);
    return exitCode;
}
