#include "headlessrunner.h"

#include "screencapturer.h"
#include "mediapipeline.h"

#include <QCoreApplication>
#include <QDebug>
#include <QEventLoop>
#include <QFileInfo>
#include <QThread>

#include <chrono>
#include <memory>

namespace labbeam {
namespace {

using Clock = std::chrono::steady_clock;

} // namespace

int runHeadless(const HeadlessOptions& options)
{
    if (options.outputUrl.trimmed().isEmpty()) {
        qCritical() << "Headless mode requires --record <file.flv> or --rtmp <room|url>";
        return 2;
    }
    const bool isLive = isRtmpOutputUrl(options.outputUrl);
    if (options.durationSeconds <= 0 || options.durationSeconds > 3600) {
        qCritical().noquote() << "Invalid headless duration (expected 1-3600 seconds):" << options.durationSeconds;
        return 2;
    }
    if (options.fps != 30 && options.fps != 60 && options.fps != 120) {
        qCritical().noquote() << "Invalid headless fps (expected 30, 60, or 120):" << options.fps;
        return 2;
    }
    if (options.region.width() < 16 || options.region.height() < 16) {
        qCritical() << "Headless capture region is invalid or smaller than 16x16";
        return 2;
    }

    MediaPipelineConfig config;
    config.outputUrl = options.outputUrl;
    config.inputWidth = options.region.width();
    config.inputHeight = options.region.height();
    config.outputWidth = options.outputWidth;
    config.outputHeight = options.outputHeight;
    config.fps = options.fps;
    config.bitrateKbps = options.bitrateKbps;
    config.audioEnabled = options.audioEnabled;

    auto pipeline = std::make_shared<MediaPipeline>(config);
    QString error;
    if (!pipeline->start(&error)) {
        qCritical().noquote() << "Failed to start video pipeline:" << error;
        return 1;
    }

    ScreenCapturer capturer;
    const bool captureStarted = capturer.start(
        CaptureConfig{options.region, options.fps},
        [pipeline](const CaptureFramePtr& frame) {
            pipeline->submitFrame(frame);
        });
    if (!captureStarted) {
        qCritical().noquote() << "Failed to start capture:" << capturer.lastError();
        pipeline->stop();
        return 1;
    }

    qInfo().noquote() << QStringLiteral("Headless output started: mode=%1 output=%2 region=%3,%4 %5x%6 fps=%7 duration=%8s output_size=%9x%10 bitrate=%11kbps audio=%12")
                             .arg(isLive ? QStringLiteral("rtmp") : QStringLiteral("local-flv"))
                             .arg(options.outputUrl)
                             .arg(options.region.x())
                             .arg(options.region.y())
                             .arg(options.region.width())
                             .arg(options.region.height())
                             .arg(options.fps)
                             .arg(options.durationSeconds)
                             .arg(options.outputWidth)
                             .arg(options.outputHeight)
                             .arg(options.bitrateKbps)
                             .arg(options.audioEnabled ? QStringLiteral("on") : QStringLiteral("off"));

    const auto startTime = Clock::now();
    int lastLoggedSecond = 0;
    bool captureStoppedEarly = false;
    while (true) {
        QThread::msleep(100);
        // Headless mode has no QApplication event loop; pump queued Qt events
        // (QtMultimedia state notifications etc.) without showing any window.
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - startTime).count();
        const int second = static_cast<int>(elapsedMs / 1000);
        if (second > lastLoggedSecond) {
            lastLoggedSecond = second;
            const CaptureStats captureStats = capturer.snapshot();
            const MediaPipelineStats videoStats = pipeline->stats();
            qInfo().noquote() << QStringLiteral("headless stats elapsed=%1s capture_fps=%2 encoded_frames=%3 packets_written=%4 raw_dropped=%5 packet_dropped=%6 audio_active=%7 audio_frames=%8 audio_packets=%9 audio_pcm_dropped=%10 audio_level=%11 bytes=%12")
                                     .arg(second)
                                     .arg(captureStats.averageFps, 0, 'f', 2)
                                     .arg(videoStats.framesEncoded)
                                     .arg(videoStats.packetsWritten)
                                     .arg(videoStats.rawFramesDropped)
                                     .arg(videoStats.packetsDropped)
                                     .arg(videoStats.audioActive ? 1 : 0)
                                     .arg(videoStats.audioFramesEncoded)
                                     .arg(videoStats.audioPacketsWritten)
                                     .arg(videoStats.audioPcmDropped)
                                     .arg(videoStats.audioLevel, 0, 'f', 4)
                                     .arg(videoStats.bytesWritten);
        }
        if (pipeline->hasFailed()) {
            break;
        }
        if (!capturer.isRunning()) {
            captureStoppedEarly = true;
            break;
        }
        if (elapsedMs >= static_cast<std::int64_t>(options.durationSeconds) * 1000) {
            break;
        }
    }

    capturer.stop();
    pipeline->stop();

    const CaptureStats captureStats = capturer.snapshot();
    const MediaPipelineStats videoStats = pipeline->stats();
    const QString pipelineError = pipeline->lastError();
    const QFileInfo fileInfo(options.outputUrl);
    const qint64 fileSize = isLive ? -1 : (fileInfo.exists() ? fileInfo.size() : -1);
    const bool outputOk = isLive || fileSize > 0;
    const bool ok = !captureStoppedEarly && pipelineError.isEmpty() && captureStats.frames > 0
                    && videoStats.framesEncoded > 0 && videoStats.packetsWritten > 0 && outputOk;

    qInfo().noquote() << QStringLiteral("Headless session finished: ok=%1 mode=%2 output=%3 file_bytes=%4 capture_frames=%5 encoded_frames=%6 packets_written=%7 raw_dropped=%8 packet_dropped=%9 audio_active=%10 audio_frames=%11 audio_packets=%12 audio_pcm_dropped=%13 timeline_clamps=%14 elapsed=%15s avg_capture_ms=%16 error=%17 audio_error=%18")
                             .arg(ok ? 1 : 0)
                             .arg(isLive ? QStringLiteral("rtmp") : QStringLiteral("local-flv"))
                             .arg(options.outputUrl)
                             .arg(fileSize)
                             .arg(captureStats.frames)
                             .arg(videoStats.framesEncoded)
                             .arg(videoStats.packetsWritten)
                             .arg(videoStats.rawFramesDropped)
                             .arg(videoStats.packetsDropped)
                             .arg(videoStats.audioActive ? 1 : 0)
                             .arg(videoStats.audioFramesEncoded)
                             .arg(videoStats.audioPacketsWritten)
                             .arg(videoStats.audioPcmDropped)
                             .arg(videoStats.timelineClamps)
                             .arg(videoStats.elapsedSeconds, 0, 'f', 2)
                             .arg(captureStats.averageCaptureMs, 0, 'f', 2)
                             .arg(pipelineError.isEmpty() ? QStringLiteral("none") : pipelineError)
                             .arg(videoStats.audioError.isEmpty() ? QStringLiteral("none") : videoStats.audioError);

    return ok ? 0 : 1;
}

} // namespace labbeam
