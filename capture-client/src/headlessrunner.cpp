#include "headlessrunner.h"

#include "screencapturer.h"
#include "mediapipeline.h"

#include <QDebug>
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
    if (options.outputPath.trimmed().isEmpty()) {
        qCritical() << "Headless mode requires --record <file.flv>";
        return 2;
    }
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
    config.outputPath = options.outputPath;
    config.inputWidth = options.region.width();
    config.inputHeight = options.region.height();
    config.outputWidth = options.outputWidth;
    config.outputHeight = options.outputHeight;
    config.fps = options.fps;
    config.bitrateKbps = options.bitrateKbps;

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

    qInfo().noquote() << QStringLiteral("Headless recording started: output=%1 region=%2,%3 %4x%5 fps=%6 duration=%7s output_size=%8x%9 bitrate=%10kbps")
                             .arg(options.outputPath)
                             .arg(options.region.x())
                             .arg(options.region.y())
                             .arg(options.region.width())
                             .arg(options.region.height())
                             .arg(options.fps)
                             .arg(options.durationSeconds)
                             .arg(options.outputWidth)
                             .arg(options.outputHeight)
                             .arg(options.bitrateKbps);

    const auto startTime = Clock::now();
    int lastLoggedSecond = 0;
    bool captureStoppedEarly = false;
    while (true) {
        QThread::msleep(100);
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - startTime).count();
        const int second = static_cast<int>(elapsedMs / 1000);
        if (second > lastLoggedSecond) {
            lastLoggedSecond = second;
            const CaptureStats captureStats = capturer.snapshot();
            const MediaPipelineStats videoStats = pipeline->stats();
            qInfo().noquote() << QStringLiteral("headless stats elapsed=%1s capture_fps=%2 frames_encoded=%3 packets_written=%4 raw_dropped=%5 packet_dropped=%6 bytes=%7")
                                     .arg(second)
                                     .arg(captureStats.averageFps, 0, 'f', 2)
                                     .arg(videoStats.framesEncoded)
                                     .arg(videoStats.packetsWritten)
                                     .arg(videoStats.rawFramesDropped)
                                     .arg(videoStats.packetsDropped)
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
    const QFileInfo fileInfo(options.outputPath);
    const qint64 fileSize = fileInfo.exists() ? fileInfo.size() : -1;
    const bool ok = !captureStoppedEarly && pipelineError.isEmpty() && captureStats.frames > 0
                    && videoStats.framesEncoded > 0 && videoStats.packetsWritten > 0 && fileSize > 0;

    qInfo().noquote() << QStringLiteral("Headless recording finished: ok=%1 output=%2 file_bytes=%3 capture_frames=%4 encoded_frames=%5 packets_written=%6 raw_dropped=%7 packet_dropped=%8 timeline_clamps=%9 elapsed=%10s avg_capture_ms=%11 error=%12")
                             .arg(ok ? 1 : 0)
                             .arg(options.outputPath)
                             .arg(fileSize)
                             .arg(captureStats.frames)
                             .arg(videoStats.framesEncoded)
                             .arg(videoStats.packetsWritten)
                             .arg(videoStats.rawFramesDropped)
                             .arg(videoStats.packetsDropped)
                             .arg(videoStats.timelineClamps)
                             .arg(videoStats.elapsedSeconds, 0, 'f', 2)
                             .arg(captureStats.averageCaptureMs, 0, 'f', 2)
                             .arg(pipelineError.isEmpty() ? QStringLiteral("none") : pipelineError);

    return ok ? 0 : 1;
}

} // namespace labbeam
