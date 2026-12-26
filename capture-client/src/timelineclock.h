#pragma once

#include <chrono>
#include <cstdint>

namespace labbeam {

// Video timeline for stage 1B.
//
// FLV/RTMP timestamps use a 1 ms time base. The first encoded frame becomes
// PTS 0; every later frame uses its capturedAt timestamp relative to that
// first frame. Dropped or delayed captures therefore appear as real gaps in
// the output timeline instead of being compressed into "frame index / fps".
//
// If two capture timestamps land on the same millisecond (or go backwards),
// the second timestamp is clamped to last + 1 ms so muxers never see a
// non-monotonic PTS. That should be rare at 30/60/120 fps; the clamp count is
// exposed for diagnostics.
class FrameTimeline {
public:
    using Clock = std::chrono::steady_clock;

    void reset()
    {
        started_ = false;
        start_ = Clock::time_point{};
        lastPtsMs_ = 0;
        clampCount_ = 0;
    }

    // Legacy 1B mode: the first sampled frame becomes PTS 0.
    std::int64_t timestampMs(Clock::time_point capturedAt)
    {
        if (!started_) {
            started_ = true;
            start_ = capturedAt;
            lastPtsMs_ = 0;
            return 0;
        }
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(capturedAt - start_).count();
        if (ms < 0) {
            ms = 0;
        }
        if (ms <= lastPtsMs_) {
            ms = lastPtsMs_ + 1;
            ++clampCount_;
        }
        lastPtsMs_ = ms;
        return ms;
    }

    // Stage 1C A/V mode: every stream shares the same pipeline epoch, so the
    // first video PTS can be a small positive offset instead of 0. Audio uses
    // the same epoch expressed in samples (base offset + sample count).
    std::int64_t timestampSince(Clock::time_point epoch, Clock::time_point capturedAt)
    {
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(capturedAt - epoch).count();
        if (ms < 0) {
            ms = 0;
        }
        if (!started_) {
            started_ = true;
            start_ = epoch;
            lastPtsMs_ = ms;
            return ms;
        }
        if (ms <= lastPtsMs_) {
            ms = lastPtsMs_ + 1;
            ++clampCount_;
        }
        lastPtsMs_ = ms;
        return ms;
    }

    std::uint64_t clampCount() const
    {
        return clampCount_;
    }

private:
    bool started_ = false;
    Clock::time_point start_{};
    std::int64_t lastPtsMs_ = 0;
    std::uint64_t clampCount_ = 0;
};

} // namespace labbeam
