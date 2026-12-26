#pragma once

#include <QImage>
#include <QRect>
#include <QtGlobal>

#include <chrono>
#include <cstdint>
#include <memory>

namespace labbeam {

// 采集请求。region 使用主屏幕的物理像素坐标（原点为主屏幕左上角）。
// 阶段 1A 尚未实现缩放。
struct CaptureConfig {
    QRect region;
    int targetFps = 30;
};

// 采集循环计数器的快照。所有数值均来自运行中的采集线程的真实测量，
// 并非固定值或承诺的指标。
struct CaptureStats {
    std::uint64_t attempts = 0;
    std::uint64_t frames = 0;
    std::uint64_t failures = 0;
    double elapsedSeconds = 0.0;
    double averageFps = 0.0;
    double averageCaptureMs = 0.0;
    int width = 0;
    int height = 0;
    int targetFps = 0;
};

// 一帧原始桌面图像。image 为 QImage::Format_RGB32，自上而下存储。
// capturedAt 记录抓屏开始（即采样屏幕内容）的时刻。阶段 1B 会把它转换为
// 实时视频 PTS；采用采样时刻而非完成时刻，可以避免把抓屏耗时抖动
// 带入时间轴。
struct CaptureFrame {
    QImage image;
    std::chrono::steady_clock::time_point capturedAt;
    std::uint64_t sequence = 0;
};

using CaptureFramePtr = std::shared_ptr<const CaptureFrame>;

// 主屏幕的物理像素几何尺寸。若 Windows 桌面度量不可用
// （例如没有交互式桌面），返回空 QRect。
QRect primaryScreenPhysicalRect();

} // namespace labbeam
