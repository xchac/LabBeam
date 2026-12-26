#include "mediapipeline.h"

#include "audiocapture.h"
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
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace labbeam {
namespace {

using Clock = std::chrono::steady_clock;
using PacketPtr = std::shared_ptr<AVPacket>;

constexpr AVRational kVideoTimeBase{1, 1000};
constexpr AVRational kAudioTimeBase{1, AudioCapture::kSampleRate};
constexpr int kOutputFpsMin = 1;
constexpr int kOutputFpsMax = 120;
constexpr std::chrono::milliseconds kAudioQueueWait{20};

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
        avformat_network_init();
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

bool isRtmpOutputUrl(const QString& url)
{
    const QString trimmed = url.trimmed();
    return trimmed.startsWith(QStringLiteral("rtmp://"), Qt::CaseInsensitive)
           || trimmed.startsWith(QStringLiteral("rtmps://"), Qt::CaseInsensitive);
}

struct MediaPipeline::Impl {
    explicit Impl(MediaPipelineConfig cfg)
        : config(std::move(cfg))
        , rawQueue(config.rawQueueCapacity)
        , pcmQueue(config.pcmQueueCapacity)
        , videoPacketQueue(config.packetQueueCapacity)
        , audioPacketQueue(config.audioPacketQueueCapacity)
    {
    }

    MediaPipelineConfig config;

    // Inputs: capture frames (video) and PCM chunks (audio).
    BoundedQueue<CaptureFramePtr> rawQueue;
    BoundedQueue<QByteArray> pcmQueue;

    // Outputs of the encoders, consumed by the mux thread.
    BoundedQueue<PacketPtr> videoPacketQueue;
    BoundedQueue<PacketPtr> audioPacketQueue;

    std::unique_ptr<AudioCapture> audioCapture;

    std::thread encoderThread;
    std::thread audioThread;
    std::thread muxThread;

    std::atomic<bool> started{false};
    std::atomic<bool> running{false};
    std::atomic<bool> failed{false};

    // Video counters.
    std::atomic<std::uint64_t> rawFramesSubmitted{0};
    std::atomic<std::uint64_t> framesEncoded{0};
    std::atomic<std::uint64_t> videoPacketsEnqueued{0};
    std::atomic<std::uint64_t> videoPacketsWritten{0};
    std::atomic<std::uint64_t> videoBytesWritten{0};
    std::atomic<std::uint64_t> timelineClamps{0};

    // Audio counters.
    std::atomic<std::uint64_t> audioChunksCaptured{0};
    std::atomic<std::uint64_t> audioFramesEncoded{0};
    std::atomic<std::uint64_t> audioPacketsEnqueued{0};
    std::atomic<std::uint64_t> audioPacketsWritten{0};
    std::atomic<std::uint64_t> audioBytesWritten{0};
    std::atomic<float> audioLevel{0.0f};

    std::atomic<std::int64_t> startedAtNs{0};
    std::atomic<std::int64_t> endedAtNs{0};

    mutable std::mutex errorMutex;
    QString error;
    QString audioError;

    // Opened synchronously in start(); then owned by exactly one worker thread.
    AVCodecContext* encoderCtx = nullptr;
    AVCodecContext* audioEncoderCtx = nullptr;
    AVFormatContext* formatCtx = nullptr;

    // Set before worker threads start; read-only afterwards.
    bool audioActive = false;
    Clock::time_point epoch{};
    std::uint64_t audioBaseSamples = 0;

    bool start(QString* errorOut);
    bool openAudioEncoder(QString* errorMessage);
    void encoderMain();
    void audioMain();
    void muxMain();
    void stop();
    void freeVideoEncoderContext();
    void freeAudioEncoderContext();
    void freeMuxContext(bool writeTrailer);
    void setError(const QString& message);
    QString lastError() const;
    MediaPipelineStats snapshot() const;
};

void MediaPipeline::Impl::setError(const QString& message)
{
    std::lock_guard<std::mutex> lock(errorMutex);
    if (error.isEmpty()) {
        error = message;
    }
    failed.store(true, std::memory_order_release);
}

QString MediaPipeline::Impl::lastError() const
{
    std::lock_guard<std::mutex> lock(errorMutex);
    return error;
}

void MediaPipeline::Impl::freeVideoEncoderContext()
{
    if (encoderCtx) {
        avcodec_free_context(&encoderCtx);
    }
}

void MediaPipeline::Impl::freeAudioEncoderContext()
{
    if (audioEncoderCtx) {
        avcodec_free_context(&audioEncoderCtx);
    }
}

void MediaPipeline::Impl::freeMuxContext(bool writeTrailer)
{
    if (formatCtx) {
        if (formatCtx->pb && writeTrailer) {
            av_write_trailer(formatCtx);
        }
        if (formatCtx->pb) {
            avio_closep(&formatCtx->pb);
        }
        avformat_free_context(formatCtx);
        formatCtx = nullptr;
    }
}

bool MediaPipeline::Impl::openAudioEncoder(QString* errorMessage)
{
    auto fail = [&](const QString& message) {
        if (errorMessage) {
            *errorMessage = message;
        }
        freeAudioEncoderContext();
        return false;
    };

    const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_AAC);
    if (!codec) {
        return fail(QStringLiteral("FFmpeg native AAC encoder was not found in this build"));
    }
    audioEncoderCtx = avcodec_alloc_context3(codec);
    if (!audioEncoderCtx) {
        return fail(QStringLiteral("avcodec_alloc_context3(AAC) failed"));
    }
    audioEncoderCtx->codec_type = AVMEDIA_TYPE_AUDIO;
    audioEncoderCtx->codec_id = AV_CODEC_ID_AAC;
    audioEncoderCtx->sample_rate = AudioCapture::kSampleRate;
    audioEncoderCtx->sample_fmt = AV_SAMPLE_FMT_FLTP;
    audioEncoderCtx->bit_rate = static_cast<std::int64_t>(config.audioBitrateKbps) * 1000;
    audioEncoderCtx->time_base = kAudioTimeBase;
    av_channel_layout_default(&audioEncoderCtx->ch_layout, AudioCapture::kChannels);
    audioEncoderCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    const int ret = avcodec_open2(audioEncoderCtx, codec, nullptr);
    if (ret < 0) {
        return fail(QStringLiteral("avcodec_open2(AAC) failed: %1").arg(ffError(ret)));
    }
    return true;
}

bool MediaPipeline::Impl::start(QString* errorOut)
{
    auto fail = [&](const QString& message, bool removeOutputFile = false) {
        setError(message);
        if (audioCapture) {
            audioCapture->stop();
        }
        rawQueue.close();
        pcmQueue.close();
        videoPacketQueue.close();
        audioPacketQueue.close();
        freeVideoEncoderContext();
        freeAudioEncoderContext();
        freeMuxContext(false);
        audioActive = false;
        running.store(false, std::memory_order_release);
        if (removeOutputFile) {
            QFile::remove(config.outputUrl);
        }
        if (errorOut) {
            *errorOut = message;
        }
        return false;
    };

    if (started.exchange(true)) {
        if (errorOut) {
            *errorOut = QStringLiteral("MediaPipeline can only be started once");
        }
        return false;
    }

    if (config.outputUrl.trimmed().isEmpty()) {
        return fail(QStringLiteral("Output URL is empty"));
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
    if (config.audioBitrateKbps <= 0) {
        return fail(QStringLiteral("Invalid audio bitrate: %1 kbps").arg(config.audioBitrateKbps));
    }

    // Local FLV files need their parent directory; RTMP(S) URLs are opened over
    // the network by libavformat (avformat_network_init in the log bridge).
    const bool isRtmp = isRtmpOutputUrl(config.outputUrl);
    if (!isRtmp) {
        const QFileInfo outputInfo(config.outputUrl);
        const QString outputDir = outputInfo.absolutePath();
        if (!QDir().mkpath(outputDir)) {
            return fail(QStringLiteral("Cannot create output directory: %1").arg(outputDir));
        }
    } else if (config.outputUrl.trimmed().compare(QStringLiteral("rtmp://"), Qt::CaseInsensitive) == 0
               || config.outputUrl.trimmed().compare(QStringLiteral("rtmps://"), Qt::CaseInsensitive) == 0) {
        return fail(QStringLiteral("RTMP output URL has no host/path: %1").arg(config.outputUrl));
    }

    {
        std::lock_guard<std::mutex> lock(errorMutex);
        error.clear();
    }
    audioError.clear();
    failed.store(false, std::memory_order_release);
    rawFramesSubmitted.store(0);
    framesEncoded.store(0);
    videoPacketsEnqueued.store(0);
    videoPacketsWritten.store(0);
    videoBytesWritten.store(0);
    timelineClamps.store(0);
    audioChunksCaptured.store(0);
    audioFramesEncoded.store(0);
    audioPacketsEnqueued.store(0);
    audioPacketsWritten.store(0);
    audioBytesWritten.store(0);
    audioLevel.store(0.0f);
    startedAtNs.store(nowNs());
    endedAtNs.store(0);

    installFfmpegLogBridge();

    // ------------------------------------------------------------------ video encoder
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

    // ------------------------------------------------------------------ audio capture + AAC
    audioActive = false;
    if (config.audioEnabled) {
        audioCapture = std::make_unique<AudioCapture>();
        QString audioCaptureError;
        auto audioCallback = [this](const QByteArray& pcm) {
            audioChunksCaptured.fetch_add(1, std::memory_order_relaxed);
            pcmQueue.pushDropOldest(pcm);
        };
        if (!audioCapture->start(std::move(audioCallback), &audioCaptureError)) {
            audioError = audioCaptureError;
            qWarning().noquote() << "Audio capture unavailable; continuing video-only:" << audioCaptureError;
        } else {
            // QAudioSource::start() can block for hundreds of milliseconds while
            // opening the device. Establish the shared A/V epoch only after the
            // microphone is actually capturing, otherwise audio would be stamped
            // earlier than the first video frame by the device-open latency.
            epoch = Clock::now();
            if (!openAudioEncoder(&audioCaptureError)) {
                audioError = audioCaptureError;
                qWarning().noquote() << "AAC encoder unavailable; continuing video-only:" << audioCaptureError;
                audioCapture->stop();
            } else {
                audioActive = true;
                audioBaseSamples = 0;
                qInfo().noquote() << QStringLiteral("Audio pipeline active: device='%1' 48000 Hz stereo Int16 -> AAC %2 kbps, shared A/V epoch set after capture start")
                                         .arg(audioCapture->deviceName())
                                         .arg(config.audioBitrateKbps);
            }
        }
    }

    // ------------------------------------------------------------------ FLV output
    const QByteArray outputPathUtf8 = config.outputUrl.toUtf8();
    ret = avformat_alloc_output_context2(&formatCtx, nullptr, "flv", outputPathUtf8.constData());
    if (ret < 0 || !formatCtx) {
        return fail(QStringLiteral("avformat_alloc_output_context2(flv) failed: %1").arg(ffError(ret)));
    }

    AVStream* videoStream = avformat_new_stream(formatCtx, nullptr);
    if (!videoStream) {
        return fail(QStringLiteral("avformat_new_stream(video) failed"));
    }
    videoStream->time_base = kVideoTimeBase;
    ret = avcodec_parameters_from_context(videoStream->codecpar, encoderCtx);
    if (ret < 0) {
        return fail(QStringLiteral("avcodec_parameters_from_context(video) failed: %1").arg(ffError(ret)));
    }

    if (audioActive) {
        AVStream* audioStream = avformat_new_stream(formatCtx, nullptr);
        if (!audioStream) {
            return fail(QStringLiteral("avformat_new_stream(audio) failed"));
        }
        audioStream->time_base = kAudioTimeBase;
        ret = avcodec_parameters_from_context(audioStream->codecpar, audioEncoderCtx);
        if (ret < 0) {
            return fail(QStringLiteral("avcodec_parameters_from_context(audio) failed: %1").arg(ffError(ret)));
        }
    }

    if (!(formatCtx->oformat->flags & AVFMT_NOFILE)) {
        ret = avio_open(&formatCtx->pb, outputPathUtf8.constData(), AVIO_FLAG_WRITE);
        if (ret < 0) {
            if (isRtmp) {
                return fail(QStringLiteral("RTMP connect/publish failed for %1: %2 (check that MediaMTX is running and listening on the RTMP port)")
                                .arg(config.outputUrl, ffError(ret)));
            }
            return fail(QStringLiteral("Cannot open output %1: %2").arg(config.outputUrl, ffError(ret)));
        }
    }

    ret = avformat_write_header(formatCtx, nullptr);
    if (ret < 0) {
        const QString message = QStringLiteral("avformat_write_header(flv) failed: %1").arg(ffError(ret));
        freeMuxContext(false);
        return fail(message, !isRtmp);
    }

    running.store(true, std::memory_order_release);

    try {
        if (audioActive) {
            audioThread = std::thread(&Impl::audioMain, this);
        }
        encoderThread = std::thread(&Impl::encoderMain, this);
        muxThread = std::thread(&Impl::muxMain, this);
    } catch (const std::exception& exception) {
        rawQueue.close();
        pcmQueue.close();
        if (audioCapture) {
            audioCapture->stop();
        }
        if (audioThread.joinable()) {
            audioThread.join();
        }
        if (encoderThread.joinable()) {
            encoderThread.join();
        }
        if (muxThread.joinable()) {
            muxThread.join();
        }
        // Whichever workers never started still have their context(s) owned here.
        freeVideoEncoderContext();
        freeAudioEncoderContext();
        freeMuxContext(false);
        videoPacketQueue.close();
        audioPacketQueue.close();
        audioActive = false;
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

void MediaPipeline::Impl::encoderMain()
{
    AVCodecContext* ctx = encoderCtx;
    encoderCtx = nullptr; // ownership moved to this thread

    const bool useSharedEpoch = audioActive;
    const Clock::time_point sharedEpoch = epoch;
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
                videoPacketsEnqueued.fetch_add(1, std::memory_order_relaxed);
                videoPacketQueue.pushDropOldest(std::move(packet));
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

        frame->pts = useSharedEpoch ? timeline.timestampSince(sharedEpoch, captureFrame->capturedAt)
                                    : timeline.timestampMs(captureFrame->capturedAt);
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
    videoPacketQueue.close();
    avcodec_free_context(&ctx);
}

void MediaPipeline::Impl::audioMain()
{
    AVCodecContext* ctx = audioEncoderCtx;
    audioEncoderCtx = nullptr; // ownership moved to this thread

    AVFrame* frame = nullptr;
    const int frameSize = ctx->frame_size > 0 ? ctx->frame_size : 1024;
    int frameFilled = 0;
    std::int64_t nextPts = static_cast<std::int64_t>(audioBaseSamples);
    bool ok = true;

    auto drainPackets = [&]() -> bool {
        for (;;) {
            PacketPtr packet = makePacket();
            if (!packet) {
                setError(QStringLiteral("av_packet_alloc(audio) failed"));
                return false;
            }
            const int ret = avcodec_receive_packet(ctx, packet.get());
            if (ret == 0) {
                packet->stream_index = 1;
                audioPacketsEnqueued.fetch_add(1, std::memory_order_relaxed);
                // Audio has a slightly gentler policy: wait briefly for room so
                // a transient mux stall does not immediately create an audible
                // gap; if still full, drop the oldest AAC packet.
                audioPacketQueue.pushWaitThenDropOldest(std::move(packet), kAudioQueueWait);
            } else if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
                return true;
            } else {
                setError(QStringLiteral("avcodec_receive_packet(AAC) failed: %1").arg(ffError(ret)));
                return false;
            }
        }
    };

    auto sendFrame = [&](AVFrame* audioFrame) -> bool {
        const int ret = avcodec_send_frame(ctx, audioFrame);
        if (ret < 0) {
            setError(QStringLiteral("avcodec_send_frame(AAC) failed: %1").arg(ffError(ret)));
            return false;
        }
        audioFramesEncoded.fetch_add(1, std::memory_order_relaxed);
        return drainPackets();
    };

    frame = av_frame_alloc();
    if (!frame) {
        setError(QStringLiteral("av_frame_alloc(audio) failed"));
        ok = false;
    } else {
        frame->format = AV_SAMPLE_FMT_FLTP;
        frame->sample_rate = AudioCapture::kSampleRate;
        frame->nb_samples = frameSize;
        av_channel_layout_default(&frame->ch_layout, AudioCapture::kChannels);
        const int allocRet = av_frame_get_buffer(frame, 0);
        if (allocRet < 0) {
            setError(QStringLiteral("av_frame_get_buffer(audio) failed: %1").arg(ffError(allocRet)));
            ok = false;
        }
    }

    QByteArray chunk;
    while (pcmQueue.pop(chunk)) {
        if (!ok) {
            continue; // keep draining until the capture callback stops
        }
        // AudioCapture guarantees interleaved stereo Int16: 4 bytes per frame.
        const int frames = static_cast<int>(chunk.size() / 4);
        if (frames <= 0) {
            continue;
        }
        const auto* pcm = reinterpret_cast<const int16_t*>(chunk.constData());
        float peak = 0.0f;
        for (int i = 0; i < frames * AudioCapture::kChannels; ++i) {
            peak = std::max(peak, std::abs(static_cast<float>(pcm[i])) / 32768.0f);
        }
        audioLevel.store(peak, std::memory_order_relaxed);

        int offset = 0;
        while (offset < frames && ok) {
            const int take = std::min(frames - offset, frameSize - frameFilled);
            if (av_frame_make_writable(frame) < 0) {
                setError(QStringLiteral("av_frame_make_writable(audio) failed"));
                ok = false;
                break;
            }
            auto* left = reinterpret_cast<float*>(frame->data[0]) + frameFilled;
            auto* right = reinterpret_cast<float*>(frame->data[1]) + frameFilled;
            for (int i = 0; i < take; ++i) {
                left[i] = static_cast<float>(pcm[(offset + i) * 2]) / 32768.0f;
                right[i] = static_cast<float>(pcm[(offset + i) * 2 + 1]) / 32768.0f;
            }
            frameFilled += take;
            offset += take;
            if (frameFilled == frameSize) {
                frame->pts = nextPts;
                nextPts += frameSize;
                if (!sendFrame(frame)) {
                    ok = false;
                    break;
                }
                frameFilled = 0;
            }
        }
    }

    if (ok) {
        // Pad the last partial AAC frame with silence.
        if (frameFilled > 0) {
            if (av_frame_make_writable(frame) < 0) {
                setError(QStringLiteral("av_frame_make_writable(audio tail) failed"));
            } else {
                for (int channel = 0; channel < AudioCapture::kChannels; ++channel) {
                    auto* data = reinterpret_cast<float*>(frame->data[channel]);
                    for (int i = frameFilled; i < frameSize; ++i) {
                        data[i] = 0.0f;
                    }
                }
                frame->pts = nextPts;
                nextPts += frameSize;
                sendFrame(frame);
            }
        }
        if (!failed.load(std::memory_order_acquire)) {
            const int flushRet = avcodec_send_frame(ctx, nullptr);
            if (flushRet < 0 && flushRet != AVERROR_EOF) {
                setError(QStringLiteral("avcodec_send_frame(AAC flush) failed: %1").arg(ffError(flushRet)));
            } else {
                drainPackets();
            }
        }
    }

    if (frame) {
        av_frame_free(&frame);
    }
    // Always close the queue so the muxer can finish.
    audioPacketQueue.close();
    avcodec_free_context(&ctx);
}

void MediaPipeline::Impl::muxMain()
{
    AVFormatContext* context = formatCtx;
    formatCtx = nullptr; // ownership moved to this thread

    const bool hasAudio = audioActive;
    AVStream* videoStream = context->streams[0];
    AVStream* audioStream = hasAudio ? context->streams[1] : nullptr;

    auto dtsOf = [](const PacketPtr& packet) -> std::int64_t {
        return packet->dts != AV_NOPTS_VALUE ? packet->dts : packet->pts;
    };

    auto writePacket = [&](const PacketPtr& packet, AVStream* stream, AVRational encoderTimeBase) -> bool {
        AVPacket* rawPacket = packet.get();
        rawPacket->stream_index = stream->index;
        av_packet_rescale_ts(rawPacket, encoderTimeBase, stream->time_base);
        const int payloadSize = rawPacket->size;
        const int ret = av_interleaved_write_frame(context, rawPacket);
        if (ret < 0) {
            setError(QStringLiteral("av_interleaved_write_frame failed: %1").arg(ffError(ret)));
            return false;
        }
        if (stream->index == 0) {
            videoPacketsWritten.fetch_add(1, std::memory_order_relaxed);
            videoBytesWritten.fetch_add(static_cast<std::uint64_t>(payloadSize), std::memory_order_relaxed);
        } else {
            audioPacketsWritten.fetch_add(1, std::memory_order_relaxed);
            audioBytesWritten.fetch_add(static_cast<std::uint64_t>(payloadSize), std::memory_order_relaxed);
        }
        return true;
    };

    for (;;) {
        PacketPtr videoPacket;
        PacketPtr audioPacket;
        const bool hasVideo = videoPacketQueue.peek(videoPacket);
        const bool hasAudioPacket = hasAudio && audioPacketQueue.peek(audioPacket);

        if (!hasVideo && !hasAudioPacket) {
            const bool videoDone = videoPacketQueue.isClosed();
            const bool audioDone = !hasAudio || audioPacketQueue.isClosed();
            if (videoDone && audioDone) {
                break;
            }
            // No packet ready yet on either stream. 1 ms is far below audio
            // packet duration (21 ms) and video frame duration (33 ms).
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        bool takeVideo = hasVideo;
        if (hasVideo && hasAudioPacket) {
            takeVideo = av_compare_ts(dtsOf(videoPacket), kVideoTimeBase, dtsOf(audioPacket), kAudioTimeBase) <= 0;
        }

        if (takeVideo) {
            videoPacketQueue.pop(videoPacket);
            if (!writePacket(videoPacket, videoStream, kVideoTimeBase)) {
                break;
            }
        } else {
            audioPacketQueue.pop(audioPacket);
            if (!writePacket(audioPacket, audioStream, kAudioTimeBase)) {
                break;
            }
        }
    }

    const QString errorBeforeTrailer = lastError();
    const int trailerRet = context->pb ? av_write_trailer(context) : 0;
    if (trailerRet < 0 && errorBeforeTrailer.isEmpty()) {
        setError(QStringLiteral("av_write_trailer failed: %1").arg(ffError(trailerRet)));
    }
    if (context->pb) {
        avio_closep(&context->pb);
    }
    avformat_free_context(context);

    running.store(false, std::memory_order_release);
    endedAtNs.store(nowNs(), std::memory_order_relaxed);
}

void MediaPipeline::Impl::stop()
{
    if (!started.load(std::memory_order_acquire)) {
        return;
    }
    rawQueue.close();
    if (audioCapture) {
        audioCapture->stop();
    }
    pcmQueue.close();

    if (audioThread.joinable()) {
        if (audioThread.get_id() != std::this_thread::get_id()) {
            audioThread.join();
        }
    }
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

MediaPipelineStats MediaPipeline::Impl::snapshot() const
{
    MediaPipelineStats stats;
    stats.rawFramesSubmitted = rawFramesSubmitted.load(std::memory_order_relaxed);
    stats.rawFramesDropped = rawQueue.dropped();
    stats.framesEncoded = framesEncoded.load(std::memory_order_relaxed);

    stats.audioRequested = config.audioEnabled;
    stats.audioActive = audioActive;
    if (audioCapture) {
        stats.audioDevice = audioCapture->deviceName();
    }
    stats.audioError = audioError;
    stats.audioChunks = audioChunksCaptured.load(std::memory_order_relaxed);
    stats.audioPcmDropped = pcmQueue.dropped();
    stats.audioFramesEncoded = audioFramesEncoded.load(std::memory_order_relaxed);
    stats.audioLevel = static_cast<double>(audioLevel.load(std::memory_order_relaxed));

    stats.videoPacketsDropped = videoPacketQueue.dropped();
    stats.audioPacketsDropped = audioPacketQueue.dropped();
    stats.videoPacketsWritten = videoPacketsWritten.load(std::memory_order_relaxed);
    stats.audioPacketsWritten = audioPacketsWritten.load(std::memory_order_relaxed);
    stats.packetsEnqueued = videoPacketsEnqueued.load(std::memory_order_relaxed)
                            + audioPacketsEnqueued.load(std::memory_order_relaxed);
    stats.packetsDropped = stats.videoPacketsDropped + stats.audioPacketsDropped;
    stats.packetsWritten = stats.videoPacketsWritten + stats.audioPacketsWritten;
    stats.bytesWritten = videoBytesWritten.load(std::memory_order_relaxed)
                         + audioBytesWritten.load(std::memory_order_relaxed);
    stats.audioBytesWritten = audioBytesWritten.load(std::memory_order_relaxed);
    stats.timelineClamps = timelineClamps.load(std::memory_order_relaxed);

    stats.running = running.load(std::memory_order_acquire);
    stats.failed = failed.load(std::memory_order_acquire);
    stats.live = isRtmpOutputUrl(config.outputUrl);
    stats.outputUrl = config.outputUrl;

    const std::int64_t start = startedAtNs.load(std::memory_order_relaxed);
    if (start > 0) {
        const std::int64_t ended = endedAtNs.load(std::memory_order_relaxed);
        const std::int64_t end = ended > 0 ? ended : nowNs();
        stats.elapsedSeconds = std::max(0.0, static_cast<double>(end - start) / 1'000'000'000.0);
    }
    return stats;
}

MediaPipeline::MediaPipeline(MediaPipelineConfig config)
    : impl_(std::make_unique<Impl>(std::move(config)))
{
}

MediaPipeline::~MediaPipeline()
{
    impl_->stop();
}

bool MediaPipeline::start(QString* error)
{
    return impl_->start(error);
}

bool MediaPipeline::submitFrame(const CaptureFramePtr& frame)
{
    if (!impl_->started.load(std::memory_order_acquire)) {
        return false;
    }
    impl_->rawFramesSubmitted.fetch_add(1, std::memory_order_relaxed);
    return impl_->rawQueue.pushDropOldest(frame);
}

void MediaPipeline::stop()
{
    impl_->stop();
}

bool MediaPipeline::isRunning() const
{
    return impl_->running.load(std::memory_order_acquire);
}

bool MediaPipeline::hasFailed() const
{
    return impl_->failed.load(std::memory_order_acquire);
}

QString MediaPipeline::lastError() const
{
    return impl_->lastError();
}

MediaPipelineStats MediaPipeline::stats() const
{
    return impl_->snapshot();
}

} // namespace labbeam
