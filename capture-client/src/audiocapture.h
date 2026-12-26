#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <functional>
#include <memory>

namespace labbeam {

// Microphone capture wrapper around QtMultimedia's QAudioSource.
//
// Stage 1C uses the callback API: Qt invokes the callback on its audio thread
// with interleaved 48 kHz / stereo / signed 16-bit PCM. The callback must be
// fast and thread-safe; the media pipeline copies the chunk into a bounded PCM
// queue and does AAC encoding on its own worker thread.
//
// Creation, start() and stop() must happen on the same Qt thread (the GUI /
// main thread). The callback itself runs on Qt's audio thread.
class AudioCapture {
public:
    using ChunkCallback = std::function<void(const QByteArray& pcm)>;

    static constexpr int kSampleRate = 48000;
    static constexpr int kChannels = 2;

    AudioCapture();
    ~AudioCapture();

    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    // Opens the default input with 48 kHz / stereo / Int16 and starts callbacks.
    // Returns false with a human-readable reason if the device/format is not
    // available; the caller can continue video-only.
    bool start(ChunkCallback callback, QString* error = nullptr);
    void stop();

    bool isActive() const;
    QString deviceName() const;
    QString errorString() const;
    int sampleRate() const;
    int channelCount() const;
    std::uint64_t chunkCount() const;
    std::uint64_t sampleCount() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace labbeam
