// UI 指标目录、性能页排序持久化与 1 Hz 指标跟踪器的单元测试。
// 仅依赖 QtCore；不涉及控件、后端线程或音频设备。
//
// 已由 Lead 接入 CMake 的 `labbeam_ui_logic_tests` 目标（CTest：
// ui_logic_tests）；运行：`ctest --test-dir capture-client/build-ui -R ui_logic_tests`。

#include "metrics.h"

#include <QDir>
#include <QSettings>
#include <QString>
#include <QUuid>

#include <cmath>
#include <cstdio>

using namespace labbeam::ui;

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line)
{
    if (!condition) {
        ++g_failures;
        std::printf("FAIL line %d: %s\n", line, expression);
    }
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

void checkEqual(const QString& actual, const QString& expected, const char* what, int line)
{
    if (actual != expected) {
        ++g_failures;
        std::printf("FAIL line %d: %s\n  expected: %s\n  actual:   %s\n", line, what,
                    expected.toUtf8().constData(), actual.toUtf8().constData());
    }
}

#define CHECK_EQ(actual, expected) checkEqual((actual), (expected), #actual, __LINE__)

void checkNear(double actual, double expected, double tolerance, const char* what, int line)
{
    if (std::abs(actual - expected) > tolerance) {
        ++g_failures;
        std::printf("FAIL line %d: %s (expected %.4f, got %.4f)\n", line, what, expected, actual);
    }
}

#define CHECK_NEAR(actual, expected, tolerance) checkNear((actual), (expected), (tolerance), #actual, __LINE__)

MetricInputs captureInputs(double elapsed, quint64 frames, double averageCaptureMs, int targetFps = 30)
{
    MetricInputs in;
    in.targetFps = targetFps;
    in.captureRunning = true;
    in.captureElapsed = elapsed;
    in.captureFrames = frames;
    in.captureAttempts = frames;
    in.averageFps = elapsed > 0.0 ? static_cast<double>(frames) / elapsed : 0.0;
    in.averageCaptureMs = averageCaptureMs;
    in.width = 2560;
    in.height = 1440;
    return in;
}

void testCatalogAndOrdering()
{
    CHECK_EQ(coreCardIds().join(QLatin1Char(',')), QStringLiteral("fps,bitrate,capture,drops"));
    CHECK(metricCatalog().size() == 12);
    CHECK(findMetric(QStringLiteral("audio")) != nullptr);
    CHECK(findMetric(QStringLiteral("queue")) != nullptr);
    CHECK_EQ(findMetric(QStringLiteral("queue"))->badge, QStringLiteral("后续"));
    CHECK(findMetric(QStringLiteral("nope")) == nullptr);

    // 默认顺序 = 目录顺序（全部 12 项，含占位的队列深度）。
    const QString defaultOrder = QStringLiteral("fps,bitrate,capture,drops,duration,encoded,captured,failures,resolution,target,audio,queue");
    CHECK_EQ(defaultPerformanceOrder().join(QLatin1Char(',')), defaultOrder);
    CHECK_EQ(normalizePerformanceOrder({}).join(QLatin1Char(',')), defaultOrder);

    // 用户顺序保留；未知 id 被丢弃、重复项合并；缺失项按目录顺序补到末尾。
    CHECK_EQ(normalizePerformanceOrder({QStringLiteral("drops"), QStringLiteral("nope"),
                                        QStringLiteral("fps"), QStringLiteral("drops")})
                 .join(QLatin1Char(',')),
             QStringLiteral("drops,fps,bitrate,capture,duration,encoded,captured,failures,resolution,target,audio,queue"));
    // 全量倒序自定义顺序保持稳定。
    QStringList reversed;
    for (const MetricDescriptor& descriptor : metricCatalog()) {
        reversed.prepend(descriptor.id);
    }
    CHECK_EQ(normalizePerformanceOrder(reversed).join(QLatin1Char(',')), reversed.join(QLatin1Char(',')));
}

void testOrderingPersistence()
{
    // 写入当前工作目录下的唯一目录，使测试不依赖
    // agent/沙箱会话中 %TEMP% 是否可写。
    const QString dirPath = QDir(QDir::currentPath())
                                .filePath(QStringLiteral("labbeam-metrics-test-")
                                          + QUuid::createUuid().toString(QUuid::Id128));
    if (!QDir().mkpath(dirPath)) {
        std::printf("FAIL: cannot create test directory %s\n", dirPath.toUtf8().constData());
        ++g_failures;
        return;
    }
    const QString path = QDir(dirPath).filePath(QStringLiteral("ui.ini"));
    {
        QSettings settings(path, QSettings::IniFormat);
        CHECK_EQ(loadPerformanceOrder(settings).join(QLatin1Char(',')),
                 QStringLiteral("fps,bitrate,capture,drops,duration,encoded,captured,failures,resolution,target,audio,queue"));
        savePerformanceOrder(settings, {QStringLiteral("target"), QStringLiteral("audio"),
                                        QStringLiteral("fps"), QStringLiteral("unknown")});
    }
    {
        QSettings settings(path, QSettings::IniFormat);
        // 保存时补全缺失目录项，重启后仍为 12 项完整顺序。
        CHECK_EQ(loadPerformanceOrder(settings).join(QLatin1Char(',')),
                 QStringLiteral("target,audio,fps,bitrate,capture,drops,duration,encoded,captured,failures,resolution,queue"));
        // 逗号分隔的字符串值同样兼容。
        settings.setValue(QStringLiteral("ui/performanceOrder"), QStringLiteral("drops,capture"));
        settings.sync();
        CHECK_EQ(loadPerformanceOrder(settings).join(QLatin1Char(',')),
                 QStringLiteral("drops,capture,fps,bitrate,duration,encoded,captured,failures,resolution,target,audio,queue"));
        // 旧版卡片选择键不再作为功能入口，读取时清理。
        settings.setValue(QStringLiteral("ui/metricCards"), QStringLiteral("fps,bitrate"));
        settings.sync();
        loadPerformanceOrder(settings);
        CHECK(!settings.contains(QStringLiteral("ui/metricCards")));
    }
    QDir(dirPath).removeRecursively();
}

void testCaptureSampling()
{
    MetricsTracker tracker;
    MetricInputs context;
    context.targetFps = 30;
    context.captureRunning = true;
    tracker.reset(context);

    // 尚未采样时，卡片显示破折号并带目标提示。
    MetricView emptyFps = tracker.view(QStringLiteral("fps"));
    CHECK_EQ(emptyFps.value, QStringLiteral("—"));
    CHECK_EQ(emptyFps.tag, QStringLiteral("目标 30"));
    CHECK(emptyFps.hasGuide);
    CHECK_NEAR(emptyFps.guide, 30.0, 1e-9);
    CHECK(emptyFps.samples.isEmpty());

    // 第一次采样（预览开始约一秒后）：用累计值初始化
    // 曲线和 EMA。
    tracker.sample(captureInputs(1.0, 30, 10.0));
    MetricView fps = tracker.view(QStringLiteral("fps"));
    CHECK_EQ(fps.value, QStringLiteral("30.00"));
    CHECK_EQ(fps.unit, QStringLiteral("fps"));
    CHECK_EQ(fps.subtitle, QStringLiteral("目标 30 fps · 平均 30.00 fps"));
    CHECK(fps.samples.size() == 1);
    MetricView capture = tracker.view(QStringLiteral("capture"));
    CHECK_EQ(capture.value, QStringLiteral("10.0"));
    CHECK_EQ(capture.unit, QStringLiteral("ms"));
    CHECK_EQ(capture.subtitle, QStringLiteral("单帧平均 · 预算 33.3 ms"));
    CHECK(capture.hasGuide);
    CHECK_NEAR(capture.guide, 1000.0 / 30.0, 1e-6);
    CHECK_EQ(tracker.view(QStringLiteral("captured")).value, QStringLiteral("30"));
    CHECK_EQ(tracker.view(QStringLiteral("drops")).value, QStringLiteral("0"));
    CHECK_EQ(tracker.view(QStringLiteral("resolution")).value, QStringLiteral("2560 × 1440"));
    CHECK_EQ(tracker.view(QStringLiteral("resolution")).subtitle, QStringLiteral("输出 1280 × 720 · 16:9"));
    CHECK_EQ(tracker.view(QStringLiteral("target")).value, QStringLiteral("30"));
    CHECK_EQ(tracker.view(QStringLiteral("captured")).subtitle, QStringLiteral("抓屏失败 0 · 运行 1.0 s"));

    // 第二次采样：窗口值。1 s 内 29 帧 -> 窗口帧率 29 fps，
    // EMA = 30 + 0.4*(29-30) = 29.6。抓屏总时长从 300 ms 增至 619.5 ms：
    // 319.5 / 29 = 11.017 ms -> EMA = 10.4069 ms。
    tracker.sample(captureInputs(2.0, 59, 10.5));
    fps = tracker.view(QStringLiteral("fps"));
    CHECK_EQ(fps.value, QStringLiteral("29.60"));
    CHECK_EQ(fps.subtitle, QStringLiteral("目标 30 fps · 平均 29.50 fps"));
    CHECK(fps.samples.size() == 2);
    CHECK_NEAR(fps.samples.last(), 29.6, 1e-9);
    capture = tracker.view(QStringLiteral("capture"));
    CHECK_EQ(capture.value, QStringLiteral("10.4"));
    CHECK_EQ(tracker.view(QStringLiteral("captured")).value, QStringLiteral("59"));

    // finishCapture 冻结曲线，但刷新最终数值。
    MetricInputs finalInputs = captureInputs(3.0, 89, 11.0);
    finalInputs.captureRunning = false;
    finalInputs.captureFailures = 2;
    finalInputs.averageFps = 89.0 / 3.0;
    tracker.finishCapture(finalInputs);
    fps = tracker.view(QStringLiteral("fps"));
    CHECK(fps.samples.size() == 2);
    CHECK_EQ(fps.subtitle, QStringLiteral("目标 30 fps · 平均 29.67 fps"));
    CHECK_EQ(tracker.view(QStringLiteral("failures")).value, QStringLiteral("2"));
    CHECK(tracker.view(QStringLiteral("failures")).warning);
    CHECK_EQ(tracker.view(QStringLiteral("drops")).subtitle, QStringLiteral("raw 0 · pkt 0 · pcm 0 · 失败 2"));

    // reset() 清空全部状态并应用新的上下文（目标 60）。
    MetricInputs context60;
    context60.targetFps = 60;
    tracker.reset(context60);
    CHECK_EQ(tracker.view(QStringLiteral("fps")).value, QStringLiteral("—"));
    CHECK_EQ(tracker.view(QStringLiteral("fps")).tag, QStringLiteral("目标 60"));
    CHECK_EQ(tracker.view(QStringLiteral("capture")).tag, QStringLiteral("预算 17 ms"));
    CHECK_EQ(tracker.view(QStringLiteral("capture")).subtitle, QStringLiteral("未开始预览"));
    CHECK(!tracker.hasOutputSession());
}

void testOutputSamplingAndRetention()
{
    MetricsTracker tracker;
    MetricInputs in;
    in.targetFps = 30;
    in.captureRunning = true;
    tracker.reset(in);

    // 一秒预览（让采集类卡片与输出同时有数据）。
    tracker.sample(captureInputs(1.0, 30, 10.0));

    // 输出会话在 t=0 的基线。
    MetricInputs out = captureInputs(1.2, 36, 10.0);
    out.outputActive = true;
    out.audioRequested = true;
    out.outputIsRtmp = false;
    tracker.sample(out);
    CHECK_EQ(tracker.view(QStringLiteral("bitrate")).value, QStringLiteral("—"));
    CHECK_EQ(tracker.view(QStringLiteral("duration")).value, QStringLiteral("00:00"));
    CHECK_EQ(tracker.view(QStringLiteral("bitrate")).subtitle, QStringLiteral("本地 FLV · 写出 0 包"));

    // 第一个真实输出秒：300,000 负载字节 -> 2400 kbps。
    out = captureInputs(2.2, 66, 10.0);
    out.outputActive = true;
    out.audioRequested = true;
    out.audioActive = true;
    out.audioLevel = 0.1; // 对应 -20 dBFS（峰值 0.1）
    out.outputElapsed = 1.0;
    out.framesEncoded = 30;
    out.packetsWritten = 30;
    out.bytesWritten = 300000;
    out.audioFramesEncoded = 47;
    out.audioPacketsWritten = 47;
    tracker.sample(out);

    MetricView bitrate = tracker.view(QStringLiteral("bitrate"));
    CHECK_EQ(bitrate.value, QStringLiteral("2.40"));
    CHECK_EQ(bitrate.unit, QStringLiteral("Mbps"));
    CHECK_EQ(bitrate.subtitle, QStringLiteral("本地 FLV · 写出 30 包"));
    CHECK_EQ(bitrate.tag, QStringLiteral("目标 ≈2.6 Mbps"));
    CHECK(bitrate.hasGuide);
    CHECK_NEAR(bitrate.guide, 2628.0, 1e-9);
    CHECK_NEAR(bitrate.samples.last(), 2400.0, 1e-9);

    MetricView duration = tracker.view(QStringLiteral("duration"));
    CHECK_EQ(duration.value, QStringLiteral("00:01"));
    CHECK_EQ(duration.tag, QStringLiteral("本地 FLV"));
    CHECK_EQ(duration.subtitle, QStringLiteral("编码 30 帧 · 0.30 MB"));
    CHECK_EQ(tracker.view(QStringLiteral("encoded")).value, QStringLiteral("30"));
    CHECK_EQ(tracker.view(QStringLiteral("encoded")).subtitle, QStringLiteral("写出 30 包 · 时间轴钳制 0"));

    MetricView audio = tracker.view(QStringLiteral("audio"));
    CHECK_EQ(audio.value, QStringLiteral("-20.0"));
    CHECK_EQ(audio.unit, QStringLiteral("dBFS"));
    CHECK_EQ(audio.subtitle, QStringLiteral("峰值 · 采集中 · AAC 128k · 音频丢 0"));
    CHECK(audio.fixedRange);
    CHECK_NEAR(audio.fixedMin, -60.0, 1e-9);
    CHECK_NEAR(audio.fixedMax, 0.0, 1e-9);
    CHECK_NEAR(audio.samples.last(), -20.0, 1e-6);

    // 第二个输出秒：再多 300,000 字节、30 帧，音频 -40 dBFS，
    // 丢 3 帧（raw 1 + packet 2）。
    out = captureInputs(3.2, 96, 10.0);
    out.outputActive = true;
    out.audioRequested = true;
    out.audioActive = true;
    out.audioLevel = 0.01;
    out.outputElapsed = 2.0;
    out.framesEncoded = 60;
    out.packetsWritten = 60;
    out.bytesWritten = 600000;
    out.rawDropped = 1;
    out.packetsDropped = 2;
    out.timelineClamps = 1;
    out.audioFramesEncoded = 94;
    out.audioPacketsWritten = 94;
    tracker.sample(out);

    bitrate = tracker.view(QStringLiteral("bitrate"));
    CHECK_EQ(bitrate.value, QStringLiteral("2.40")); // 2400 与 2400 的 EMA
    CHECK_EQ(bitrate.subtitle, QStringLiteral("本地 FLV · 写出 60 包"));
    CHECK_EQ(tracker.view(QStringLiteral("duration")).value, QStringLiteral("00:02"));
    CHECK_EQ(tracker.view(QStringLiteral("encoded")).value, QStringLiteral("60"));
    CHECK_EQ(tracker.view(QStringLiteral("encoded")).subtitle, QStringLiteral("写出 60 包 · 时间轴钳制 1"));
    CHECK_EQ(tracker.view(QStringLiteral("audio")).value, QStringLiteral("-40.0"));
    MetricView drops = tracker.view(QStringLiteral("drops"));
    CHECK_EQ(drops.value, QStringLiteral("3"));
    CHECK_EQ(drops.subtitle, QStringLiteral("raw 1 · pkt 2 · pcm 0 · 失败 0"));
    CHECK(drops.warning);

    // 结束会话：输出类卡片保留最终数值并标 "上次"。
    MetricInputs finished = out;
    tracker.noteOutputFinished(finished);
    bitrate = tracker.view(QStringLiteral("bitrate"));
    CHECK_EQ(bitrate.value, QStringLiteral("2.40"));
    CHECK_EQ(bitrate.subtitle, QStringLiteral("上次 · 本地 FLV · 写出 60 包"));
    duration = tracker.view(QStringLiteral("duration"));
    CHECK_EQ(duration.value, QStringLiteral("00:02"));
    CHECK_EQ(duration.subtitle, QStringLiteral("上次 · 编码 60 帧 · 0.60 MB"));
    drops = tracker.view(QStringLiteral("drops"));
    CHECK_EQ(drops.value, QStringLiteral("3"));
    CHECK_EQ(drops.subtitle, QStringLiteral("上次 · raw 1 · pkt 2 · pcm 0 · 失败 0"));
    CHECK_EQ(tracker.view(QStringLiteral("audio")).value, QStringLiteral("-40.0"));
    CHECK_EQ(tracker.view(QStringLiteral("audio")).subtitle, QStringLiteral("上次 · 采集中 · AAC 128k · 音频丢 0"));
    CHECK(tracker.hasOutputSession());
    // 输出会话结束不影响采集类卡片。
    CHECK_EQ(tracker.view(QStringLiteral("fps")).value, QStringLiteral("30.00"));

    // RTMP 会话结束后仍保留 RTMP 标签。
    MetricInputs rtmp;
    rtmp.targetFps = 30;
    rtmp.outputActive = true;
    rtmp.outputIsRtmp = true;
    rtmp.audioRequested = false;
    rtmp.outputElapsed = 2.0;
    rtmp.framesEncoded = 60;
    rtmp.packetsWritten = 60;
    rtmp.bytesWritten = 1200000;
    tracker.sample(rtmp);
    tracker.noteOutputFinished(rtmp);
    CHECK_EQ(tracker.view(QStringLiteral("duration")).tag, QStringLiteral("RTMP 推流"));
    CHECK_EQ(tracker.view(QStringLiteral("duration")).subtitle, QStringLiteral("上次 · 编码 60 帧 · 1.20 MB"));
    CHECK_EQ(tracker.view(QStringLiteral("bitrate")).subtitle, QStringLiteral("上次 · RTMP 推流 · 写出 60 包"));
    CHECK_EQ(tracker.view(QStringLiteral("bitrate")).tag, QStringLiteral("目标 ≈2.5 Mbps"));
    CHECK_EQ(tracker.view(QStringLiteral("audio")).subtitle, QStringLiteral("上次 · 麦克风已关闭 · 仅视频"));

    // 新的预览会清除保留的输出会话。
    MetricInputs ctx;
    ctx.targetFps = 30;
    tracker.reset(ctx);
    CHECK(!tracker.hasOutputSession());
    CHECK_EQ(tracker.view(QStringLiteral("duration")).subtitle, QStringLiteral("未开始输出"));
    CHECK_EQ(tracker.view(QStringLiteral("audio")).subtitle, QStringLiteral("未开始输出 · 麦克风已关闭"));
}

void testAudioFailureAndMicOff()
{
    MetricsTracker tracker;
    MetricInputs in;
    in.targetFps = 30;
    tracker.reset(in);

    MetricInputs out;
    out.targetFps = 30;
    out.outputActive = true;
    out.audioRequested = true;
    out.audioActive = false;
    out.audioError = QStringLiteral("No audio input device");
    out.outputElapsed = 1.0;
    out.framesEncoded = 30;
    out.packetsWritten = 30;
    out.bytesWritten = 300000;
    tracker.sample(out);
    MetricView audio = tracker.view(QStringLiteral("audio"));
    CHECK_EQ(audio.value, QStringLiteral("—"));
    CHECK_EQ(audio.subtitle, QStringLiteral("麦克风不可用 · 仅视频"));
    CHECK(audio.warning);
    CHECK_EQ(audio.tooltip, QStringLiteral("No audio input device"));
    // 音频未激活时，目标码率中不计入音频。
    CHECK_EQ(tracker.view(QStringLiteral("bitrate")).tag, QStringLiteral("目标 ≈2.5 Mbps"));
    CHECK_EQ(tracker.view(QStringLiteral("bitrate")).subtitle, QStringLiteral("本地 FLV · 写出 30 包"));

    tracker.noteOutputFinished(out);
    audio = tracker.view(QStringLiteral("audio"));
    CHECK_EQ(audio.subtitle, QStringLiteral("上次 · 麦克风不可用 · 仅视频"));
    CHECK(audio.warning);
    CHECK_EQ(audio.tooltip, QStringLiteral("No audio input device"));

    // 新会话关闭麦克风。
    MetricsTracker offTracker;
    MetricInputs ctx;
    ctx.targetFps = 30;
    ctx.audioRequested = false;
    offTracker.reset(ctx);
    CHECK_EQ(offTracker.view(QStringLiteral("audio")).subtitle, QStringLiteral("未开始输出 · 麦克风已关闭"));
    MetricInputs offOut = ctx;
    offOut.outputActive = true;
    offOut.audioRequested = false;
    offOut.audioActive = false;
    offOut.outputElapsed = 1.0;
    offOut.framesEncoded = 30;
    offOut.packetsWritten = 30;
    offOut.bytesWritten = 300000;
    offTracker.sample(offOut);
    CHECK_EQ(offTracker.view(QStringLiteral("audio")).subtitle, QStringLiteral("麦克风已关闭 · 仅视频"));
    CHECK_EQ(offTracker.view(QStringLiteral("bitrate")).tag, QStringLiteral("目标 ≈2.5 Mbps"));
    CHECK_EQ(offTracker.view(QStringLiteral("bitrate")).subtitle, QStringLiteral("本地 FLV · 写出 30 包"));
}

void testFormattingAndEmptyStates()
{
    CHECK_EQ(formatPeakDb(0.0), QStringLiteral("-60.0"));
    CHECK_EQ(formatPeakDb(1e-6), QStringLiteral("-60.0"));
    CHECK_EQ(formatPeakDb(0.1), QStringLiteral("-20.0"));
    CHECK_EQ(formatPeakDb(1.0), QStringLiteral("0.0"));

    MetricsTracker tracker;
    MetricInputs ctx;
    ctx.targetFps = 120;
    ctx.outputIsRtmp = true;
    tracker.reset(ctx);
    CHECK_EQ(tracker.view(QStringLiteral("fps")).value, QStringLiteral("—"));
    CHECK_EQ(tracker.view(QStringLiteral("fps")).subtitle, QStringLiteral("未开始预览"));
    CHECK_EQ(tracker.view(QStringLiteral("capture")).tag, QStringLiteral("预算 8 ms"));
    CHECK_EQ(tracker.view(QStringLiteral("capture")).subtitle, QStringLiteral("未开始预览"));
    CHECK_EQ(tracker.view(QStringLiteral("bitrate")).value, QStringLiteral("—"));
    CHECK_EQ(tracker.view(QStringLiteral("bitrate")).subtitle, QStringLiteral("未开始输出"));
    CHECK_EQ(tracker.view(QStringLiteral("bitrate")).tag, QStringLiteral("目标 ≈2.5 Mbps"));
    CHECK_EQ(tracker.view(QStringLiteral("duration")).tag, QStringLiteral("RTMP 推流"));
    CHECK_EQ(tracker.view(QStringLiteral("duration")).subtitle, QStringLiteral("未开始输出"));
    CHECK_EQ(tracker.view(QStringLiteral("drops")).subtitle, QStringLiteral("未开始预览"));
    CHECK_EQ(tracker.view(QStringLiteral("encoded")).value, QStringLiteral("—"));
    CHECK_EQ(tracker.view(QStringLiteral("captured")).value, QStringLiteral("—"));
    CHECK_EQ(tracker.view(QStringLiteral("failures")).value, QStringLiteral("—"));
    CHECK_EQ(tracker.view(QStringLiteral("resolution")).value, QStringLiteral("—"));
    CHECK_EQ(tracker.view(QStringLiteral("target")).value, QStringLiteral("120"));
    CHECK_EQ(tracker.view(QStringLiteral("audio")).subtitle, QStringLiteral("未开始输出 · 麦克风已关闭"));

    // updateContext 只更新提示，不改动历史或上次会话。
    ctx.audioRequested = true;
    tracker.updateContext(ctx);
    CHECK_EQ(tracker.view(QStringLiteral("bitrate")).tag, QStringLiteral("目标 ≈2.6 Mbps"));
    CHECK_EQ(tracker.view(QStringLiteral("audio")).subtitle, QStringLiteral("未开始输出 · 麦克风已开启"));
    ctx.audioRequested = false;
    tracker.updateContext(ctx);
    CHECK_EQ(tracker.view(QStringLiteral("bitrate")).tag, QStringLiteral("目标 ≈2.5 Mbps"));
    CHECK_EQ(tracker.view(QStringLiteral("audio")).subtitle, QStringLiteral("未开始输出 · 麦克风已关闭"));
}

} // 匿名命名空间

int main()
{
    testCatalogAndOrdering();
    testOrderingPersistence();
    testCaptureSampling();
    testOutputSamplingAndRetention();
    testAudioFailureAndMicOff();
    testFormattingAndEmptyStates();

    if (g_failures == 0) {
        std::printf("metrics tests: all checks passed\n");
        return 0;
    }
    std::printf("metrics tests: %d check(s) failed\n", g_failures);
    return 1;
}
