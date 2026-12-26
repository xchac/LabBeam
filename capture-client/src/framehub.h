#pragma once

#include "capturetypes.h"
#include "videopipeline.h"

#include <memory>
#include <mutex>

namespace labbeam {

// Thread-safe bridge between the capture callback and an optional recording
// pipeline. The capture callback holds a shared_ptr to this hub for its whole
// lifetime; the UI may attach/detach a pipeline at any time.
class FramePipelineHub {
public:
    void setPipeline(std::shared_ptr<VideoPipeline> pipeline)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pipeline_ = std::move(pipeline);
    }

    void submit(const CaptureFramePtr& frame)
    {
        std::shared_ptr<VideoPipeline> pipeline;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pipeline = pipeline_;
        }
        if (pipeline) {
            pipeline->submitFrame(frame);
        }
    }

    std::shared_ptr<VideoPipeline> current() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return pipeline_;
    }

private:
    mutable std::mutex mutex_;
    std::shared_ptr<VideoPipeline> pipeline_;
};

} // namespace labbeam
