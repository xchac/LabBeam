#include "audiocapture.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSource>
#include <QDebug>
#include <QMediaDevices>
#include <QSpan>

#include <atomic>
#include <utility>

namespace labbeam {

struct AudioCapture::Impl {
    std::unique_ptr<QAudioSource> source;
    ChunkCallback callback;
    QString deviceName;
    QString error;
    std::atomic<bool> accepting{false};
    std::atomic<std::uint64_t> chunks{0};
    std::atomic<std::uint64_t> samples{0};

    ~Impl()
    {
        stop();
    }

    void stop()
    {
        accepting.store(false, std::memory_order_release);
        if (source) {
            source->stop();
            source.reset();
        }
        callback = nullptr;
    }
};

AudioCapture::AudioCapture()
    : impl_(std::make_unique<Impl>())
{
}

AudioCapture::~AudioCapture()
{
    impl_->stop();
}

bool AudioCapture::start(ChunkCallback callback, QString* error)
{
    impl_->stop();
    impl_->chunks.store(0);
    impl_->samples.store(0);
    impl_->error.clear();

    auto fail = [&](const QString& message) {
        impl_->error = message;
        if (error) {
            *error = message;
        }
        return false;
    };

    const QAudioDevice device = QMediaDevices::defaultAudioInput();
    if (device.isNull()) {
        return fail(QStringLiteral("No default microphone / audio input device is available"));
    }

    QAudioFormat format;
    format.setSampleRate(kSampleRate);
    format.setChannelCount(kChannels);
    format.setSampleFormat(QAudioFormat::Int16);
    if (!device.isFormatSupported(format)) {
        const QAudioFormat preferred = device.preferredFormat();
        return fail(QStringLiteral("Input device '%1' does not support 48 kHz / stereo / Int16 (preferred: %2 Hz, %3 ch, sampleFormat=%4)")
                        .arg(device.description())
                        .arg(preferred.sampleRate())
                        .arg(preferred.channelCount())
                        .arg(static_cast<int>(preferred.sampleFormat())));
    }

    auto source = std::make_unique<QAudioSource>(device, format);
    source->setBufferSize(static_cast<qsizetype>(format.bytesForDuration(100000))); // ~100 ms

    impl_->deviceName = device.description();
    impl_->callback = std::move(callback);
    impl_->accepting.store(true, std::memory_order_release);

    Impl* state = impl_.get();
    source->start([state](QSpan<const int16_t> buffer) {
        if (!state->accepting.load(std::memory_order_acquire) || !state->callback) {
            return;
        }
        state->chunks.fetch_add(1, std::memory_order_relaxed);
        state->samples.fetch_add(static_cast<std::uint64_t>(buffer.size()), std::memory_order_relaxed);
        // The callback span only lives for the duration of the call; copy it.
        const QByteArray pcm(reinterpret_cast<const char*>(buffer.data()),
                             static_cast<qsizetype>(buffer.size() * static_cast<qsizetype>(sizeof(int16_t))));
        state->callback(pcm);
    });

    if (source->error() != QAudio::NoError) {
        const QString message = QStringLiteral("QAudioSource failed to start: error=%1 (%2)")
                                    .arg(static_cast<int>(source->error()))
                                    .arg(device.description());
        source->stop();
        impl_->accepting.store(false, std::memory_order_release);
        impl_->callback = nullptr;
        return fail(message);
    }

    qInfo().noquote() << QStringLiteral("Audio capture started: device='%1' format=%2 Hz %3 ch Int16 buffer=%4 bytes state=%5")
                             .arg(device.description())
                             .arg(format.sampleRate())
                             .arg(format.channelCount())
                             .arg(source->bufferSize())
                             .arg(static_cast<int>(source->state()));
    impl_->source = std::move(source);
    return true;
}

void AudioCapture::stop()
{
    impl_->stop();
}

bool AudioCapture::isActive() const
{
    return impl_->accepting.load(std::memory_order_acquire) && impl_->source != nullptr;
}

QString AudioCapture::deviceName() const
{
    return impl_->deviceName;
}

QString AudioCapture::errorString() const
{
    return impl_->error;
}

int AudioCapture::sampleRate() const
{
    return kSampleRate;
}

int AudioCapture::channelCount() const
{
    return kChannels;
}

std::uint64_t AudioCapture::chunkCount() const
{
    return impl_->chunks.load(std::memory_order_relaxed);
}

std::uint64_t AudioCapture::sampleCount() const
{
    return impl_->samples.load(std::memory_order_relaxed);
}

} // namespace labbeam
