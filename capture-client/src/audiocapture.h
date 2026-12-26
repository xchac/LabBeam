#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <functional>
#include <memory>

namespace labbeam {

// 基于 QtMultimedia QAudioSource 的麦克风采集封装。
//
// 阶段 1C 使用回调 API：Qt 在其音频线程中以交错（interleaved）的 48 kHz /
// 立体声 / 有符号 16 位 PCM 格式调用回调。回调必须快速且线程安全；媒体管线
// 会把数据块复制到有界 PCM 队列，并在自己的工作线程中完成 AAC 编码。
//
// 创建、start() 和 stop() 必须在同一个 Qt 线程（GUI / 主线程）中调用。
// 回调本身运行在 Qt 的音频线程上。
class AudioCapture {
public:
    using ChunkCallback = std::function<void(const QByteArray& pcm)>;

    static constexpr int kSampleRate = 48000;
    static constexpr int kChannels = 2;

    AudioCapture();
    ~AudioCapture();

    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    // 以 48 kHz / 立体声 / Int16 打开默认输入设备并启动回调。
    // 若设备或格式不可用则返回 false 并给出可读的原因；
    // 调用方可以继续只采集视频。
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
