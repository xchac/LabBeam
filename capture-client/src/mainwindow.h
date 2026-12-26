#pragma once

#include "capturetypes.h"

#include <QMainWindow>
#include <QTimer>

#include <memory>

class QCloseEvent;
class QLabel;
class QPushButton;
class QRadioButton;
class QScreen;
class QSpinBox;

namespace labbeam {

class LatestFrameSlot;
class PreviewWidget;
class RegionSelector;
class ScreenCapturer;

// Initial state parsed from the command line. Region is in physical pixels.
struct StartOptions {
    int fps = 30;
    bool hasRegion = false;
    QRect region;
    bool autoStart = true;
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
    void pullPreviewFrame();
    void refreshStats();
    void logStats();

private:
    void buildUi();
    void applyInitialOptions(const StartOptions& options);
    void applyRunningState(bool running);
    void beginRegionSelection();
    void updateRegionLabel();
    QRect currentPhysicalRegion() const;
    QRect toPhysicalRegion(const QRect& localLogicalRect) const;
    QString formatStats(const CaptureStats& stats) const;
    void showError(const QString& title, const QString& message);

    QScreen* screen_ = nullptr;
    QRect physicalFull_;
    qreal dpr_ = 1.0;

    QRadioButton* fullScreenRadio_ = nullptr;
    QRadioButton* regionRadio_ = nullptr;
    QPushButton* selectRegionButton_ = nullptr;
    QLabel* regionLabel_ = nullptr;
    QSpinBox* fpsSpin_ = nullptr;
    QPushButton* startStopButton_ = nullptr;
    PreviewWidget* preview_ = nullptr;
    QLabel* statsLabel_ = nullptr;
    QLabel* logPathLabel_ = nullptr;

    RegionSelector* regionSelector_ = nullptr;
    std::shared_ptr<LatestFrameSlot> previewSlot_;
    std::unique_ptr<ScreenCapturer> capturer_;
    QTimer previewTimer_;
    QTimer statsTimer_;
    QTimer logTimer_;

    QRect regionPhysical_; // selected region in physical pixels; empty until chosen
    bool running_ = false;
    bool revertToFullscreenOnCancel_ = false;
};

} // namespace labbeam
