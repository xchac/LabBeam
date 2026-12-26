#pragma once

#include "capturetypes.h"

#include <QString>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

namespace labbeam {

// Captures the primary desktop with Win32 GDI BitBlt on its own thread.
//
// Design notes:
//  - No Qt widget is touched from the worker thread; the only cross-thread
//    boundary is the frame callback and atomic counters.
//  - The callback runs on the capture thread and must not block. Stage 1A's
//    callback just publishes into a single-slot preview store.
//  - This is deliberately a dedicated capture thread so stage 1B can put a
//    bounded queue between capture and video encoding without restructuring.
class ScreenCapturer {
public:
    using FrameCallback = std::function<void(const CaptureFramePtr&)>;

    ScreenCapturer();
    ~ScreenCapturer();

    ScreenCapturer(const ScreenCapturer&) = delete;
    ScreenCapturer& operator=(const ScreenCapturer&) = delete;

    bool start(const CaptureConfig& config, FrameCallback onFrame);
    void stop();

    bool isRunning() const;
    CaptureStats snapshot() const;
    QString lastError() const;

private:
    void threadMain(CaptureConfig config, FrameCallback onFrame);
    void setError(const QString& error);

    std::thread worker_;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> running_{false};

    std::atomic<std::uint64_t> attempts_{0};
    std::atomic<std::uint64_t> frames_{0};
    std::atomic<std::uint64_t> failures_{0};
    std::atomic<std::int64_t> startedAtNs_{0};
    std::atomic<std::int64_t> endedAtNs_{0};
    std::atomic<std::int64_t> captureTimeNs_{0};
    std::atomic<int> width_{0};
    std::atomic<int> height_{0};
    std::atomic<int> targetFps_{0};

    mutable std::mutex errorMutex_;
    QString error_;
};

} // namespace labbeam
