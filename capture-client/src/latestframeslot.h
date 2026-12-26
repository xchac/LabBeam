#pragma once

#include "capturetypes.h"

#include <cstdint>
#include <memory>
#include <mutex>

namespace labbeam {

// A single-slot "latest frame" store between the capture thread and the GUI.
//
// Why not a queue or a normal Qt signal here?
//  - Preview is best-effort. If the GUI is busy, the newest desktop frame is
//    more useful than replaying stale frames; stage 1A has no unbounded signal
//    backlog and a slow UI cannot stall the capture thread.
//  - The future encode path gets its own bounded queue in stage 1B; preview
//    and encoding must not share one drop policy.
class LatestFrameSlot {
public:
    void submit(CaptureFramePtr frame)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        latest_ = std::move(frame);
        ++generation_;
    }

    // Returns a new frame only when one has arrived since the previous call.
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
