#pragma once

#include "capturetypes.h"

#include <QMainWindow>
#include <QString>
#include <QTimer>

#include <memory>

class QCloseEvent;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QScreen;

namespace labbeam {

class FramePipelineHub;
class LatestFrameSlot;
class PreviewWidget;
class RegionSelector;
class ScreenCapturer;
class MediaPipeline;

// Initial state parsed from the command line. Region is in physical pixels.
struct StartOptions {
    int fps = 30;
    bool hasRegion = false;
    QRect region;
    bool autoStart = true;
    QString recordPath; // optional pre-filled local FLV path (--record)
    bool noActivate = false; // show without stealing foreground focus (--no-activate)
    bool audioEnabled = true; // --no-audio disables microphone capture
};

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(const StartOptions& options, QWidget* parent = nullptr);
    ~MainWindow() override;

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
    void buildUi();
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

    QScreen* screen_ = nullptr;
    QRect physicalFull_;
    qreal dpr_ = 1.0;

    QRadioButton* fullScreenRadio_ = nullptr;
    QRadioButton* regionRadio_ = nullptr;
    QPushButton* selectRegionButton_ = nullptr;
    QLabel* regionLabel_ = nullptr;
    QComboBox* fpsCombo_ = nullptr;
    QPushButton* startStopButton_ = nullptr;
    QLineEdit* recordPathEdit_ = nullptr;
    QPushButton* browseButton_ = nullptr;
    QPushButton* recordButton_ = nullptr;
    QLabel* recordStatus_ = nullptr;
    PreviewWidget* preview_ = nullptr;

    QLabel* liveBadge_ = nullptr;
    QLabel* statusValue_ = nullptr;
    QLabel* targetValue_ = nullptr;
    QLabel* measuredValue_ = nullptr;
    QLabel* captureValue_ = nullptr;
    QLabel* framesValue_ = nullptr;
    QLabel* failuresValue_ = nullptr;
    QLabel* sizeValue_ = nullptr;
    QLabel* logPathLabel_ = nullptr;

    RegionSelector* regionSelector_ = nullptr;
    std::shared_ptr<LatestFrameSlot> previewSlot_;
    std::shared_ptr<FramePipelineHub> pipelineHub_;
    std::shared_ptr<MediaPipeline> activePipeline_;
    bool audioEnabled_ = true;
    std::unique_ptr<ScreenCapturer> capturer_;
    QTimer previewTimer_;
    QTimer statsTimer_;
    QTimer logTimer_;

    QRect regionPhysical_; // selected region in physical pixels; empty until chosen
    bool running_ = false;
    bool revertToFullscreenOnCancel_ = false;
};

} // namespace labbeam
