#pragma once

#include "capturetypes.h"
#include "outputhistory.h"
#include "ui/metrics.h"

#include <QElapsedTimer>
#include <QHash>
#include <QMainWindow>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <memory>

class QCloseEvent;
class QEvent;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QScreen;
class QStackedWidget;
class QVBoxLayout;
class QWidget;

namespace labbeam {

class FramePipelineHub;
class LatestFrameSlot;
class PreviewWidget;
class RegionSelector;
class ScreenCapturer;
class MediaPipeline;
struct MediaPipelineStats;

namespace ui {
class AboutPage;
class AppTabBar;
class AppTitleBar;
class CapturePage;
class ElidedLabel;
class FluentComboBox;
class InfoBar;
class LevelMeter;
class LogsPage;
class MetricCard;
class OutputsPage;
class PerformancePage;
class StatusPill;
class ToggleSwitch;
} // 命名空间 ui

// 从命令行解析出的初始状态。region 使用物理像素。
struct StartOptions {
    int fps = 30;
    bool hasRegion = false;
    QRect region;
    bool autoStart = true;
    QString recordPath; // 可选的预填本地 FLV 路径（--record）
    bool noActivate = false; // 显示窗口但不抢前台焦点（--no-activate）
    bool audioEnabled = true; // --no-audio 关闭麦克风采集
};

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(const StartOptions& options, QWidget* parent = nullptr);
    ~MainWindow() override;

    // 启用或禁用 RTMP 输出目标（阶段 1C 能力开关）。
    // 阶段徽标和窗口标题跟随该标记；为 false 时 RTMP 分段和
    // 房间/URL 输入框禁用。RTMP 默认启用；后端能力变化时
    // Lead 可以继续调用此方法。
    void setRtmpAvailable(bool available);
    bool isRtmpAvailable() const { return rtmpAvailable_; }

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;

private slots:
    void togglePreview();
    void startPreview();
    void stopPreview();
    void onRegionRadioClicked();
    void onRegionSelected(const QRect& localLogicalRect);
    void onRegionSelectionCanceled();
    void onBrowseRecordPath();
    void toggleRecording();
    void pullPreviewFrame();
    void refreshStats();
    void logStats();

private:
    // --- 构造 -------------------------------------------------------------
    void buildUi();
    ui::AppTitleBar* buildTitleBar(QWidget* parent);
    QFrame* buildPreviewCard(QWidget* parent);
    QFrame* buildScreenCard(QWidget* parent);
    QFrame* buildOutputCard(QWidget* parent);
    QFrame* buildControlCard(QWidget* parent);
    QWidget* buildRail(QWidget* parent);
    void wireSignals();

    // --- 既有行为（尽量保持不变）------------------------------------------
    void applyInitialOptions(const StartOptions& options);
    void applyRunningState(bool running);
    void beginRegionSelection();
    void updateRegionLabel();
    void updateStats(const CaptureStats& stats);
    void startRecording();
    void stopRecording(bool dueToPreviewStop);
    void updateRecordingUi();
    void updateRecordingStatus();
    QString defaultRecordingPath() const;
    QRect currentPhysicalRegion() const;
    QRect toPhysicalRegion(const QRect& localLogicalRect) const;
    int currentFps() const;
    void showError(const QString& title, const QString& message);

    // --- 重构后的 UI 辅助方法 ---------------------------------------------
    void updatePreviewMeta();
    void updateRegionControlsEnabled();
    void updateOutputTargetsEnabled();
    void updateMicUi();
    void updateRtmpResolved();
    void updateAudioMeter();
    void updateStageBadge();
    bool isRtmpMode() const;
    QString resolveRtmpUrl(const QString& roomOrUrl) const;

    // --- 阶段 1D：页面壳、页脚与输出历史 --------------------------------
    void updateFooter();
    void updatePerformanceSnapshot();
    void syncActiveOutputSession();
    bool saveOutputHistory();

    // --- 指标卡与性能页快照 ------------------------------------------------
    void refreshMetricCards();

    // --- 指标采样 ---------------------------------------------------------
    ui::MetricInputs buildMetricInputs(const CaptureStats& capture,
                                       const MediaPipelineStats* pipeline,
                                       bool outputActive) const;
    void sampleMetricsNow();
    void resetMetricsIdle();
    void finishCaptureMetrics(const CaptureStats& finalStats);

    QScreen* screen_ = nullptr;
    QRect physicalFull_;
    qreal dpr_ = 1.0;

    // 标题栏（自绘无边框窗口的顶部栏：品牌/阶段/状态 + 窗口控制按钮）。
    ui::AppTitleBar* titleBar_ = nullptr;
    ui::StatusPill* stageBadge_ = nullptr;
    ui::StatusPill* globalLiveBadge_ = nullptr;
    ui::StatusPill* globalRecBadge_ = nullptr;
    QPushButton* stopOutputButton_ = nullptr;

    // 页面壳：页面标签、堆叠页面与五个页面。
    ui::AppTabBar* tabBar_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    ui::CapturePage* capturePage_ = nullptr;
    ui::PerformancePage* performancePage_ = nullptr;
    ui::OutputsPage* outputsPage_ = nullptr;
    ui::LogsPage* logsPage_ = nullptr;
    ui::AboutPage* aboutPage_ = nullptr;

    // 错误条。
    ui::InfoBar* infoBar_ = nullptr;

    // 概览指标带。
    QWidget* metricsBand_ = nullptr;
    QHash<QString, ui::MetricCard*> metricCards_;

    // 预览卡。
    PreviewWidget* preview_ = nullptr;
    ui::StatusPill* liveBadge_ = nullptr;
    ui::StatusPill* recBadge_ = nullptr;
    QLabel* sourceChip_ = nullptr;
    QLabel* sizeChip_ = nullptr;
    QLabel* fpsChip_ = nullptr;

    // 采集控件（画面卡）。
    QRadioButton* fullScreenRadio_ = nullptr;
    QRadioButton* regionRadio_ = nullptr;
    ui::ElidedLabel* regionLabel_ = nullptr;
    ui::FluentComboBox* fpsCombo_ = nullptr;

    // 输出卡。
    QRadioButton* outputLocalRadio_ = nullptr;
    QRadioButton* outputRtmpRadio_ = nullptr;
    QLabel* rtmpTag_ = nullptr;
    QStackedWidget* outputStack_ = nullptr;
    QWidget* localOutputPage_ = nullptr;
    QWidget* rtmpOutputPage_ = nullptr;
    QLineEdit* recordPathEdit_ = nullptr;
    QPushButton* browseButton_ = nullptr;
    QLineEdit* rtmpTargetEdit_ = nullptr;
    ui::ElidedLabel* rtmpResolvedLabel_ = nullptr;
    ui::ToggleSwitch* micSwitch_ = nullptr;
    ui::ElidedLabel* micStatusLabel_ = nullptr;
    ui::LevelMeter* audioMeter_ = nullptr;

    // 控制卡（固定在右栏底部）。
    QPushButton* startStopButton_ = nullptr;
    QPushButton* recordButton_ = nullptr;
    QLabel* recordStatus_ = nullptr;

    // 页脚。
    ui::ElidedLabel* logPathLabel_ = nullptr;
    QLabel* footerVersion_ = nullptr;
    QLabel* footerTarget_ = nullptr;
    QLabel* footerSpec_ = nullptr;
    QLabel* footerSample_ = nullptr;

    // 输出历史（真实会话记录；MainWindow 负责 begin/update/finish/save）。
    OutputHistoryStore outputHistory_;
    QString activeOutputSessionId_;
    OutputSession activeOutputSession_;

    RegionSelector* regionSelector_ = nullptr;
    std::shared_ptr<LatestFrameSlot> previewSlot_;
    std::shared_ptr<FramePipelineHub> pipelineHub_;
    std::shared_ptr<MediaPipeline> activePipeline_;
    bool audioEnabled_ = true;
    bool rtmpAvailable_ = false;
    std::unique_ptr<ScreenCapturer> capturer_;
    QTimer previewTimer_;
    QTimer statsTimer_;
    QTimer logTimer_;

    QRect regionPhysical_; // 选定区域（物理像素）；未选择前为空
    bool running_ = false;
    bool revertToFullscreenOnCancel_ = false;
    bool regionWasSelectedBeforeClick_ = false; // 点击「选定区域」前是否已处于区域模式
    bool resumePreviewAfterRegionSelection_ = false; // 打开选区前预览是否在运行

    // 指标采样状态（1 Hz，复用现有的 200 ms 状态定时器）。
    ui::MetricsTracker metrics_;
    QElapsedTimer metricSampleClock_;
    CaptureStats shownStats_;
    double audioMeterLevel_ = 0.0;
    bool audioMeterActive_ = false;
    int audioMeterTick_ = 0;
};

} // 命名空间 labbeam
