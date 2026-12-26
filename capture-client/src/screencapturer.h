#pragma once

#include "capturetypes.h"

#include <QString>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

namespace labbeam {

// 在独立线程中使用 Win32 GDI BitBlt 采集主桌面。
//
// 设计说明：
//  - 工作线程不接触任何 Qt 控件；唯一的跨线程边界是帧回调与原子计数器。
//  - 回调运行在采集线程上，不得阻塞。阶段 1A 的回调只是把帧发布到
//    单槽预览存储。
//  - 特意使用独立的采集线程，以便阶段 1B 无需重构即可在采集与视频编码
//    之间加入有界队列。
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
