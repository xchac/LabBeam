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

// Owns the GDI resources for one capture region.
//
// CreateDIBSection + BitBlt is used instead of GetDIBits: the destination DIB
// memory is written directly by GDI, so each frame is one BitBlt plus one copy
// into a QImage. The bitmap stays selected into the memory DC for the whole
// capture loop.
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
        bitmapInfo.bmiHeader.biHeight = -region_.height(); // top-down DIB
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

    // Grabs one frame into image. Returns false and fills error on GDI failure
    // (for example when the desktop is locked or the session is disconnected).
    bool grab(QImage& image, QString* error)
    {
        SetLastError(0);
        BOOL bitBltOk = BitBlt(memoryDc_, 0, 0, region_.width(), region_.height(), screenDc_,
                               region_.x(), region_.y(), SRCCOPY | CAPTUREBLT);
        if (!bitBltOk) {
            // CAPTUREBLT is not supported by every remote/display driver; a
            // plain SRCCOPY still captures the normal desktop in most cases.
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

        // DIB is B,G,R,X with no guaranteed alpha; QImage::Format_RGB32 expects
        // opaque pixels (0xffRRGGBB), so set the alpha byte while copying rows.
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
        stop(); // finish a previous run that ended on its own (for example a fatal GDI error)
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
        // stop() is only called from the owning (GUI) thread. Guard against an
        // accidental self-join so a bug cannot deadlock the process.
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
            // PTS follows the sampling instant; grab duration stays in the
            // capture-time statistic and does not stretch the timeline.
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

        // Monotonic pacing with a hard "don't replay missed ticks" rule:
        // if a grab overran, start the next cadence from now instead of
        // emitting a burst of catch-up frames. PTS in stage 1B comes from
        // capturedAt, so skipped ticks stay real gaps on the timeline.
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
