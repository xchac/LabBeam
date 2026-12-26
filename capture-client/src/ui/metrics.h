#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QtGlobal>

class QSettings;

namespace labbeam::ui {

enum class MetricHue { Blue, Violet, Amber, Rose, Teal, Sky, Green, Slate };

// 指标没有数值历史时，图表区域的绘制方式。
enum class ChartKind {
    Line,   // 迷你曲线（大多数指标的默认方式）
    Aspect, // 装饰性 16:9 边框（采集分辨率）
    Ruler,  // 装饰性目标刻度轨（目标帧率）
    Empty,  // 后续占位（队列深度等，暂无真实数据）
};

struct MetricDescriptor {
    QString id;
    QString title;
    QString description;
    QString group; // 弹层分组："画面" / "输出" / "音频"
    MetricHue hue = MetricHue::Slate;
    ChartKind chart = ChartKind::Line;
    bool defaultSelected = false;
    bool selectable = true; // false => 在弹层中列出但禁用
    QString badge;          // 短标签，例如"后续"
};

const QVector<MetricDescriptor>& metricCatalog();
const MetricDescriptor* findMetric(const QString& id);
// 采集页固定的 4 张核心指标卡（目录顺序：实测帧率、输出码率、抓屏耗时、丢帧）。
QStringList coreCardIds();
// 性能页左列表的默认顺序：完整目录顺序（12 项，含占位的队列深度）。
QStringList defaultPerformanceOrder();
// 性能页排序归一化：丢弃未知 id、去重、保留用户顺序，并把缺失的目录项
// 按目录顺序补到末尾；结果为空时回退到默认顺序。
QStringList normalizePerformanceOrder(const QStringList& raw);
QStringList loadPerformanceOrder(QSettings& settings);
void savePerformanceOrder(QSettings& settings, const QStringList& ids);

// 一次 1 Hz 采样所需的全部输入。由 MainWindow 从 CaptureStats 和
// MediaPipelineStats 填充；1C 字段已接到当前后端。
struct MetricInputs {
    // 上下文 / 配置。
    int targetFps = 30;
    bool outputActive = false;
    bool outputIsRtmp = false;
    bool audioRequested = false; // 麦克风开关（空闲）或 pipeline.audioRequested（输出中）
    int videoBitrateKbps = 2500;
    int audioBitrateKbps = 128;
    int outputWidth = 1280;
    int outputHeight = 720;

    // 采集线程（CaptureStats）。
    bool captureRunning = false;
    double captureElapsed = 0.0;
    quint64 captureFrames = 0;
    quint64 captureAttempts = 0;
    quint64 captureFailures = 0;
    double averageFps = 0.0;
    double averageCaptureMs = 0.0;
    int width = 0;
    int height = 0;

    // 输出管线（MediaPipelineStats；仅在 outputActive 时有效）。
    double outputElapsed = 0.0;
    quint64 framesEncoded = 0;
    quint64 packetsWritten = 0;
    quint64 bytesWritten = 0;
    quint64 timelineClamps = 0;
    quint64 rawDropped = 0;
    quint64 packetsDropped = 0;
    quint64 audioPcmDropped = 0;
    quint64 audioPacketsDropped = 0;
    quint64 audioFramesEncoded = 0;
    quint64 audioPacketsWritten = 0;
    bool audioActive = false;
    double audioLevel = 0.0; // 最后一个 PCM 块的峰值，0..1
    QString audioError;
    QString audioDevice;
};

// 可直接渲染的卡片状态（格式化后的字符串放在这里，便于在没有
// 控件的情况下对跟踪逻辑做单元测试）。
struct MetricView {
    QString value;    // "29.98" 或 "—"
    QString unit;     // "fps"、"Mbps"、"ms" 等；无值时为空
    QString subtitle;
    QString tag;      // 右上角语境标签
    QString tooltip;  // 额外的可选 tooltip（如音频错误文本）
    QVector<double> samples;
    bool hasGuide = false;
    double guide = 0.0;
    bool fixedRange = false;
    double fixedMin = 0.0;
    double fixedMax = 0.0;
    bool warning = false;
    ChartKind chart = ChartKind::Line;
};

// 把 1 Hz 快照转换为 60 点序列和格式化后的卡片视图。
// 所有计算都只使用现有后端计数器；不增加线程或定时器。
class MetricsTracker {
public:
    void reset(const MetricInputs& context);
    void sample(const MetricInputs& inputs);
    // 只更新上下文标记（目标帧率、输出目标、麦克风开关、码率），
    // 不改动历史曲线或上一次输出会话。
    void updateContext(const MetricInputs& context);
    // 预览停止时调用：刷新采集数值，但不追加新的曲线点
    // （曲线冻结在最后一次采样）。
    void finishCapture(const MetricInputs& inputs);
    // 输出会话停止后调用。inputs 必须描述最终的输出状态
    // （outputActive=true，并带最终的 MediaPipelineStats）。
    void noteOutputFinished(const MetricInputs& inputs);

    MetricView view(const QString& id) const;
    QVector<double> samples(const QString& id) const;
    bool hasOutputSession() const { return lastOutput_.valid; }
    // 供性能页读取的输入快照：当前上下文/采集计数 + 最近一次输出会话的
    // 完整计数（当前无输出时用上次会话补齐；outputActive 仍为 false，
    // 调用方可据此标注"上次"）。不改变跟踪器状态。
    MetricInputs displayInputs() const;

private:
    struct OutputRecord {
        bool valid = false;
        bool live = false;
        double elapsed = 0.0;
        quint64 frames = 0;
        quint64 packets = 0;
        quint64 bytes = 0;
        quint64 timelineClamps = 0;
        quint64 rawDropped = 0;
        quint64 packetsDropped = 0;
        quint64 audioPcmDropped = 0;
        quint64 audioPacketsDropped = 0;
        quint64 audioFrames = 0;
        quint64 audioPackets = 0;
        bool audioRequested = false;
        bool audioActive = false;
        double audioDb = -60.0;
        QString audioError;
        QString audioDevice;
        quint64 drops() const { return rawDropped + packetsDropped + audioPcmDropped; }
    };

    void push(const QString& id, double value);
    void resetOutputSeries();
    MetricView viewFps() const;
    MetricView viewCapture() const;
    MetricView viewBitrate() const;
    MetricView viewDrops() const;
    MetricView viewDuration() const;
    MetricView viewEncoded() const;
    MetricView viewCaptured() const;
    MetricView viewFailures() const;
    MetricView viewResolution() const;
    MetricView viewTarget() const;
    MetricView viewAudio() const;

    MetricInputs last_;
    QHash<QString, QVector<double>> series_;

    bool hasCaptureData_ = false;
    bool captureBaseline_ = false;
    double capElapsed_ = 0.0;
    double capTotalMs_ = 0.0;
    quint64 capFrames_ = 0;
    quint64 capFailures_ = 0;
    quint64 capDrops_ = 0;
    double emaFps_ = 0.0;
    double emaCaptureMs_ = 0.0;

    bool outputBaseline_ = false;
    bool bitrateValid_ = false;
    double outElapsed_ = 0.0;
    quint64 outBytes_ = 0;
    quint64 outFrames_ = 0;
    double emaBitrate_ = 0.0;

    OutputRecord lastOutput_;
};

// 把 0..1 峰值格式化为限幅后的 dBFS（-60..0）。
QString formatPeakDb(double level);

} // 命名空间 labbeam::ui
