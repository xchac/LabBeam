#pragma once

#include "capturetypes.h"

#include <QString>

#include <cstdint>
#include <memory>

namespace labbeam {

// 对 rtmp:// 和 rtmps:// 输出返回 true。本地路径（包括 file://）会写成本地
// FLV 文件。UI、无头 CLI 和管线共用此函数。
bool isRtmpOutputUrl(const QString& url);

// 媒体管线配置（阶段 1B：视频/FLV；阶段 1C：增加音频 + RTMP）。
// outputUrl 可以是本地 .flv 路径或 rtmp(s):// URL。
struct MediaPipelineConfig {
    QString outputUrl;

    // 可选的预期输入尺寸。为 0 时取第一帧的尺寸。
    int inputWidth = 0;
    int inputHeight = 0;

    int outputWidth = 1280;
    int outputHeight = 720;
    int fps = 30;
    int bitrateKbps = 2500;

    // 阶段 1C 音频：默认麦克风，48 kHz / 立体声 / Int16 -> AAC。
    // 音频是尽力而为的：采集或编码器初始化失败时视频继续，
    // 具体原因由 audioError 说明。
    bool audioEnabled = true;
    int audioBitrateKbps = 128;

    std::size_t rawQueueCapacity = 8;
    std::size_t packetQueueCapacity = 32;      // 视频数据包
    std::size_t pcmQueueCapacity = 64;         // 麦克风数据块
    std::size_t audioPacketQueueCapacity = 32; // AAC 数据包
};

struct MediaPipelineStats {
    // 视频路径（GDI -> 原始帧 -> H.264）。
    std::uint64_t rawFramesSubmitted = 0;
    std::uint64_t rawFramesDropped = 0;
    std::uint64_t framesEncoded = 0;

    // 音频路径（麦克风 -> PCM -> AAC）。
    bool audioRequested = false;
    bool audioActive = false;
    QString audioDevice;
    QString audioError;
    std::uint64_t audioChunks = 0;
    std::uint64_t audioPcmDropped = 0;
    std::uint64_t audioFramesEncoded = 0;
    double audioLevel = 0.0; // 最近一个 PCM 数据块的峰值，范围 0.0..1.0

    // 数据包队列 + muxer。合计值包含视频流和音频流。
    std::uint64_t packetsEnqueued = 0;
    std::uint64_t packetsDropped = 0;
    std::uint64_t packetsWritten = 0;
    std::uint64_t bytesWritten = 0; // 负载字节数（所有流）
    std::uint64_t videoPacketsDropped = 0;
    std::uint64_t audioPacketsDropped = 0;
    std::uint64_t videoPacketsWritten = 0;
    std::uint64_t audioPacketsWritten = 0;
    std::uint64_t audioBytesWritten = 0;

    std::uint64_t timelineClamps = 0;
    double elapsedSeconds = 0.0;
    bool running = false;
    bool failed = false;
    bool live = false; // outputUrl 为 RTMP/RTMPS 时为 true
    QString outputUrl;
};

// 采集帧 + 麦克风 -> H.264/AAC -> FLV 文件（阶段 1C 增加 RTMP）。
//
// 线程模型：
//   采集线程 -> 原始视频帧（容量 8，丢弃最旧）-> 视频编码器
//   Qt 音频线程 -> PCM 数据块（容量 64，丢弃最旧）-> 音频编码器
//   视频/音频编码线程 -> 视频/音频数据包队列（容量 32；
//       视频立即丢弃最旧，音频等待约 20 ms 后再丢弃最旧）
//   mux 线程 -> 查看两个数据包队列的队首，先写入 DTS 较小者，
//       独占唯一的 AVFormatContext，写入 FLV trailer 并关闭输出。
//
// 音视频时间：音频启用时，视频 PTS = (sampledAt - 管线 epoch)，时基 1 ms；
// 音频 PTS = 基础采样偏移 + 已编码采样数，时基 1/48000。音频被禁用或不可用时，
// 视频沿用阶段 1B 的规则（首帧 = PTS 0）。B 帧已禁用，因此 DTS = PTS。
//
// stop() 的降级（drain）策略：
//   关闭原始视频 + PCM 输入，停止麦克风回调，让编码器排空/刷新
//   （libx264 + 原生 AAC），关闭数据包队列，让 muxer 写完剩余数据包和
//   trailer，然后 join。音频失败不会中止视频流；致命的 FFmpeg 错误
//   通过 lastError() 报告。
//
// MediaPipeline 实例只能使用一次：每个会话创建一个新实例。该类别对
// 采集线程调用 submitFrame()、以及所属 GUI/主线程调用 start()/stop()/stats()
// 是线程安全的。
class MediaPipeline {
public:
    explicit MediaPipeline(MediaPipelineConfig config);
    ~MediaPipeline();

    MediaPipeline(const MediaPipeline&) = delete;
    MediaPipeline& operator=(const MediaPipeline&) = delete;

    // 打开编码器与输出，启动麦克风采集，然后开始编码与封装。
    // 发生致命失败时返回 false，并在 error 非空时写入 *error。
    bool start(QString* error = nullptr);

    // 由采集线程调用；永不阻塞。若管线已不再接收帧（已关闭/已结束）
    // 则返回 false。
    bool submitFrame(const CaptureFramePtr& frame);

    // 停止接收输入，排空/刷新，写入 trailer 并 join 所有工作线程。
    // 幂等；必须在所属主线程中调用。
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
