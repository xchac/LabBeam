#include "videopipeline.h"

#include "boundedqueue.h"
#include "timelineclock.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/error.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace labbeam {
namespace {

using Clock = std::chrono::steady_clock;
using PacketPtr = std::shared_ptr<AVPacket>;

constexpr AVRational kVideoTimeBase{1, 1000};
constexpr int kOutputFpsMin = 1;
constexpr int kOutputFpsMax = 120;

std::int64_t nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
}

QString ffError(int code)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, buffer, sizeof(buffer));
    return QString::fromUtf8(buffer);
}

void ffmpegLogCallback(void* context, int level, const char* format, va_list args)
{
    Q_UNUSED(context);
    if (level > AV_LOG_WARNING) {
        return;
    }
    char buffer[1024] = {};
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    QString message = QString::fromUtf8(buffer).trimmed();
    if (!message.isEmpty()) {
        qWarning().noquote() << "[ffmpeg]" << message;
    }
}

void installFfmpegLogBridge()
{
    static std::once_flag once;
    std::call_once(once, []() {
        av_log_set_level(AV_LOG_WARNING);
        av_log_set_callback(ffmpegLogCallback);
    });
}

PacketPtr makePacket()
{
    AVPacket* packet = av_packet_alloc();
    if (!packet) {
        return {};
    }
    return PacketPtr(packet, [](AVPacket* value) {
        if (value) {
            av_packet_free(&value);
        }
    });
}

struct FitGeometry {
    int fitWidth = 0;
    int fitHeight = 0;
    int offsetX = 0;
    int offsetY = 0;
};

// Letterbox the captured image into the fixed output size. Keeps aspect ratio
// and uses even coordinates so YUV 4:2:0 chroma planes stay aligned.
FitGeometry fitGeometry(int inputWidth, int inputHeight, int outputWidth, int outputHeight)
{
    FitGeometry geometry;
    const double scale = std::min(static_cast<double>(outputWidth) / inputWidth,
                                  static_cast<double>(outputHeight) / inputHeight);
    int fitWidth = static_cast<int>(std::lround(inputWidth * scale));
    int fitHeight = static_cast<int>(std::lround(inputHeight * scale));
    fitWidth = std::clamp(fitWidth & ~1, 2, outputWidth);
    fitHeight = std::clamp(fitHeight & ~1, 2, outputHeight);
    geometry.fitWidth = fitWidth;
    geometry.fitHeight = fitHeight;
    geometry.offsetX = ((outputWidth - fitWidth) / 2) & ~1;
    geometry.offsetY = ((outputHeight - fitHeight) / 2) & ~1;
    return geometry;
}

} // namespace

struct VideoPipeline::Impl {
    explicit Impl(VideoPipelineConfig cfg)
        : config(std::move(cfg))
        , rawQueue(config.rawQueueCapacity)
        , packetQueue(config.packetQueueCapacity)
    {
    }

    VideoPipelineConfig config;
    BoundedQueue<CaptureFramePtr> rawQueue;
    BoundedQueue<PacketPtr> packetQueue;

    std::thread encoderThread;
    std::thread muxThread;

    std::atomic<bool> started{false};
    std::atomic<bool> running{false};
    std::atomic<bool> failed{false};

    std::atomic<std::uint64_t> rawFramesSubmitted{0};
    std::atomic<std::uint64_t> framesEncoded{0};
    std::atomic<std::uint64_t> packetsEnqueued{0};
    std::atomic<std::uint64_t> packetsWritten{0};
    std::atomic<std::uint64_t> bytesWritten{0};
    std::atomic<std::uint64_t> timelineClamps{0};

    std::atomic<std::int64_t> startedAtNs{0};
    std::atomic<std::int64_t> endedAtNs{0};

    mutable std::mutex errorMutex;
    QString error;

    // Opened synchronously in start(); then owned by exactly one worker thread.
    AVCodecContext* encoderCtx = nullptr;
    AVFormatContext* formatCtx = nullptr;
    AVStream* stream = nullptr;

    bool start(QString* errorOut);
    void encoderMain();
    void muxMain();
    void stop();
    void freeEncoderContext();
    void freeMuxContext(bool writeTrailer, bool* trailerFailed = nullptr);
    void setError(const QString& message);
    QString lastError() const;
    VideoPipelineStats snapshot() const;
};

void VideoPipeline::Impl::setError(const QString& message)
{
    std::lock_guard<std::mutex> lock(errorMutex);
    if (error.isEmpty()) {
        error = message;
    }
    failed.store(true, std::memory_order_release);
}

QString VideoPipeline::Impl::lastError() const
{
    std::lock_guard<std::mutex> lock(errorMutex);
    return error;
}

void VideoPipeline::Impl::freeEncoderContext()
{
    if (encoderCtx) {
        avcodec_free_context(&encoderCtx);
    }
}

void VideoPipeline::Impl::freeMuxContext(bool writeTrailer, bool* trailerFailed)
{
    if (formatCtx) {
        if (formatCtx->pb && writeTrailer) {
            const int ret = av_write_trailer(formatCtx);
            if (trailerFailed) {
                *trailerFailed = ret < 0;
            }
        }
        if (formatCtx->pb) {
            avio_closep(&formatCtx->pb);
        }
        avformat_free_context(formatCtx);
        formatCtx = nullptr;
    }
    stream = nullptr;
}

bool VideoPipeline::Impl::start(QString* errorOut)
{
    auto fail = [&](const QString& message) {
        setError(message);
        freeEncoderContext();
        freeMuxContext(false);
        running.store(false, std::memory_order_release);
        if (errorOut) {
            *errorOut = message;
        }
        return false;
    };

    if (started.exchange(true)) {
        if (errorOut) {
            *errorOut = QStringLiteral("VideoPipeline can only be started once");
        }
        return false;
    }

    if (config.outputPath.trimmed().isEmpty()) {
        return fail(QStringLiteral("Output path is empty"));
    }
    if (config.outputWidth < 2 || config.outputHeight < 2 || (config.outputWidth & 1) != 0
        || (config.outputHeight & 1) != 0) {
        return fail(QStringLiteral("Output size must be positive and even: %1x%2")
                        .arg(config.outputWidth)
                        .arg(config.outputHeight));
    }
    if (config.fps < kOutputFpsMin || config.fps > kOutputFpsMax) {
        return fail(QStringLiteral("Invalid encoder FPS: %1").arg(config.fps));
    }
    if (config.bitrateKbps <= 0) {
        return fail(QStringLiteral("Invalid video bitrate: %1 kbps").arg(config.bitrateKbps));
    }

    const QFileInfo outputInfo(config.outputPath);
    const QString outputDir = outputInfo.absolutePath();
    if (!QDir().mkpath(outputDir)) {
        return fail(QStringLiteral("Cannot create output directory: %1").arg(outputDir));
    }

    {
        std::lock_guard<std::mutex> lock(errorMutex);
        error.clear();
    }
    failed.store(false, std::memory_order_release);
    rawFramesSubmitted.store(0);
    framesEncoded.store(0);
    packetsEnqueued.store(0);
    packetsWritten.store(0);
    bytesWritten.store(0);
    timelineClamps.store(0);
    startedAtNs.store(nowNs());
    endedAtNs.store(0);

    installFfmpegLogBridge();

    const AVCodec* codec = avcodec_find_encoder_by_name("libx264");
    if (!codec) {
        return fail(QStringLiteral("FFmpeg libx264 encoder was not found in this build"));
    }

    encoderCtx = avcodec_alloc_context3(codec);
    if (!encoderCtx) {
        return fail(QStringLiteral("avcodec_alloc_context3 failed"));
    }

    encoderCtx->codec_type = AVMEDIA_TYPE_VIDEO;
    encoderCtx->codec_id = AV_CODEC_ID_H264;
    encoderCtx->pix_fmt = AV_PIX_FMT_YUV420P;
    encoderCtx->width = config.outputWidth;
    encoderCtx->height = config.outputHeight;
    encoderCtx->time_base = kVideoTimeBase;
    encoderCtx->framerate = AVRational{config.fps, 1};
    encoderCtx->gop_size = std::max(1, config.fps * 2);
    encoderCtx->max_b_frames = 0;
    encoderCtx->bit_rate = static_cast<std::int64_t>(config.bitrateKbps) * 1000;
    encoderCtx->rc_max_rate = encoderCtx->bit_rate;
    encoderCtx->rc_buffer_size = static_cast<int>(encoderCtx->bit_rate * 2);
    encoderCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    auto setOption = [&](const char* key, const char* value) -> bool {
        const int ret = av_opt_set(encoderCtx->priv_data, key, value, 0);
        if (ret < 0) {
            setError(QStringLiteral("libx264 option %1=%2 failed: %3")
                         .arg(QString::fromLatin1(key), QString::fromLatin1(value), ffError(ret)));
            return false;
        }
        return true;
    };
    if (!setOption("preset", "veryfast") || !setOption("tune", "zerolatency")
        || !setOption("profile", "baseline")) {
        const QString message = lastError();
        return fail(message);
    }

    int ret = avcodec_open2(encoderCtx, codec, nullptr);
    if (ret < 0) {
        return fail(QStringLiteral("avcodec_open2(libx264) failed: %1").arg(ffError(ret)));
    }

    const QByteArray outputPathUtf8 = config.outputPath.toUtf8();
    ret = avformat_alloc_output_context2(&formatCtx, nullptr, "flv", outputPathUtf8.constData());
    if (ret < 0 || !formatCtx) {
        return fail(QStringLiteral("avformat_alloc_output_context2(flv) failed: %1").arg(ffError(ret)));
    }

    stream = avformat_new_stream(formatCtx, nullptr);
    if (!stream) {
        return fail(QStringLiteral("avformat_new_stream failed"));
    }
    stream->time_base = kVideoTimeBase;
    ret = avcodec_parameters_from_context(stream->codecpar, encoderCtx);
    if (ret < 0) {
        return fail(QStringLiteral("avcodec_parameters_from_context failed: %1").arg(ffError(ret)));
    }

    if (!(formatCtx->oformat->flags & AVFMT_NOFILE)) {
        ret = avio_open(&formatCtx->pb, outputPathUtf8.constData(), AVIO_FLAG_WRITE);
        if (ret < 0) {
            return fail(QStringLiteral("Cannot open output file %1: %2").arg(config.outputPath, ffError(ret)));
        }
    }

    ret = avformat_write_header(formatCtx, nullptr);
    if (ret < 0) {
        const QString message = QStringLiteral("avformat_write_header(flv) failed: %1").arg(ffError(ret));
        freeMuxContext(false);
        QFile::remove(config.outputPath);
        return fail(message);
    }

    running.store(true, std::memory_order_release);

    try {
        encoderThread = std::thread(&Impl::encoderMain, this);
        muxThread = std::thread(&Impl::muxMain, this);
    } catch (const std::exception& exception) {
        rawQueue.close();
        packetQueue.close();
        if (encoderThread.joinable()) {
            encoderThread.join();
        }
        if (muxThread.joinable()) {
            muxThread.join();
        }
        // Whichever worker never started still has its context owned here.
        freeEncoderContext();
        freeMuxContext(false);
        running.store(false, std::memory_order_release);
        endedAtNs.store(nowNs());
        const QString message = QStringLiteral("Failed to start pipeline threads: %1")
                                    .arg(QString::fromUtf8(exception.what()));
        setError(message);
        if (errorOut) {
            *errorOut = message;
        }
        return false;
    }

    if (errorOut) {
        errorOut->clear();
    }
    return true;
}

void VideoPipeline::Impl::encoderMain()
{
    AVCodecContext* ctx = encoderCtx;
    encoderCtx = nullptr; // ownership moved to this thread

    FrameTimeline timeline;
    SwsContext* sws = nullptr;
    int swsInputWidth = 0;
    int swsInputHeight = 0;
    FitGeometry geometry;
    std::uint64_t encodedFrames = 0;

    auto pushRemainingPackets = [&]() -> bool {
        for (;;) {
            PacketPtr packet = makePacket();
            if (!packet) {
                setError(QStringLiteral("av_packet_alloc failed"));
                return false;
            }
            const int ret = avcodec_receive_packet(ctx, packet.get());
            if (ret == 0) {
                packet->stream_index = 0;
                packetsEnqueued.fetch_add(1, std::memory_order_relaxed);
                packetQueue.pushDropOldest(std::move(packet));
            } else if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
                return true;
            } else {
                setError(QStringLiteral("avcodec_receive_packet failed: %1").arg(ffError(ret)));
                return false;
            }
        }
    };

    CaptureFramePtr captureFrame;
    while (rawQueue.pop(captureFrame)) {
        if (!captureFrame || captureFrame->image.isNull()) {
            continue;
        }
        const QImage& image = captureFrame->image;
        const int inputWidth = image.width();
        const int inputHeight = image.height();
        if (inputWidth <= 0 || inputHeight <= 0 || image.format() != QImage::Format_RGB32) {
            setError(QStringLiteral("Unexpected capture frame (size %1x%2, format %3)")
                         .arg(inputWidth)
                         .arg(inputHeight)
                         .arg(static_cast<int>(image.format())));
            break;
        }

        if (inputWidth != swsInputWidth || inputHeight != swsInputHeight) {
            if (sws) {
                sws_freeContext(sws);
                sws = nullptr;
            }
            geometry = fitGeometry(inputWidth, inputHeight, config.outputWidth, config.outputHeight);
            sws = sws_getContext(inputWidth, inputHeight, AV_PIX_FMT_BGRA,
                                 geometry.fitWidth, geometry.fitHeight, AV_PIX_FMT_YUV420P,
                                 SWS_BILINEAR, nullptr, nullptr, nullptr);
            if (!sws) {
                setError(QStringLiteral("sws_getContext failed for %1x%2").arg(inputWidth).arg(inputHeight));
                break;
            }
            swsInputWidth = inputWidth;
            swsInputHeight = inputHeight;
            qInfo().noquote() << QStringLiteral("Video pipeline: input %1x%2 -> fit %3x%4 into %5x%6 (offset %7,%8)")
                                     .arg(inputWidth)
                                     .arg(inputHeight)
                                     .arg(geometry.fitWidth)
                                     .arg(geometry.fitHeight)
                                     .arg(config.outputWidth)
                                     .arg(config.outputHeight)
                                     .arg(geometry.offsetX)
                                     .arg(geometry.offsetY);
        }

        AVFrame* frame = av_frame_alloc();
        if (!frame) {
            setError(QStringLiteral("av_frame_alloc failed"));
            break;
        }
        frame->format = AV_PIX_FMT_YUV420P;
        frame->width = config.outputWidth;
        frame->height = config.outputHeight;
        const int allocRet = av_frame_get_buffer(frame, 32);
        if (allocRet < 0) {
            setError(QStringLiteral("av_frame_get_buffer failed: %1").arg(ffError(allocRet)));
            av_frame_free(&frame);
            break;
        }

        // Black letterbox bars: limited-range black for YUV420P.
        for (int y = 0; y < frame->height; ++y) {
            std::memset(frame->data[0] + y * frame->linesize[0], 16, static_cast<std::size_t>(frame->width));
        }
        for (int y = 0; y < frame->height / 2; ++y) {
            std::memset(frame->data[1] + y * frame->linesize[1], 128, static_cast<std::size_t>(frame->width / 2));
            std::memset(frame->data[2] + y * frame->linesize[2], 128, static_cast<std::size_t>(frame->width / 2));
        }

        const uint8_t* sourceData[4] = {image.constBits(), nullptr, nullptr, nullptr};
        int sourceLinesize[4] = {static_cast<int>(image.bytesPerLine()), 0, 0, 0};
        uint8_t* destinationData[4] = {
            frame->data[0] + geometry.offsetY * frame->linesize[0] + geometry.offsetX,
            frame->data[1] + (geometry.offsetY / 2) * frame->linesize[1] + geometry.offsetX / 2,
            frame->data[2] + (geometry.offsetY / 2) * frame->linesize[2] + geometry.offsetX / 2,
            nullptr,
        };
        int destinationLinesize[4] = {frame->linesize[0], frame->linesize[1], frame->linesize[2], 0};
        const int scaled = sws_scale(sws, sourceData, sourceLinesize, 0, inputHeight,
                                     destinationData, destinationLinesize);
        if (scaled != geometry.fitHeight) {
            setError(QStringLiteral("sws_scale returned %1 rows, expected %2").arg(scaled).arg(geometry.fitHeight));
            av_frame_free(&frame);
            break;
        }

        frame->pts = timeline.timestampMs(captureFrame->capturedAt);
        timelineClamps.store(timeline.clampCount(), std::memory_order_relaxed);

        const int sendRet = avcodec_send_frame(ctx, frame);
        av_frame_free(&frame);
        if (sendRet < 0) {
            setError(QStringLiteral("avcodec_send_frame failed: %1").arg(ffError(sendRet)));
            break;
        }
        ++encodedFrames;
        framesEncoded.store(encodedFrames, std::memory_order_relaxed);

        if (!pushRemainingPackets()) {
            break;
        }
    }

    if (!failed.load(std::memory_order_acquire)) {
        const int flushRet = avcodec_send_frame(ctx, nullptr);
        if (flushRet < 0 && flushRet != AVERROR_EOF) {
            setError(QStringLiteral("avcodec_send_frame(flush) failed: %1").arg(ffError(flushRet)));
        } else {
            pushRemainingPackets();
        }
    }

    if (sws) {
        sws_freeContext(sws);
    }
    // Always close the packet queue so the muxer can finish and write the
    // trailer (even after an encoder error, best effort).
    packetQueue.close();
    avcodec_free_context(&ctx);
}

void VideoPipeline::Impl::muxMain()
{
    AVFormatContext* context = formatCtx;
    formatCtx = nullptr; // ownership moved to this thread
    stream = nullptr;

    PacketPtr packet;
    while (packetQueue.pop(packet)) {
        if (!packet) {
            continue;
        }
        packet->stream_index = 0;
        av_packet_rescale_ts(packet.get(), kVideoTimeBase, context->streams[0]->time_base);
        const int payloadSize = packet->size;
        const int ret = av_interleaved_write_frame(context, packet.get());
        if (ret < 0) {
            setError(QStringLiteral("av_interleaved_write_frame failed: %1").arg(ffError(ret)));
            break;
        }
        packetsWritten.fetch_add(1, std::memory_order_relaxed);
        bytesWritten.fetch_add(static_cast<std::uint64_t>(payloadSize), std::memory_order_relaxed);
    }

    bool trailerFailed = false;
    const QString errorBeforeTrailer = lastError();
    const int trailerRet = context->pb ? av_write_trailer(context) : 0;
    if (trailerRet < 0) {
        trailerFailed = true;
        if (errorBeforeTrailer.isEmpty()) {
            setError(QStringLiteral("av_write_trailer failed: %1").arg(ffError(trailerRet)));
        }
    }
    if (context->pb) {
        avio_closep(&context->pb);
    }
    avformat_free_context(context);
    Q_UNUSED(trailerFailed);

    running.store(false, std::memory_order_release);
    endedAtNs.store(nowNs(), std::memory_order_relaxed);
}

void VideoPipeline::Impl::stop()
{
    if (!started.load(std::memory_order_acquire)) {
        return;
    }
    rawQueue.close();
    if (encoderThread.joinable()) {
        if (encoderThread.get_id() != std::this_thread::get_id()) {
            encoderThread.join();
        }
    }
    if (muxThread.joinable()) {
        if (muxThread.get_id() != std::this_thread::get_id()) {
            muxThread.join();
        }
    }
    running.store(false, std::memory_order_release);
    if (endedAtNs.load(std::memory_order_relaxed) == 0) {
        endedAtNs.store(nowNs(), std::memory_order_relaxed);
    }
}

VideoPipelineStats VideoPipeline::Impl::snapshot() const
{
    VideoPipelineStats stats;
    stats.rawFramesSubmitted = rawFramesSubmitted.load(std::memory_order_relaxed);
    stats.rawFramesDropped = rawQueue.dropped();
    stats.framesEncoded = framesEncoded.load(std::memory_order_relaxed);
    stats.packetsEnqueued = packetsEnqueued.load(std::memory_order_relaxed);
    stats.packetsDropped = packetQueue.dropped();
    stats.packetsWritten = packetsWritten.load(std::memory_order_relaxed);
    stats.bytesWritten = bytesWritten.load(std::memory_order_relaxed);
    stats.timelineClamps = timelineClamps.load(std::memory_order_relaxed);
    stats.running = running.load(std::memory_order_acquire);
    stats.failed = failed.load(std::memory_order_acquire);
    stats.outputPath = config.outputPath;

    const std::int64_t start = startedAtNs.load(std::memory_order_relaxed);
    if (start > 0) {
        const std::int64_t ended = endedAtNs.load(std::memory_order_relaxed);
        const std::int64_t end = ended > 0 ? ended : nowNs();
        stats.elapsedSeconds = std::max(0.0, static_cast<double>(end - start) / 1'000'000'000.0);
    }
    return stats;
}

VideoPipeline::VideoPipeline(VideoPipelineConfig config)
    : impl_(std::make_unique<Impl>(std::move(config)))
{
}

VideoPipeline::~VideoPipeline()
{
    impl_->stop();
}

bool VideoPipeline::start(QString* error)
{
    return impl_->start(error);
}

bool VideoPipeline::submitFrame(const CaptureFramePtr& frame)
{
    if (!impl_->started.load(std::memory_order_acquire)) {
        return false;
    }
    impl_->rawFramesSubmitted.fetch_add(1, std::memory_order_relaxed);
    return impl_->rawQueue.pushDropOldest(frame);
}

void VideoPipeline::stop()
{
    impl_->stop();
}

bool VideoPipeline::isRunning() const
{
    return impl_->running.load(std::memory_order_acquire);
}

bool VideoPipeline::hasFailed() const
{
    return impl_->failed.load(std::memory_order_acquire);
}

QString VideoPipeline::lastError() const
{
    return impl_->lastError();
}

VideoPipelineStats VideoPipeline::stats() const
{
    return impl_->snapshot();
}

} // namespace labbeam
