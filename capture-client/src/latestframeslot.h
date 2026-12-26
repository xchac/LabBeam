#pragma once

#include "capturetypes.h"

#include <cstdint>
#include <memory>
#include <mutex>

namespace labbeam {

// 采集线程与 GUI 之间的单槽“最新帧”存储。
//
// 这里为什么不使用队列或普通 Qt 信号？
//  - 预览是尽力而为的。如果 GUI 忙碌，最新的桌面帧比回放过期帧更有用；
//    阶段 1A 不会产生无界的信号积压，慢速 UI 也不会拖住采集线程。
//  - 后续的编码路径在阶段 1B 会有自己的有界队列；预览与编码不能共用
//    同一套丢弃策略。
class LatestFrameSlot {
public:
    void submit(CaptureFramePtr frame)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        latest_ = std::move(frame);
        ++generation_;
    }

    // 仅当自上次调用以来有新帧到达时才返回该帧。
    CaptureFramePtr takeLatest()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!latest_ || consumedGeneration_ == generation_) {
            return {};
        }
        consumedGeneration_ = generation_;
        return latest_;
    }

    void clear()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        latest_.reset();
        ++generation_;
        consumedGeneration_ = generation_;
    }

private:
    mutable std::mutex mutex_;
    CaptureFramePtr latest_;
    std::uint64_t generation_ = 0;
    std::uint64_t consumedGeneration_ = 0;
};

} // namespace labbeam
