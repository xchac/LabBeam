#pragma once

#include "capturetypes.h"
#include "ui/metrics.h"

#include <QElapsedTimer>
#include <QHash>
#include <QMainWindow>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <memory>

class QCloseEvent;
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
class CardPickerPopover;
class ElidedLabel;
class FluentComboBox;
class InfoBar;
class LevelMeter;
class MetricCard;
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

private slots:
    void togglePreview();
    void startPreview();
    void stopPreview();
    void onSelectRegionRequested();
    void onRegionSelected(const QRect& localLogicalRect);
    void onRegionSelectionCanceled();
    void onRegionRadioToggled(bool checked);
    void onBrowseRecordPath();
    void toggleRecording();
    void pullPreviewFrame();
    void refreshStats();
    void logStats();

private:
    // --- 构造 -------------------------------------------------------------
    void buildUi();
    QWidget* buildTopBar(QWidget* parent);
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
    void updateOutputTargetsEnabled();
    void updateMicUi();
    void updateRtmpResolved();
    void updateAudioMeter();
    void updateStageBadge();
    bool isRtmpMode() const;
    QString resolveRtmpUrl(const QString& roomOrUrl) const;

    // --- 指标卡 -----------------------------------------------------------
    ui::MetricCard* ensureMetricCard(const QString& id);
    void rebuildMetricCards();
    void refreshMetricCards();
    void openCardPicker();
    void applyCardSelection(const QStringList& ids);
    void onCardSelectionChanged(const QStringList& ids);
    void onCardResetRequested();
    void loadCardSelection();
    void saveCardSelection();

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

    // 顶栏。
    QWidget* topBar_ = nullptr;
    ui::StatusPill* stageBadge_ = nullptr;
    QPushButton* cardPickerButton_ = nullptr;

    // 错误条。
    ui::InfoBar* infoBar_ = nullptr;

    // 概览指标带。
    QWidget* metricsBand_ = nullptr;
    QVBoxLayout* metricRowsLayout_ = nullptr;
    QHash<QString, ui::MetricCard*> metricCards_;
    QStringList selectedCardIds_;
    ui::CardPickerPopover* cardPicker_ = nullptr;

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
    QPushButton* selectRegionButton_ = nullptr;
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

    // 指标采样状态（1 Hz，复用现有的 200 ms 状态定时器）。
    ui::MetricsTracker metrics_;
    QElapsedTimer metricSampleClock_;
    CaptureStats shownStats_;
    double audioMeterLevel_ = 0.0;
    bool audioMeterActive_ = false;
    int audioMeterTick_ = 0;
};

} // 命名空间 labbeam
