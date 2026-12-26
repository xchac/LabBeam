#pragma once

#include <QImage>
#include <QRect>
#include <QtGlobal>

#include <chrono>
#include <cstdint>
#include <memory>

namespace labbeam {

// A capture request. region is expressed in physical pixels of the primary
// screen (origin at the primary screen's top-left). Stage 1A has no scaling yet.
struct CaptureConfig {
    QRect region;
    int targetFps = 30;
};

// A snapshot of capture-loop counters. All values are real measurements from
// the running capture thread; nothing here is a fixed or promised metric.
struct CaptureStats {
    std::uint64_t attempts = 0;
    std::uint64_t frames = 0;
    std::uint64_t failures = 0;
    double elapsedSeconds = 0.0;
    double averageFps = 0.0;
    double averageCaptureMs = 0.0;
    int width = 0;
    int height = 0;
    int targetFps = 0;
};

// One raw desktop frame. image is QImage::Format_RGB32, top-down.
// capturedAt is taken at the start of the grab (when the screen content is
// sampled). Stage 1B turns it into the real-time video PTS; using the sample
// time instead of the completion time avoids adding grab-duration jitter to
// the timeline.
struct CaptureFrame {
    QImage image;
    std::chrono::steady_clock::time_point capturedAt;
    std::uint64_t sequence = 0;
};

using CaptureFramePtr = std::shared_ptr<const CaptureFrame>;

// Primary screen geometry in physical pixels. Returns an empty QRect if the
// Windows desktop metrics are unavailable (for example, no interactive desktop).
QRect primaryScreenPhysicalRect();

} // namespace labbeam
