#pragma once

#include <chrono>
#include <cstdint>

namespace labbeam {

// 阶段 1B 的视频时间轴。
//
// FLV/RTMP 时间戳使用 1 ms 时基。第一帧编码帧的 PTS 为 0；之后每帧都使用
// 相对于第一帧的 capturedAt 时间戳。因此被丢弃或延迟的采集会在输出时间轴上
// 表现为真实间隙，而不会被压缩成“帧序号 / fps”。
//
// 如果两个采集时间戳落在同一毫秒（或时间倒退），第二个时间戳会被钳制为
// last + 1 ms，确保 muxer 不会看到非单调的 PTS。在 30/60/120 fps 下这种情况
// 应很少出现；钳制次数会暴露出来供诊断使用。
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

    // 旧版 1B 模式：第一帧被采样的帧成为 PTS 0。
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

    // 阶段 1C 音视频模式：所有流共享同一个管线 epoch，因此首个视频 PTS
    // 可以是较小的正偏移而不必为 0。音频用采样数表示同一 epoch
    // （基础偏移 + 采样数）。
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
