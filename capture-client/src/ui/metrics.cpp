#include "metrics.h"

#include <QMetaType>
#include <QSet>
#include <QSettings>
#include <QVariant>

#include <algorithm>
#include <cmath>

namespace labbeam::ui {
namespace {

constexpr int kHistorySize = 60;
constexpr const char* kOrderSettingsKey = "ui/performanceOrder";
constexpr const char* kLegacyCardsSettingsKey = "ui/metricCards";

QString fmt2(double value)
{
    return QString::number(value, 'f', 2);
}

QString fmt1(double value)
{
    return QString::number(value, 'f', 1);
}

double dbFromPeak(double level)
{
    if (!(level > 0.0)) {
        return -60.0;
    }
    const double clamped = std::min(1.0, std::max(1e-5, level));
    return std::max(-60.0, std::min(0.0, 20.0 * std::log10(clamped)));
}

QString durationText(double seconds)
{
    const qint64 total = std::max<qint64>(0, static_cast<qint64>(std::llround(seconds)));
    const qint64 hours = total / 3600;
    const qint64 minutes = (total % 3600) / 60;
    const qint64 secs = total % 60;
    if (hours > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(secs, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2")
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'));
}

QString mbText(quint64 bytes)
{
    return QStringLiteral("%1 MB").arg(QString::number(static_cast<double>(bytes) / 1e6, 'f', 2));
}

QString outputLabel(bool live)
{
    return live ? QStringLiteral("RTMP 推流") : QStringLiteral("本地 FLV");
}

QString aspectText(int width, int height)
{
    if (width <= 0 || height <= 0) {
        return QStringLiteral("—");
    }
    int a = width;
    int b = height;
    while (b != 0) {
        const int t = a % b;
        a = b;
        b = t;
    }
    if (a <= 0) {
        return QStringLiteral("—");
    }
    return QStringLiteral("%1:%2").arg(width / a).arg(height / a);
}

QString bitrateTargetTag(const MetricInputs& in, bool audioInTarget)
{
    const int target = in.videoBitrateKbps + (audioInTarget ? in.audioBitrateKbps : 0);
    if (target >= 1000) {
        return QStringLiteral("目标 ≈%1 Mbps").arg(QString::number(static_cast<double>(target) / 1000.0, 'f', 1));
    }
    return QStringLiteral("目标 ≈%1 kbps").arg(target);
}

void setBitrateValue(MetricView& view, double kbps)
{
    if (kbps >= 1000.0) {
        view.value = fmt2(kbps / 1000.0);
        view.unit = QStringLiteral("Mbps");
    } else {
        view.value = QString::number(kbps, 'f', 0);
        view.unit = QStringLiteral("kbps");
    }
}

} // 匿名命名空间

QString formatPeakDb(double level)
{
    return fmt1(dbFromPeak(level));
}

const QVector<MetricDescriptor>& metricCatalog()
{
    static const QVector<MetricDescriptor> catalog = {
        {QStringLiteral("fps"), QStringLiteral("实测帧率"),
         QStringLiteral("最近约 1 秒的实测帧率（按采集帧计数增量计算并轻度平滑）；副标题为本次运行平均。"),
         QStringLiteral("画面"), MetricHue::Blue, ChartKind::Line, true, true, QString()},
        {QStringLiteral("bitrate"), QStringLiteral("输出码率"),
         QStringLiteral("本地录制或 RTMP 推流写出的媒体负载码率（音视频合计，不含容器开销）。"),
         QStringLiteral("输出"), MetricHue::Violet, ChartKind::Line, true, true, QString()},
        {QStringLiteral("capture"), QStringLiteral("抓屏耗时"),
         QStringLiteral("每帧平均抓屏耗时（由累计抓屏时间增量计算）；虚线为帧预算 1000 / 目标帧率。"),
         QStringLiteral("画面"), MetricHue::Amber, ChartKind::Line, true, true, QString()},
        {QStringLiteral("drops"), QStringLiteral("丢帧"),
         QStringLiteral("编码/封装队列丢帧（含音频 PCM 丢帧）；抓屏失败单独统计并显示在副标题，均来自真实计数。"),
         QStringLiteral("输出"), MetricHue::Rose, ChartKind::Line, true, true, QString()},
        {QStringLiteral("duration"), QStringLiteral("输出时长"),
         QStringLiteral("本次录制/推流已持续时间与输出体积；停止后显示上一次输出会话。"),
         QStringLiteral("输出"), MetricHue::Teal, ChartKind::Line, false, true, QString()},
        {QStringLiteral("encoded"), QStringLiteral("已编码帧数"),
         QStringLiteral("H.264 已编码帧数、写出包数与时间轴钳制次数。"),
         QStringLiteral("输出"), MetricHue::Sky, ChartKind::Line, false, true, QString()},
        {QStringLiteral("captured"), QStringLiteral("已抓帧数"),
         QStringLiteral("采集线程已抓取帧数与累计抓屏失败次数。"),
         QStringLiteral("画面"), MetricHue::Blue, ChartKind::Line, false, true, QString()},
        {QStringLiteral("failures"), QStringLiteral("抓屏失败"),
         QStringLiteral("累计抓屏失败次数；大于 0 时会以提醒色显示。"),
         QStringLiteral("画面"), MetricHue::Amber, ChartKind::Line, false, true, QString()},
        {QStringLiteral("resolution"), QStringLiteral("采集分辨率"),
         QStringLiteral("实际采集帧尺寸与输出尺寸（1280 × 720）。"),
         QStringLiteral("画面"), MetricHue::Slate, ChartKind::Aspect, false, true, QString()},
        {QStringLiteral("target"), QStringLiteral("目标帧率"),
         QStringLiteral("当前选择的采集节拍（30 / 60 / 120 fps）。"),
         QStringLiteral("画面"), MetricHue::Slate, ChartKind::Ruler, false, true, QString()},
        {QStringLiteral("audio"), QStringLiteral("音频电平"),
         QStringLiteral("麦克风峰值电平（dBFS，-60..0）与音频状态；数据来自 MediaPipelineStats.audio*。"),
         QStringLiteral("音频"), MetricHue::Green, ChartKind::Line, false, true, QString()},
        {QStringLiteral("queue"), QStringLiteral("队列深度"),
         QStringLiteral("原始帧/包队列深度；需要后端额外暴露队列长度，当前仅占位（后续）。"),
         QStringLiteral("输出"), MetricHue::Sky, ChartKind::Line, false, false, QStringLiteral("后续")},
    };
    return catalog;
}

const MetricDescriptor* findMetric(const QString& id)
{
    const QVector<MetricDescriptor>& catalog = metricCatalog();
    for (const MetricDescriptor& descriptor : catalog) {
        if (descriptor.id == id) {
            return &descriptor;
        }
    }
    return nullptr;
}

QStringList coreCardIds()
{
    QStringList ids;
    for (const MetricDescriptor& descriptor : metricCatalog()) {
        if (descriptor.defaultSelected) {
            ids << descriptor.id;
        }
    }
    return ids;
}

QStringList defaultPerformanceOrder()
{
    QStringList ids;
    for (const MetricDescriptor& descriptor : metricCatalog()) {
        ids << descriptor.id;
    }
    return ids;
}

QStringList normalizePerformanceOrder(const QStringList& raw)
{
    QStringList result;
    QSet<QString> seen;
    for (const QString& rawId : raw) {
        const QString trimmed = rawId.trimmed();
        if (trimmed.isEmpty() || seen.contains(trimmed)) {
            continue;
        }
        const MetricDescriptor* descriptor = findMetric(trimmed);
        if (!descriptor) {
            continue;
        }
        seen.insert(descriptor->id);
        result << descriptor->id;
    }
    // 补齐缺失的目录项（目录顺序），保证性能页始终覆盖全部指标。
    for (const MetricDescriptor& descriptor : metricCatalog()) {
        if (!seen.contains(descriptor.id)) {
            seen.insert(descriptor.id);
            result << descriptor.id;
        }
    }
    return result;
}

QStringList loadPerformanceOrder(QSettings& settings)
{
    const QVariant value = settings.value(QString::fromLatin1(kOrderSettingsKey));
    QStringList raw;
    if (value.metaType().id() == QMetaType::QStringList) {
        raw = value.toStringList();
    } else if (value.isValid()) {
        raw = value.toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
    }
    // 旧版卡片选择键不再作为功能入口，读取时顺手清理。
    if (settings.contains(QString::fromLatin1(kLegacyCardsSettingsKey))) {
        settings.remove(QString::fromLatin1(kLegacyCardsSettingsKey));
        settings.sync();
    }
    return normalizePerformanceOrder(raw);
}

void savePerformanceOrder(QSettings& settings, const QStringList& ids)
{
    settings.setValue(QString::fromLatin1(kOrderSettingsKey), normalizePerformanceOrder(ids));
    settings.sync();
}

void MetricsTracker::reset(const MetricInputs& context)
{
    last_ = context;
    last_.outputActive = false;
    last_.audioActive = false;
    last_.audioLevel = 0.0;
    series_.clear();
    hasCaptureData_ = false;
    captureBaseline_ = false;
    capElapsed_ = 0.0;
    capTotalMs_ = 0.0;
    capFrames_ = 0;
    capFailures_ = 0;
    capDrops_ = 0;
    emaFps_ = 0.0;
    emaCaptureMs_ = 0.0;
    outputBaseline_ = false;
    bitrateValid_ = false;
    outElapsed_ = 0.0;
    outBytes_ = 0;
    outFrames_ = 0;
    emaBitrate_ = 0.0;
    lastOutput_ = OutputRecord{};
}

void MetricsTracker::updateContext(const MetricInputs& context)
{
    last_.targetFps = context.targetFps;
    last_.outputIsRtmp = context.outputIsRtmp;
    if (!last_.outputActive) {
        last_.audioRequested = context.audioRequested;
    }
    last_.videoBitrateKbps = context.videoBitrateKbps;
    last_.audioBitrateKbps = context.audioBitrateKbps;
    last_.outputWidth = context.outputWidth;
    last_.outputHeight = context.outputHeight;
    last_.captureRunning = context.captureRunning;
}

void MetricsTracker::push(const QString& id, double value)
{
    QVector<double>& series = series_[id];
    series.append(value);
    if (series.size() > kHistorySize) {
        series.remove(0, series.size() - kHistorySize);
    }
}

void MetricsTracker::resetOutputSeries()
{
    series_.remove(QStringLiteral("bitrate"));
    series_.remove(QStringLiteral("elapsed"));
    series_.remove(QStringLiteral("encoded"));
    series_.remove(QStringLiteral("audio"));
}

void MetricsTracker::sample(const MetricInputs& inputs)
{
    last_ = inputs;

    // ------------------------------------------------------------- 采集侧
    if (inputs.captureFrames > 0 && inputs.captureElapsed > 0.0) {
        hasCaptureData_ = true;
        const double totalMs = inputs.averageCaptureMs * static_cast<double>(inputs.captureFrames);
        const quint64 liveDrops = inputs.rawDropped + inputs.packetsDropped + inputs.audioPcmDropped;
        const quint64 totalDrops = inputs.outputActive ? liveDrops
                                                       : (lastOutput_.valid ? lastOutput_.drops() : 0);
        if (!captureBaseline_) {
            captureBaseline_ = true;
            emaFps_ = inputs.averageFps;
            emaCaptureMs_ = inputs.averageCaptureMs;
            push(QStringLiteral("fps"), emaFps_);
            push(QStringLiteral("capture"), emaCaptureMs_);
            push(QStringLiteral("captured"), inputs.averageFps);
            push(QStringLiteral("failures"), 0.0);
            push(QStringLiteral("drops"), 0.0);
        } else {
            const double dt = inputs.captureElapsed - capElapsed_;
            if (dt >= 0.2) {
                const quint64 df = inputs.captureFrames >= capFrames_ ? inputs.captureFrames - capFrames_ : 0;
                const double instFps = static_cast<double>(df) / dt;
                emaFps_ += 0.4 * (instFps - emaFps_);
                if (df > 0) {
                    const double dTotal = totalMs - capTotalMs_;
                    const double instCapture = dTotal / static_cast<double>(df);
                    emaCaptureMs_ += 0.4 * (instCapture - emaCaptureMs_);
                }
                push(QStringLiteral("fps"), emaFps_);
                push(QStringLiteral("capture"), emaCaptureMs_);
                push(QStringLiteral("captured"), instFps);
                const quint64 failDelta = inputs.captureFailures >= capFailures_
                                              ? inputs.captureFailures - capFailures_
                                              : 0;
                push(QStringLiteral("failures"), static_cast<double>(failDelta) / dt);
                const quint64 dropDelta = totalDrops >= capDrops_ ? totalDrops - capDrops_ : 0;
                push(QStringLiteral("drops"), static_cast<double>(dropDelta) / dt);
            }
        }
        capElapsed_ = inputs.captureElapsed;
        capTotalMs_ = totalMs;
        capFrames_ = inputs.captureFrames;
        capFailures_ = inputs.captureFailures;
        capDrops_ = totalDrops;
    }

    // -------------------------------------------------------------- 输出侧
    if (!inputs.outputActive) {
        return;
    }
    if (!outputBaseline_) {
        outputBaseline_ = true;
        resetOutputSeries();
        lastOutput_ = OutputRecord{};
        bitrateValid_ = false;
        emaBitrate_ = 0.0;
        outElapsed_ = inputs.outputElapsed;
        outBytes_ = inputs.bytesWritten;
        outFrames_ = inputs.framesEncoded;
        if (inputs.outputElapsed >= 0.2) {
            emaBitrate_ = static_cast<double>(inputs.bytesWritten) * 8.0 / 1000.0 / inputs.outputElapsed;
            bitrateValid_ = true;
            push(QStringLiteral("bitrate"), emaBitrate_);
            push(QStringLiteral("elapsed"), inputs.outputElapsed);
            push(QStringLiteral("encoded"), static_cast<double>(inputs.framesEncoded) / inputs.outputElapsed);
            if (inputs.audioActive) {
                push(QStringLiteral("audio"), dbFromPeak(inputs.audioLevel));
            }
        }
        return;
    }

    const double dt = inputs.outputElapsed - outElapsed_;
    if (dt >= 0.2) {
        const quint64 dBytes = inputs.bytesWritten >= outBytes_ ? inputs.bytesWritten - outBytes_ : 0;
        const double kbps = static_cast<double>(dBytes) * 8.0 / 1000.0 / dt;
        if (!bitrateValid_) {
            // 会话的第一个真实窗口：用它初始化 EMA，避免从 0 开始混合
            // （否则第一秒的数值会偏低）。
            emaBitrate_ = kbps;
            bitrateValid_ = true;
        } else {
            emaBitrate_ += 0.4 * (kbps - emaBitrate_);
        }
        push(QStringLiteral("bitrate"), emaBitrate_);
        push(QStringLiteral("elapsed"), inputs.outputElapsed);
        const quint64 dFrames = inputs.framesEncoded >= outFrames_ ? inputs.framesEncoded - outFrames_ : 0;
        push(QStringLiteral("encoded"), static_cast<double>(dFrames) / dt);
        if (inputs.audioActive) {
            push(QStringLiteral("audio"), dbFromPeak(inputs.audioLevel));
        }
    }
    outElapsed_ = inputs.outputElapsed;
    outBytes_ = inputs.bytesWritten;
    outFrames_ = inputs.framesEncoded;
}

void MetricsTracker::finishCapture(const MetricInputs& inputs)
{
    last_ = inputs;
    last_.outputActive = false;
    last_.audioActive = false;
    last_.audioLevel = 0.0;
    if (inputs.captureFrames > 0) {
        hasCaptureData_ = true;
        if (!captureBaseline_) {
            captureBaseline_ = true;
            emaFps_ = inputs.averageFps;
            emaCaptureMs_ = inputs.averageCaptureMs;
        }
        capElapsed_ = inputs.captureElapsed;
        capFrames_ = inputs.captureFrames;
        capFailures_ = inputs.captureFailures;
        capTotalMs_ = inputs.averageCaptureMs * static_cast<double>(inputs.captureFrames);
    }
}

void MetricsTracker::noteOutputFinished(const MetricInputs& inputs)
{
    OutputRecord record;
    record.valid = true;
    record.live = inputs.outputIsRtmp;
    record.elapsed = inputs.outputElapsed;
    record.frames = inputs.framesEncoded;
    record.packets = inputs.packetsWritten;
    record.bytes = inputs.bytesWritten;
    record.timelineClamps = inputs.timelineClamps;
    record.rawDropped = inputs.rawDropped;
    record.packetsDropped = inputs.packetsDropped;
    record.audioPcmDropped = inputs.audioPcmDropped;
    record.audioPacketsDropped = inputs.audioPacketsDropped;
    record.audioFrames = inputs.audioFramesEncoded;
    record.audioPackets = inputs.audioPacketsWritten;
    record.audioRequested = inputs.audioRequested;
    record.audioActive = inputs.audioActive;
    record.audioDb = dbFromPeak(inputs.audioLevel);
    record.audioError = inputs.audioError;
    record.audioDevice = inputs.audioDevice;
    lastOutput_ = record;
    capDrops_ = record.drops();
    outputBaseline_ = false;
    bitrateValid_ = false;

    last_ = inputs;
    last_.outputActive = false;
    last_.audioActive = false;
    last_.audioLevel = 0.0;
}

QVector<double> MetricsTracker::samples(const QString& id) const
{
    return series_.value(id);
}

MetricInputs MetricsTracker::displayInputs() const
{
    MetricInputs out = last_;
    if (!out.outputActive && lastOutput_.valid) {
        out.outputIsRtmp = lastOutput_.live;
        out.outputElapsed = lastOutput_.elapsed;
        out.framesEncoded = lastOutput_.frames;
        out.packetsWritten = lastOutput_.packets;
        out.bytesWritten = lastOutput_.bytes;
        out.timelineClamps = lastOutput_.timelineClamps;
        out.rawDropped = lastOutput_.rawDropped;
        out.packetsDropped = lastOutput_.packetsDropped;
        out.audioPcmDropped = lastOutput_.audioPcmDropped;
        out.audioPacketsDropped = lastOutput_.audioPacketsDropped;
        out.audioFramesEncoded = lastOutput_.audioFrames;
        out.audioPacketsWritten = lastOutput_.audioPackets;
        out.audioRequested = lastOutput_.audioRequested;
        out.audioActive = lastOutput_.audioActive;
        out.audioError = lastOutput_.audioError;
        out.audioDevice = lastOutput_.audioDevice;
        out.audioLevel = lastOutput_.audioActive ? std::pow(10.0, lastOutput_.audioDb / 20.0) : 0.0;
    }
    return out;
}

MetricView MetricsTracker::view(const QString& id) const
{
    if (id == QLatin1String("fps")) {
        return viewFps();
    }
    if (id == QLatin1String("capture")) {
        return viewCapture();
    }
    if (id == QLatin1String("bitrate")) {
        return viewBitrate();
    }
    if (id == QLatin1String("drops")) {
        return viewDrops();
    }
    if (id == QLatin1String("duration")) {
        return viewDuration();
    }
    if (id == QLatin1String("encoded")) {
        return viewEncoded();
    }
    if (id == QLatin1String("captured")) {
        return viewCaptured();
    }
    if (id == QLatin1String("failures")) {
        return viewFailures();
    }
    if (id == QLatin1String("resolution")) {
        return viewResolution();
    }
    if (id == QLatin1String("target")) {
        return viewTarget();
    }
    if (id == QLatin1String("audio")) {
        return viewAudio();
    }
    MetricView empty;
    empty.value = QStringLiteral("—");
    empty.subtitle = QStringLiteral("暂不可用");
    return empty;
}

MetricView MetricsTracker::viewFps() const
{
    MetricView view;
    view.chart = ChartKind::Line;
    view.tag = QStringLiteral("目标 %1").arg(last_.targetFps);
    view.hasGuide = true;
    view.guide = last_.targetFps;
    view.samples = series_.value(QStringLiteral("fps"));
    if (!hasCaptureData_) {
        view.value = QStringLiteral("—");
        view.subtitle = last_.captureRunning ? QStringLiteral("正在采集…") : QStringLiteral("未开始预览");
        return view;
    }
    view.value = fmt2(emaFps_);
    view.unit = QStringLiteral("fps");
    view.subtitle = QStringLiteral("目标 %1 fps · 平均 %2 fps").arg(last_.targetFps).arg(fmt2(last_.averageFps));
    return view;
}

MetricView MetricsTracker::viewCapture() const
{
    const double budget = 1000.0 / static_cast<double>(std::max(1, last_.targetFps));
    MetricView view;
    view.chart = ChartKind::Line;
    view.tag = QStringLiteral("预算 %1 ms").arg(qRound(budget));
    view.hasGuide = true;
    view.guide = budget;
    view.samples = series_.value(QStringLiteral("capture"));
    if (!hasCaptureData_) {
        view.value = QStringLiteral("—");
        view.subtitle = last_.captureRunning ? QStringLiteral("正在采集…") : QStringLiteral("未开始预览");
        return view;
    }
    view.value = fmt1(emaCaptureMs_);
    view.unit = QStringLiteral("ms");
    view.subtitle = QStringLiteral("单帧平均 · 预算 %1 ms").arg(fmt1(budget));
    return view;
}

MetricView MetricsTracker::viewBitrate() const
{
    bool audioInTarget = last_.audioRequested;
    if (last_.outputActive) {
        audioInTarget = last_.audioRequested && last_.audioActive;
    } else if (lastOutput_.valid) {
        audioInTarget = lastOutput_.audioRequested && lastOutput_.audioActive;
    }
    const double targetKbps = static_cast<double>(last_.videoBitrateKbps)
                              + (audioInTarget ? static_cast<double>(last_.audioBitrateKbps) : 0.0);
    MetricView view;
    view.chart = ChartKind::Line;
    view.tag = bitrateTargetTag(last_, audioInTarget);
    view.hasGuide = true;
    view.guide = targetKbps;
    view.samples = series_.value(QStringLiteral("bitrate"));

    if (last_.outputActive) {
        view.subtitle = QStringLiteral("%1 · 写出 %2 包")
                            .arg(outputLabel(last_.outputIsRtmp))
                            .arg(last_.packetsWritten);
        if (bitrateValid_) {
            setBitrateValue(view, emaBitrate_);
        } else {
            view.value = QStringLiteral("—");
        }
        return view;
    }
    if (lastOutput_.valid) {
        const double kbps = lastOutput_.elapsed > 0.0
                                ? static_cast<double>(lastOutput_.bytes) * 8.0 / 1000.0 / lastOutput_.elapsed
                                : 0.0;
        setBitrateValue(view, kbps);
        view.subtitle = QStringLiteral("上次 · %1 · 写出 %2 包")
                            .arg(outputLabel(lastOutput_.live))
                            .arg(lastOutput_.packets);
        return view;
    }
    view.value = QStringLiteral("—");
    view.subtitle = QStringLiteral("未开始输出");
    return view;
}

MetricView MetricsTracker::viewDrops() const
{
    MetricView view;
    view.chart = ChartKind::Line;
    view.tag = QStringLiteral("累计");
    view.samples = series_.value(QStringLiteral("drops"));
    const quint64 failures = last_.captureFailures;

    if (last_.outputActive) {
        const quint64 raw = last_.rawDropped;
        const quint64 packet = last_.packetsDropped;
        const quint64 pcm = last_.audioPcmDropped;
        const quint64 total = raw + packet + pcm;
        view.value = QString::number(total);
        view.unit = QStringLiteral("帧");
        view.warning = total > 0 || failures > 0;
        view.subtitle = QStringLiteral("raw %1 · pkt %2 · pcm %3 · 失败 %4")
                            .arg(raw)
                            .arg(packet)
                            .arg(pcm)
                            .arg(failures);
        return view;
    }
    if (lastOutput_.valid) {
        const quint64 total = lastOutput_.drops();
        view.value = QString::number(total);
        view.unit = QStringLiteral("帧");
        view.warning = total > 0 || failures > 0;
        view.subtitle = QStringLiteral("上次 · raw %1 · pkt %2 · pcm %3 · 失败 %4")
                            .arg(lastOutput_.rawDropped)
                            .arg(lastOutput_.packetsDropped)
                            .arg(lastOutput_.audioPcmDropped)
                            .arg(failures);
        return view;
    }
    if (hasCaptureData_) {
        view.value = QStringLiteral("0");
        view.unit = QStringLiteral("帧");
        view.warning = failures > 0;
        view.subtitle = QStringLiteral("raw 0 · pkt 0 · pcm 0 · 失败 %1").arg(failures);
        return view;
    }
    view.value = QStringLiteral("—");
    view.subtitle = last_.captureRunning ? QStringLiteral("正在采集…") : QStringLiteral("未开始预览");
    return view;
}

MetricView MetricsTracker::viewDuration() const
{
    MetricView view;
    view.chart = ChartKind::Line;
    view.samples = series_.value(QStringLiteral("elapsed"));
    if (last_.outputActive) {
        view.tag = outputLabel(last_.outputIsRtmp);
        view.value = durationText(last_.outputElapsed);
        view.subtitle = QStringLiteral("编码 %1 帧 · %2").arg(last_.framesEncoded).arg(mbText(last_.bytesWritten));
        return view;
    }
    if (lastOutput_.valid) {
        view.tag = outputLabel(lastOutput_.live);
        view.value = durationText(lastOutput_.elapsed);
        view.subtitle = QStringLiteral("上次 · 编码 %1 帧 · %2")
                            .arg(lastOutput_.frames)
                            .arg(mbText(lastOutput_.bytes));
        return view;
    }
    view.tag = outputLabel(last_.outputIsRtmp);
    view.value = QStringLiteral("—");
    view.subtitle = QStringLiteral("未开始输出");
    return view;
}

MetricView MetricsTracker::viewEncoded() const
{
    MetricView view;
    view.chart = ChartKind::Line;
    view.tag = QStringLiteral("累计");
    view.samples = series_.value(QStringLiteral("encoded"));
    if (last_.outputActive) {
        view.value = QString::number(last_.framesEncoded);
        view.unit = QStringLiteral("帧");
        view.subtitle = QStringLiteral("写出 %1 包 · 时间轴钳制 %2")
                            .arg(last_.packetsWritten)
                            .arg(last_.timelineClamps);
        return view;
    }
    if (lastOutput_.valid) {
        view.value = QString::number(lastOutput_.frames);
        view.unit = QStringLiteral("帧");
        view.subtitle = QStringLiteral("上次 · 写出 %1 包 · 时间轴钳制 %2")
                            .arg(lastOutput_.packets)
                            .arg(lastOutput_.timelineClamps);
        return view;
    }
    view.value = QStringLiteral("—");
    view.subtitle = QStringLiteral("未开始输出");
    return view;
}

MetricView MetricsTracker::viewCaptured() const
{
    MetricView view;
    view.chart = ChartKind::Line;
    view.tag = QStringLiteral("累计");
    view.samples = series_.value(QStringLiteral("captured"));
    if (!hasCaptureData_) {
        view.value = QStringLiteral("—");
        view.subtitle = last_.captureRunning ? QStringLiteral("正在采集…") : QStringLiteral("未开始预览");
        return view;
    }
    view.value = QString::number(last_.captureFrames);
    view.unit = QStringLiteral("帧");
    view.subtitle = QStringLiteral("抓屏失败 %1 · 运行 %2 s")
                        .arg(last_.captureFailures)
                        .arg(fmt1(last_.captureElapsed));
    return view;
}

MetricView MetricsTracker::viewFailures() const
{
    MetricView view;
    view.chart = ChartKind::Line;
    view.tag = QStringLiteral("累计");
    view.samples = series_.value(QStringLiteral("failures"));
    if (!hasCaptureData_) {
        view.value = QStringLiteral("—");
        view.subtitle = last_.captureRunning ? QStringLiteral("正在采集…") : QStringLiteral("未开始预览");
        return view;
    }
    view.value = QString::number(last_.captureFailures);
    view.unit = QStringLiteral("次");
    view.warning = last_.captureFailures > 0;
    view.subtitle = last_.captureFailures > 0 ? QStringLiteral("累计抓屏失败 · 详情见日志")
                                              : QStringLiteral("累计抓屏失败");
    return view;
}

MetricView MetricsTracker::viewResolution() const
{
    MetricView view;
    view.chart = ChartKind::Aspect;
    view.tag = QStringLiteral("采集");
    const int outW = last_.outputWidth;
    const int outH = last_.outputHeight;
    if (last_.width > 0 && last_.height > 0) {
        view.value = QStringLiteral("%1 × %2").arg(last_.width).arg(last_.height);
        view.subtitle = QStringLiteral("输出 %1 × %2 · %3").arg(outW).arg(outH).arg(aspectText(outW, outH));
    } else {
        view.value = QStringLiteral("—");
        view.subtitle = QStringLiteral("输出 %1 × %2 · %3").arg(outW).arg(outH).arg(aspectText(outW, outH));
    }
    return view;
}

MetricView MetricsTracker::viewTarget() const
{
    MetricView view;
    view.chart = ChartKind::Ruler;
    view.tag = QStringLiteral("设置");
    view.value = QString::number(last_.targetFps);
    view.unit = QStringLiteral("fps");
    view.subtitle = QStringLiteral("采集节拍 %1 ms").arg(fmt1(1000.0 / static_cast<double>(std::max(1, last_.targetFps))));
    return view;
}

MetricView MetricsTracker::viewAudio() const
{
    MetricView view;
    view.chart = ChartKind::Line;
    view.tag = QStringLiteral("峰值");
    view.fixedRange = true;
    view.fixedMin = -60.0;
    view.fixedMax = 0.0;
    view.samples = series_.value(QStringLiteral("audio"));

    if (last_.outputActive) {
        if (last_.audioActive) {
            view.value = fmt1(dbFromPeak(last_.audioLevel));
            view.unit = QStringLiteral("dBFS");
            const quint64 audioDrops = last_.audioPcmDropped + last_.audioPacketsDropped;
            view.subtitle = QStringLiteral("峰值 · 采集中 · AAC 128k · 音频丢 %1").arg(audioDrops);
            if (!last_.audioDevice.isEmpty()) {
                view.tooltip = QStringLiteral("输入设备：%1").arg(last_.audioDevice);
            }
        } else if (last_.audioRequested) {
            view.value = QStringLiteral("—");
            view.subtitle = QStringLiteral("麦克风不可用 · 仅视频");
            view.warning = true;
            view.tooltip = last_.audioError;
        } else {
            view.value = QStringLiteral("—");
            view.subtitle = QStringLiteral("麦克风已关闭 · 仅视频");
        }
        return view;
    }
    if (lastOutput_.valid) {
        if (lastOutput_.audioActive) {
            view.value = fmt1(lastOutput_.audioDb);
            view.unit = QStringLiteral("dBFS");
            const quint64 audioDrops = lastOutput_.audioPcmDropped + lastOutput_.audioPacketsDropped;
            view.subtitle = QStringLiteral("上次 · 采集中 · AAC 128k · 音频丢 %1").arg(audioDrops);
            if (!lastOutput_.audioDevice.isEmpty()) {
                view.tooltip = QStringLiteral("输入设备：%1").arg(lastOutput_.audioDevice);
            }
        } else if (lastOutput_.audioRequested) {
            view.value = QStringLiteral("—");
            view.subtitle = QStringLiteral("上次 · 麦克风不可用 · 仅视频");
            view.warning = true;
            view.tooltip = lastOutput_.audioError;
        } else {
            view.value = QStringLiteral("—");
            view.subtitle = QStringLiteral("上次 · 麦克风已关闭 · 仅视频");
        }
        return view;
    }
    view.value = QStringLiteral("—");
    view.subtitle = last_.audioRequested ? QStringLiteral("未开始输出 · 麦克风已开启")
                                         : QStringLiteral("未开始输出 · 麦克风已关闭");
    return view;
}

} // 命名空间 labbeam::ui
