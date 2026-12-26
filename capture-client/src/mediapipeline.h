#pragma once

#include "capturetypes.h"

#include <QString>

#include <cstdint>
#include <memory>

namespace labbeam {

// Configuration for the stage 1B video pipeline (GDI frames -> H.264 -> FLV).
struct MediaPipelineConfig {
    QString outputPath;

    // Optional expected input size. When 0 it is taken from the first frame.
    int inputWidth = 0;
    int inputHeight = 0;

    int outputWidth = 1280;
    int outputHeight = 720;
    int fps = 30;
    int bitrateKbps = 2500;

    std::size_t rawQueueCapacity = 8;
    std::size_t packetQueueCapacity = 32;
};

struct MediaPipelineStats {
    std::uint64_t rawFramesSubmitted = 0;
    std::uint64_t rawFramesDropped = 0;
    std::uint64_t framesEncoded = 0;
    std::uint64_t packetsEnqueued = 0;
    std::uint64_t packetsDropped = 0;
    std::uint64_t packetsWritten = 0;
    std::uint64_t bytesWritten = 0; // sum of written packet payload sizes
    std::uint64_t timelineClamps = 0;
    double elapsedSeconds = 0.0;
    bool running = false;
    bool failed = false;
    QString outputPath;
};

// Capture-frame -> H.264 encoder -> FLV file pipeline.
//
// Thread model:
//   producer (capture thread) -> raw frames (bounded, drop-oldest)
//   encoder thread            -> encoded video packets (bounded, drop-oldest)
//   mux thread                -> FLV file (own AVFormatContext)
//
// Fallback (drain) policy on stop():
//   close raw input -> encoder drains remaining frames and flushes libx264 ->
//   closes packet queue -> muxer drains remaining packets, writes the FLV
//   trailer and closes the file. This keeps local recordings playable.
//
// A MediaPipeline instance is one-shot: create a new instance for each
// recording session. The class is thread-safe for submitFrame()/stop() calls
// from different threads (the capture path and the UI).
class MediaPipeline {
public:
    explicit MediaPipeline(MediaPipelineConfig config);
    ~MediaPipeline();

    MediaPipeline(const MediaPipeline&) = delete;
    MediaPipeline& operator=(const MediaPipeline&) = delete;

    // Opens the encoder and output file, then starts encoder/mux threads.
    // Returns false and sets *error (if non-null) on failure.
    bool start(QString* error = nullptr);

    // Called from the capture thread; never blocks. Returns false if the
    // pipeline is no longer accepting frames (closed/finished).
    bool submitFrame(const CaptureFramePtr& frame);

    // Stops accepting frames, drains the queues, flushes the encoder, writes
    // the trailer and joins both worker threads. Idempotent.
    void stop();

    bool isRunning() const;
    bool hasFailed() const;
    QString lastError() const;
    MediaPipelineStats stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace labbeam
