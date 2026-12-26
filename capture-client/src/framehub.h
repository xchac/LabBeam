#pragma once

#include "capturetypes.h"
#include "mediapipeline.h"

#include <memory>
#include <mutex>

namespace labbeam {

// 采集回调与可选录制管线之间的线程安全桥接。
// 采集回调在其整个生命周期内持有指向本 hub 的 shared_ptr；
// UI 可随时挂载或卸载管线。
class FramePipelineHub {
public:
    void setPipeline(std::shared_ptr<MediaPipeline> pipeline)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pipeline_ = std::move(pipeline);
    }

    void submit(const CaptureFramePtr& frame)
    {
        std::shared_ptr<MediaPipeline> pipeline;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pipeline = pipeline_;
        }
        if (pipeline) {
            pipeline->submitFrame(frame);
        }
    }

    std::shared_ptr<MediaPipeline> current() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return pipeline_;
    }

private:
    mutable std::mutex mutex_;
    std::shared_ptr<MediaPipeline> pipeline_;
};

} // namespace labbeam
