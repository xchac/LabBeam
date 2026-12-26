#include "screencapturer.h"

#include <QDebug>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace labbeam {
namespace {

using Clock = std::chrono::steady_clock;

std::int64_t nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
}

QString win32Error(const QString& what, DWORD code)
{
    return QStringLiteral("%1 (Win32 error %2)").arg(what).arg(static_cast<qulonglong>(code));
}

// 持有一个采集区域的 GDI 资源。
//
// 这里使用 CreateDIBSection + BitBlt 而非 GetDIBits：目标 DIB 内存由 GDI
// 直接写入，因此每帧只需一次 BitBlt 加一次拷贝到 QImage。整个采集循环期间，
// 位图始终保持选入内存 DC。
class GdiScreenGrabber {
public:
    explicit GdiScreenGrabber(const QRect& region)
        : region_(region)
    {
    }

    ~GdiScreenGrabber()
    {
        release();
    }

    GdiScreenGrabber(const GdiScreenGrabber&) = delete;
    GdiScreenGrabber& operator=(const GdiScreenGrabber&) = delete;

    bool initialize(QString* error)
    {
        if (region_.width() <= 0 || region_.height() <= 0) {
            *error = QStringLiteral("Capture region is empty");
            return false;
        }

        screenDc_ = GetDC(nullptr);
        if (!screenDc_) {
            *error = win32Error(QStringLiteral("GetDC failed"), GetLastError());
            return false;
        }

        BITMAPINFO bitmapInfo{};
        bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bitmapInfo.bmiHeader.biWidth = region_.width();
        bitmapInfo.bmiHeader.biHeight = -region_.height(); // 自顶向下的 DIB
        bitmapInfo.bmiHeader.biPlanes = 1;
        bitmapInfo.bmiHeader.biBitCount = 32;
        bitmapInfo.bmiHeader.biCompression = BI_RGB;

        bitmap_ = CreateDIBSection(screenDc_, &bitmapInfo, DIB_RGB_COLORS, &dibBits_, nullptr, 0);
        if (!bitmap_ || !dibBits_) {
            *error = win32Error(QStringLiteral("CreateDIBSection failed"), GetLastError());
            release();
            return false;
        }

        memoryDc_ = CreateCompatibleDC(screenDc_);
        if (!memoryDc_) {
            *error = win32Error(QStringLiteral("CreateCompatibleDC failed"), GetLastError());
            release();
            return false;
        }

        oldBitmap_ = SelectObject(memoryDc_, bitmap_);
        if (!oldBitmap_ || oldBitmap_ == HGDI_ERROR) {
            oldBitmap_ = nullptr;
            *error = win32Error(QStringLiteral("SelectObject failed"), GetLastError());
            release();
            return false;
        }

        return true;
    }

    // 抓取一帧到 image。GDI 失败时返回 false 并写入 error
    // （例如桌面已锁定或会话已断开）。
    bool grab(QImage& image, QString* error)
    {
        SetLastError(0);
        BOOL bitBltOk = BitBlt(memoryDc_, 0, 0, region_.width(), region_.height(), screenDc_,
                               region_.x(), region_.y(), SRCCOPY | CAPTUREBLT);
        if (!bitBltOk) {
            // 并非所有远程/显示驱动都支持 CAPTUREBLT；大多数情况下
            // 普通的 SRCCOPY 仍能采集正常桌面。
            SetLastError(0);
            bitBltOk = BitBlt(memoryDc_, 0, 0, region_.width(), region_.height(), screenDc_,
                              region_.x(), region_.y(), SRCCOPY);
        }
        if (!bitBltOk) {
            *error = win32Error(QStringLiteral("BitBlt failed"), GetLastError());
            return false;
        }

        image = QImage(region_.width(), region_.height(), QImage::Format_RGB32);
        if (image.isNull()) {
            *error = QStringLiteral("Failed to allocate a %1x%2 preview image")
                         .arg(region_.width())
                         .arg(region_.height());
            return false;
        }

        // DIB 为 B,G,R,X 排列且 alpha 无保证；QImage::Format_RGB32 要求
        // 不透明像素（0xffRRGGBB），因此在拷贝行时把 alpha 字节置位。
        const int sourceStride = region_.width() * 4;
        const auto* source = static_cast<const uchar*>(dibBits_);
        for (int y = 0; y < region_.height(); ++y) {
            uchar* destination = image.scanLine(y);
            std::memcpy(destination, source + static_cast<std::size_t>(y) * sourceStride,
                        static_cast<std::size_t>(sourceStride));
            auto* pixels = reinterpret_cast<QRgb*>(destination);
            for (int x = 0; x < region_.width(); ++x) {
                pixels[x] |= 0xFF000000u;
            }
        }
        return true;
    }

private:
    void release()
    {
        if (memoryDc_ && oldBitmap_) {
            SelectObject(memoryDc_, oldBitmap_);
            oldBitmap_ = nullptr;
        }
        if (bitmap_) {
            DeleteObject(bitmap_);
            bitmap_ = nullptr;
        }
        if (memoryDc_) {
            DeleteDC(memoryDc_);
            memoryDc_ = nullptr;
        }
        if (screenDc_) {
            ReleaseDC(nullptr, screenDc_);
            screenDc_ = nullptr;
        }
        dibBits_ = nullptr;
    }

    QRect region_;
    HDC screenDc_ = nullptr;
    HDC memoryDc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ oldBitmap_ = nullptr;
    void* dibBits_ = nullptr;
};

} // namespace

QRect primaryScreenPhysicalRect()
{
    const int width = GetSystemMetrics(SM_CXSCREEN);
    const int height = GetSystemMetrics(SM_CYSCREEN);
    if (width <= 0 || height <= 0) {
        return {};
    }
    return QRect(0, 0, width, height);
}

ScreenCapturer::ScreenCapturer() = default;

ScreenCapturer::~ScreenCapturer()
{
    stop();
}

bool ScreenCapturer::start(const CaptureConfig& config, FrameCallback onFrame)
{
    if (running_.load(std::memory_order_acquire)) {
        return false;
    }
    if (worker_.joinable()) {
        stop(); // 收尾上一次自行结束的运行（例如致命的 GDI 错误）
    }

    if (config.region.width() <= 0 || config.region.height() <= 0 || config.region.x() < 0
        || config.region.y() < 0) {
        setError(QStringLiteral("Invalid capture region: %1,%2 %3x%4")
                     .arg(config.region.x())
                     .arg(config.region.y())
                     .arg(config.region.width())
                     .arg(config.region.height()));
        return false;
    }
    if (config.targetFps < 1 || config.targetFps > 120) {
        setError(QStringLiteral("Invalid target FPS: %1").arg(config.targetFps));
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(errorMutex_);
        error_.clear();
    }

    const CaptureConfig effectiveConfig{config.region, config.targetFps};
    stopRequested_.store(false, std::memory_order_release);
    attempts_.store(0, std::memory_order_relaxed);
    frames_.store(0, std::memory_order_relaxed);
    failures_.store(0, std::memory_order_relaxed);
    captureTimeNs_.store(0, std::memory_order_relaxed);
    width_.store(effectiveConfig.region.width(), std::memory_order_relaxed);
    height_.store(effectiveConfig.region.height(), std::memory_order_relaxed);
    targetFps_.store(effectiveConfig.targetFps, std::memory_order_relaxed);
    startedAtNs_.store(nowNs(), std::memory_order_relaxed);
    endedAtNs_.store(0, std::memory_order_relaxed);

    running_.store(true, std::memory_order_release);

    try {
        worker_ = std::thread(&ScreenCapturer::threadMain, this, effectiveConfig, std::move(onFrame));
    } catch (const std::exception& exception) {
        running_.store(false, std::memory_order_release);
        endedAtNs_.store(nowNs(), std::memory_order_relaxed);
        setError(QStringLiteral("Failed to start capture thread: %1").arg(QString::fromUtf8(exception.what())));
        return false;
    }
    return true;
}

void ScreenCapturer::stop()
{
    stopRequested_.store(true, std::memory_order_release);
    if (worker_.joinable()) {
        // stop() 只会从所属（GUI）线程调用。这里防范误自 join，
        // 以免缺陷导致进程死锁。
        if (worker_.get_id() == std::this_thread::get_id()) {
            return;
        }
        worker_.join();
    }
    running_.store(false, std::memory_order_release);
}

bool ScreenCapturer::isRunning() const
{
    return running_.load(std::memory_order_acquire);
}

CaptureStats ScreenCapturer::snapshot() const
{
    CaptureStats stats;
    stats.attempts = attempts_.load(std::memory_order_relaxed);
    stats.frames = frames_.load(std::memory_order_relaxed);
    stats.failures = failures_.load(std::memory_order_relaxed);
    stats.width = width_.load(std::memory_order_relaxed);
    stats.height = height_.load(std::memory_order_relaxed);
    stats.targetFps = targetFps_.load(std::memory_order_relaxed);

    const std::int64_t start = startedAtNs_.load(std::memory_order_relaxed);
    if (start <= 0) {
        return stats;
    }
    const std::int64_t ended = endedAtNs_.load(std::memory_order_relaxed);
    const std::int64_t end = running_.load(std::memory_order_acquire)
                                 ? nowNs()
                                 : (ended > 0 ? ended : nowNs());
    stats.elapsedSeconds = std::max(0.0, static_cast<double>(end - start) / 1'000'000'000.0);
    if (stats.elapsedSeconds > 1e-9) {
        stats.averageFps = static_cast<double>(stats.frames) / stats.elapsedSeconds;
    }
    if (stats.frames > 0) {
        stats.averageCaptureMs = static_cast<double>(captureTimeNs_.load(std::memory_order_relaxed))
                                 / static_cast<double>(stats.frames) / 1'000'000.0;
    }
    return stats;
}

QString ScreenCapturer::lastError() const
{
    std::lock_guard<std::mutex> lock(errorMutex_);
    return error_;
}

void ScreenCapturer::setError(const QString& error)
{
    std::lock_guard<std::mutex> lock(errorMutex_);
    error_ = error;
}

void ScreenCapturer::threadMain(CaptureConfig config, FrameCallback onFrame)
{
    GdiScreenGrabber grabber(config.region);
    QString error;
    if (!grabber.initialize(&error)) {
        setError(error);
        qCritical().noquote() << "Capture init failed:" << error;
        running_.store(false, std::memory_order_release);
        endedAtNs_.store(nowNs(), std::memory_order_relaxed);
        return;
    }

    const auto interval = std::chrono::duration_cast<Clock::duration>(
        std::chrono::microseconds(1'000'000 / config.targetFps));
    auto nextTick = Clock::now();
    int consecutiveFailures = 0;

    while (!stopRequested_.load(std::memory_order_acquire)) {
        attempts_.fetch_add(1, std::memory_order_relaxed);
        const auto frameStart = Clock::now();
        QImage image;
        QString grabError;
        const bool ok = grabber.grab(image, &grabError);
        const auto completedAt = Clock::now();

        if (ok) {
            consecutiveFailures = 0;
            const std::uint64_t sequence = frames_.fetch_add(1, std::memory_order_relaxed) + 1;
            captureTimeNs_.fetch_add(
                std::chrono::duration_cast<std::chrono::nanoseconds>(completedAt - frameStart).count(),
                std::memory_order_relaxed);

            auto frame = std::make_shared<CaptureFrame>();
            frame->image = std::move(image);
            // PTS 以采样时刻为准；抓屏耗时只计入采集耗时统计，
            // 不会拉长时间轴。
            frame->capturedAt = frameStart;
            frame->sequence = sequence;

            if (onFrame) {
                onFrame(frame);
            }
        } else {
            failures_.fetch_add(1, std::memory_order_relaxed);
            ++consecutiveFailures;
            setError(grabError);
            if (consecutiveFailures == 1 || consecutiveFailures % 30 == 0) {
                qWarning().noquote() << "Capture failed:" << grabError;
            }
            if (consecutiveFailures >= 30) {
                qCritical().noquote() << "Capture stopped after 30 consecutive failures:" << grabError;
                break;
            }
        }

        // 单调节拍控制，并严格执行“不补播错过的节拍”：如果某次抓屏超时，
        // 就从当前时刻重新开始下一节拍，而不是突发补发追赶帧。
        // 阶段 1B 的 PTS 来自 capturedAt，因此跳过的节拍会在时间轴上
        // 保留为真实间隙。
        nextTick += interval;
        const auto afterGrab = Clock::now();
        if (nextTick < afterGrab) {
            nextTick = afterGrab;
        }
        while (!stopRequested_.load(std::memory_order_acquire) && Clock::now() < nextTick) {
            const auto remaining = nextTick - Clock::now();
            const auto slice = std::min(remaining, std::chrono::duration_cast<Clock::duration>(std::chrono::milliseconds(5)));
            std::this_thread::sleep_for(slice);
        }
    }

    running_.store(false, std::memory_order_release);
    endedAtNs_.store(nowNs(), std::memory_order_relaxed);
}

} // namespace labbeam
