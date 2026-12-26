#pragma once

#include "capturetypes.h"

#include <QString>

#include <cstdint>
#include <memory>

namespace labbeam {

// True for rtmp:// and rtmps:// outputs. Local paths (including file://) are
// written as local FLV files. Shared by the UI, headless CLI and pipeline.
bool isRtmpOutputUrl(const QString& url);

// Configuration for the media pipeline (stage 1B: video/FLV; stage 1C: add
// audio + RTMP). outputUrl is either a local .flv path or an rtmp(s):// URL.
struct MediaPipelineConfig {
    QString outputUrl;

    // Optional expected input size. When 0 it is taken from the first frame.
    int inputWidth = 0;
    int inputHeight = 0;

    int outputWidth = 1280;
    int outputHeight = 720;
    int fps = 30;
    int bitrateKbps = 2500;

    // Stage 1C audio: default microphone, 48 kHz / stereo / Int16 -> AAC.
    // Audio is best-effort: if capture or encoder setup fails, video continues
    // and audioError explains why.
    bool audioEnabled = true;
    int audioBitrateKbps = 128;

    std::size_t rawQueueCapacity = 8;
    std::size_t packetQueueCapacity = 32;      // video packets
    std::size_t pcmQueueCapacity = 64;         // microphone chunks
    std::size_t audioPacketQueueCapacity = 32; // AAC packets
};

struct MediaPipelineStats {
    // Video path (GDI -> raw frames -> H.264).
    std::uint64_t rawFramesSubmitted = 0;
    std::uint64_t rawFramesDropped = 0;
    std::uint64_t framesEncoded = 0;

    // Audio path (microphone -> PCM -> AAC).
    bool audioRequested = false;
    bool audioActive = false;
    QString audioDevice;
    QString audioError;
    std::uint64_t audioChunks = 0;
    std::uint64_t audioPcmDropped = 0;
    std::uint64_t audioFramesEncoded = 0;
    double audioLevel = 0.0; // peak of the last PCM chunk, 0.0..1.0

    // Packet queues + muxer. Totals include both video and audio streams.
    std::uint64_t packetsEnqueued = 0;
    std::uint64_t packetsDropped = 0;
    std::uint64_t packetsWritten = 0;
    std::uint64_t bytesWritten = 0; // payload bytes (all streams)
    std::uint64_t videoPacketsDropped = 0;
    std::uint64_t audioPacketsDropped = 0;
    std::uint64_t videoPacketsWritten = 0;
    std::uint64_t audioPacketsWritten = 0;
    std::uint64_t audioBytesWritten = 0;

    std::uint64_t timelineClamps = 0;
    double elapsedSeconds = 0.0;
    bool running = false;
    bool failed = false;
    bool live = false; // true when outputUrl is RTMP/RTMPS
    QString outputUrl;
};

// Capture-frame + microphone -> H.264/AAC -> FLV file (RTMP added in stage 1C).
//
// Thread model:
//   capture thread -> raw video frames (bounded 8, drop-oldest) -> video encoder
//   Qt audio thread -> PCM chunks (bounded 64, drop-oldest) -> audio encoder
//   video/audio encoder threads -> video/audio packet queues (bounded 32;
//       video drops oldest immediately, audio waits ~20 ms then drops oldest)
//   mux thread -> peeks both packet queues, writes the smaller DTS first,
//       owns the single AVFormatContext, writes FLV trailer and closes output.
//
// A/V timing: with audio active, video PTS = (sampledAt - pipeline epoch) in a
// 1 ms base and audio PTS = base sample offset + encoded samples in a 1/48000
// base. With audio disabled/unavailable, video keeps the stage 1B rule (first
// frame = PTS 0). B-frames are disabled so DTS = PTS.
//
// Fallback (drain) policy on stop():
//   close raw video + PCM inputs, stop the microphone callback, let encoders
//   drain/flush (libx264 + native AAC), close packet queues, let the muxer write
//   remaining packets and the trailer, then join. Audio failures do not abort
//   the video stream; fatal FFmpeg errors are reported via lastError().
//
// A MediaPipeline instance is one-shot: create a new instance per session. The
// class is thread-safe for submitFrame() calls from the capture thread and
// start()/stop()/stats() from the owning GUI/main thread.
class MediaPipeline {
public:
    explicit MediaPipeline(MediaPipelineConfig config);
    ~MediaPipeline();

    MediaPipeline(const MediaPipeline&) = delete;
    MediaPipeline& operator=(const MediaPipeline&) = delete;

    // Opens encoders/output, starts microphone capture, then begins encoding
    // and muxing. Returns false and sets *error (if non-null) on fatal failure.
    bool start(QString* error = nullptr);

    // Called from the capture thread; never blocks. Returns false if the
    // pipeline is no longer accepting frames (closed/finished).
    bool submitFrame(const CaptureFramePtr& frame);

    // Stops accepting inputs, drains/flushes, writes the trailer and joins all
    // worker threads. Idempotent; must be called from the owning main thread.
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
