#include "mainwindow.h"

#include "latestframeslot.h"
#include "logging.h"
#include "previewwidget.h"
#include "regionselector.h"
#include "screencapturer.h"

#include <QCloseEvent>
#include <QDebug>
#include <QFontDatabase>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QStyle>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

namespace labbeam {
namespace {

constexpr int kMinRegionSize = 16;

const char* kStyleSheet = R"(
QMainWindow, QWidget#centralWidget {
    background: #eef2f7;
}
QLabel#titleLabel {
    color: #0f172a;
    font-size: 20px;
    font-weight: 700;
}
QLabel#subtitleLabel {
    color: #64748b;
    font-size: 11px;
}
QGroupBox {
    background: #ffffff;
    border: 1px solid #dbe3ee;
    border-radius: 10px;
    margin-top: 12px;
    padding-top: 6px;
    font-weight: 600;
    color: #1e293b;
}
QGroupBox::title {
    subcontrol-origin: margin;
    subcontrol-position: top left;
    left: 14px;
    padding: 0 6px;
    background: #eef2f7;
    color: #334155;
}
QRadioButton, QGroupBox QLabel {
    color: #334155;
    font-weight: 400;
}
QLabel#regionLabel {
    color: #475569;
    padding-left: 4px;
}
QLabel#statsLabel {
    color: #334155;
    background: #f8fafc;
    border: 1px solid #e2e8f0;
    border-radius: 6px;
    padding: 7px 10px;
    font-weight: 400;
}
QPushButton {
    background: #ffffff;
    border: 1px solid #cbd5e1;
    border-radius: 7px;
    padding: 6px 12px;
    color: #334155;
    min-height: 22px;
}
QPushButton:hover {
    background: #f8fafc;
    border-color: #94a3b8;
}
QPushButton:pressed {
    background: #e2e8f0;
}
QPushButton:disabled {
    color: #94a3b8;
    background: #f1f5f9;
    border-color: #e2e8f0;
}
QPushButton#primaryButton {
    background: #1f6feb;
    color: #ffffff;
    border: none;
    border-radius: 7px;
    padding: 7px 16px;
    font-weight: 600;
    min-height: 22px;
}
QPushButton#primaryButton:hover {
    background: #1a5fd0;
}
QPushButton#primaryButton:pressed {
    background: #164eab;
}
QPushButton#primaryButton:disabled {
    background: #9bb8e8;
}
QSpinBox {
    background: #ffffff;
    border: 1px solid #cbd5e1;
    border-radius: 6px;
    padding: 4px 6px;
    color: #334155;
    min-height: 24px;
}
QSpinBox:disabled {
    background: #f1f5f9;
    color: #94a3b8;
}
QStatusBar {
    background: #eef2f7;
    color: #64748b;
}
QLabel#logPathLabel {
    color: #64748b;
    padding-left: 6px;
    font-size: 11px;
}
)";

} // namespace

MainWindow::MainWindow(const StartOptions& options, QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("LabBeam 采集预览（阶段 1A）"));

    screen_ = QGuiApplication::primaryScreen();
    dpr_ = screen_ ? screen_->devicePixelRatio() : 1.0;
    physicalFull_ = primaryScreenPhysicalRect();
    if (physicalFull_.isEmpty() && screen_) {
        physicalFull_ = QRect(0, 0,
                              qRound(screen_->geometry().width() * dpr_),
                              qRound(screen_->geometry().height() * dpr_));
    }

    previewSlot_ = std::make_shared<LatestFrameSlot>();
    capturer_ = std::make_unique<ScreenCapturer>();

    buildUi();

    regionSelector_ = new RegionSelector(screen_, this);
    connect(regionSelector_, &RegionSelector::regionSelected, this, &MainWindow::onRegionSelected);
    connect(regionSelector_, &RegionSelector::selectionCanceled, this, &MainWindow::onRegionSelectionCanceled);

    connect(&previewTimer_, &QTimer::timeout, this, &MainWindow::pullPreviewFrame);
    connect(&statsTimer_, &QTimer::timeout, this, &MainWindow::refreshStats);
    connect(&logTimer_, &QTimer::timeout, this, &MainWindow::logStats);
    previewTimer_.setInterval(16);
    statsTimer_.setInterval(200);
    logTimer_.setInterval(1000);

    applyInitialOptions(options);
    refreshStats();

    qInfo().noquote() << QStringLiteral("LabBeamCapture %1 starting; physicalScreen=%2x%3 logicalScreen=%4x%5 dpr=%6 log=%7")
                             .arg(QStringLiteral(LABBEAM_VERSION))
                             .arg(physicalFull_.width())
                             .arg(physicalFull_.height())
                             .arg(screen_ ? screen_->geometry().width() : 0)
                             .arg(screen_ ? screen_->geometry().height() : 0)
                             .arg(dpr_)
                             .arg(logFilePath());

    if (options.autoStart) {
        QTimer::singleShot(350, this, [this]() {
            if (!regionSelector_->isVisible()) {
                startPreview();
            }
        });
    }
}

MainWindow::~MainWindow()
{
    if (capturer_) {
        capturer_->stop();
    }
    previewTimer_.stop();
    statsTimer_.stop();
    logTimer_.stop();
}

void MainWindow::buildUi()
{
    auto* central = new QWidget(this);
    central->setObjectName(QStringLiteral("centralWidget"));

    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(18, 14, 18, 10);
    root->setSpacing(10);

    auto* titleLabel = new QLabel(QStringLiteral("LabBeam · 屏幕采集预览"), central);
    titleLabel->setObjectName(QStringLiteral("titleLabel"));
    auto* subtitleLabel = new QLabel(
        QStringLiteral("阶段 1A  ·  自研 Win32 GDI 采集线程  ·  最新帧槽预览  ·  H.264/AAC 编码与 RTMP 推流将在下一阶段接入"),
        central);
    subtitleLabel->setObjectName(QStringLiteral("subtitleLabel"));

    auto* header = new QVBoxLayout();
    header->setSpacing(2);
    header->addWidget(titleLabel);
    header->addWidget(subtitleLabel);
    root->addLayout(header);

    auto* settingsGroup = new QGroupBox(QStringLiteral("采集设置"), central);
    auto* controls = new QHBoxLayout(settingsGroup);
    controls->setContentsMargins(14, 20, 14, 12);
    controls->setSpacing(10);

    auto* sourceLabel = new QLabel(QStringLiteral("采集范围"), settingsGroup);
    fullScreenRadio_ = new QRadioButton(QStringLiteral("主屏全屏"), settingsGroup);
    fullScreenRadio_->setChecked(true);
    fullScreenRadio_->setToolTip(QStringLiteral("采集主屏全部像素（物理分辨率）"));
    regionRadio_ = new QRadioButton(QStringLiteral("选定区域"), settingsGroup);
    regionRadio_->setToolTip(QStringLiteral("在主屏上拖拽框选一个区域"));
    selectRegionButton_ = new QPushButton(QStringLiteral("框选区域…"), settingsGroup);
    selectRegionButton_->setToolTip(QStringLiteral("暂时停止预览并打开区域选择遮罩（Esc 取消）"));
    regionLabel_ = new QLabel(settingsGroup);
    regionLabel_->setObjectName(QStringLiteral("regionLabel"));
    regionLabel_->setMinimumWidth(210);

    auto* fpsLabel = new QLabel(QStringLiteral("目标帧率"), settingsGroup);
    fpsSpin_ = new QSpinBox(settingsGroup);
    fpsSpin_->setRange(1, 60);
    fpsSpin_->setValue(30);
    fpsSpin_->setSuffix(QStringLiteral(" fps"));
    fpsSpin_->setFixedWidth(92);
    fpsSpin_->setToolTip(QStringLiteral("采集节拍的目标帧率；实际帧率以统计栏/日志为准"));

    startStopButton_ = new QPushButton(QStringLiteral("开始预览"), settingsGroup);
    startStopButton_->setObjectName(QStringLiteral("primaryButton"));
    startStopButton_->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    startStopButton_->setIconSize(QSize(16, 16));
    startStopButton_->setMinimumWidth(126);
    startStopButton_->setCursor(Qt::PointingHandCursor);
    startStopButton_->setToolTip(QStringLiteral("开始或停止本地预览"));

    controls->addWidget(sourceLabel);
    controls->addWidget(fullScreenRadio_);
    controls->addWidget(regionRadio_);
    controls->addWidget(selectRegionButton_);
    controls->addWidget(regionLabel_);
    controls->addStretch(1);
    controls->addWidget(fpsLabel);
    controls->addWidget(fpsSpin_);
    controls->addSpacing(6);
    controls->addWidget(startStopButton_);

    auto* previewGroup = new QGroupBox(QStringLiteral("实时预览"), central);
    auto* previewLayout = new QVBoxLayout(previewGroup);
    previewLayout->setContentsMargins(14, 20, 14, 14);
    previewLayout->setSpacing(10);

    preview_ = new PreviewWidget(previewGroup);
    previewLayout->addWidget(preview_, 1);

    statsLabel_ = new QLabel(previewGroup);
    statsLabel_->setObjectName(QStringLiteral("statsLabel"));
    statsLabel_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    statsLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statsLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    previewLayout->addWidget(statsLabel_);

    root->addWidget(settingsGroup);
    root->addWidget(previewGroup, 1);
    setCentralWidget(central);

    connect(startStopButton_, &QPushButton::clicked, this, &MainWindow::togglePreview);
    connect(selectRegionButton_, &QPushButton::clicked, this, &MainWindow::onSelectRegionRequested);
    connect(regionRadio_, &QRadioButton::toggled, this, &MainWindow::onRegionRadioToggled);
    connect(fullScreenRadio_, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked) {
            updateRegionLabel();
        }
    });
    connect(fpsSpin_, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) {
        if (!running_) {
            refreshStats();
        }
    });

    setStyleSheet(QString::fromUtf8(kStyleSheet));

    logPathLabel_ = new QLabel(this);
    logPathLabel_->setObjectName(QStringLiteral("logPathLabel"));
    logPathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    const QString path = logFilePath();
    logPathLabel_->setText(path.isEmpty() ? QStringLiteral("日志：不可用")
                                          : QStringLiteral("日志：%1").arg(path));
    logPathLabel_->setToolTip(path.isEmpty() ? QStringLiteral("日志文件不可用")
                                             : QStringLiteral("实时日志文件：%1").arg(path));
    statusBar()->setSizeGripEnabled(true);
    statusBar()->addPermanentWidget(logPathLabel_);

    resize(1160, 860);
    setMinimumSize(980, 680);
    if (screen_) {
        const QRect available = screen_->availableGeometry();
        move(available.center() - QPoint(width() / 2, height() / 2));
    }

    applyRunningState(false);
}

void MainWindow::applyInitialOptions(const StartOptions& options)
{
    fpsSpin_->setValue(std::clamp(options.fps, 1, 60));

    if (options.hasRegion) {
        const QRect candidate = options.region.intersected(physicalFull_);
        if (candidate.width() >= kMinRegionSize && candidate.height() >= kMinRegionSize) {
            regionPhysical_ = candidate;
            QSignalBlocker blocker(regionRadio_);
            regionRadio_->setChecked(true);
            if (candidate != options.region) {
                qWarning().noquote() << "Requested region was clipped to the primary screen:"
                                     << options.region << "->" << candidate;
            }
            qInfo().noquote() << "Initial region from command line:" << candidate;
        } else {
            qWarning().noquote() << "Requested region is outside the primary screen, using full screen:"
                                 << options.region << "screen=" << physicalFull_;
        }
    }
    updateRegionLabel();
}

void MainWindow::applyRunningState(bool running)
{
    running_ = running;

    fullScreenRadio_->setEnabled(!running);
    regionRadio_->setEnabled(!running);
    selectRegionButton_->setEnabled(!running);
    fpsSpin_->setEnabled(!running);

    if (running) {
        startStopButton_->setText(QStringLiteral("停止预览"));
        startStopButton_->setIcon(style()->standardIcon(QStyle::SP_MediaStop));
    } else {
        startStopButton_->setText(QStringLiteral("开始预览"));
        startStopButton_->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    }
}

void MainWindow::updateRegionLabel()
{
    if (!regionLabel_) {
        return;
    }
    if (regionRadio_ && regionRadio_->isChecked()) {
        if (regionPhysical_.isEmpty()) {
            regionLabel_->setText(QStringLiteral("尚未选择区域"));
        } else {
            regionLabel_->setText(QStringLiteral("区域 %1 × %2 @ (%3, %4)")
                                      .arg(regionPhysical_.width())
                                      .arg(regionPhysical_.height())
                                      .arg(regionPhysical_.x())
                                      .arg(regionPhysical_.y()));
        }
    } else {
        regionLabel_->setText(QStringLiteral("主屏全屏 %1 × %2")
                                  .arg(physicalFull_.width())
                                  .arg(physicalFull_.height()));
    }
}

QRect MainWindow::currentPhysicalRegion() const
{
    if (regionRadio_ && regionRadio_->isChecked()) {
        return regionPhysical_;
    }
    return physicalFull_;
}

QRect MainWindow::toPhysicalRegion(const QRect& localLogicalRect) const
{
    const qreal scale = dpr_ > 0.0 ? dpr_ : 1.0;
    return QRect(qRound(localLogicalRect.x() * scale),
                 qRound(localLogicalRect.y() * scale),
                 qRound(localLogicalRect.width() * scale),
                 qRound(localLogicalRect.height() * scale));
}

void MainWindow::togglePreview()
{
    if (running_ || capturer_->isRunning()) {
        stopPreview();
    } else {
        startPreview();
    }
}

void MainWindow::startPreview()
{
    if (running_ || capturer_->isRunning()) {
        return;
    }
    if (regionSelector_ && regionSelector_->isVisible()) {
        return; // never capture the selection overlay
    }

    const QRect region = currentPhysicalRegion();
    if (region.width() < kMinRegionSize || region.height() < kMinRegionSize) {
        showError(QStringLiteral("无法开始预览"),
                  QStringLiteral("没有可用的采集区域，请先选择主屏全屏或重新框选区域。"));
        return;
    }

    CaptureConfig config;
    config.region = region;
    config.targetFps = fpsSpin_->value();

    preview_->clear();
    previewSlot_->clear();

    const auto slot = previewSlot_;
    const bool started = capturer_->start(config, [slot](const CaptureFramePtr& frame) {
        slot->submit(frame);
    });
    if (!started) {
        const QString error = capturer_->lastError();
        qWarning().noquote() << "Failed to start preview:" << error;
        showError(QStringLiteral("无法开始预览"), error.isEmpty() ? QStringLiteral("采集线程启动失败。") : error);
        return;
    }

    applyRunningState(true);
    previewTimer_.start();
    statsTimer_.start();
    logTimer_.start();

    qInfo().noquote() << QStringLiteral("Preview started: target=%1 fps region=%2,%3 %4x%5")
                             .arg(config.targetFps)
                             .arg(region.x())
                             .arg(region.y())
                             .arg(region.width())
                             .arg(region.height());
    statusBar()->showMessage(QStringLiteral("预览中…"), 2000);
    refreshStats();
}

void MainWindow::stopPreview()
{
    if (!running_ && !capturer_->isRunning()) {
        return;
    }

    capturer_->stop();
    previewTimer_.stop();
    statsTimer_.stop();
    logTimer_.stop();
    applyRunningState(false);

    const CaptureStats finalStats = capturer_->snapshot();
    statsLabel_->setText(formatStats(finalStats));
    qInfo().noquote() << QStringLiteral("Preview stopped: frames=%1 attempts=%2 failures=%3 elapsed=%4s avg_fps=%5 avg_capture_ms=%6")
                             .arg(finalStats.frames)
                             .arg(finalStats.attempts)
                             .arg(finalStats.failures)
                             .arg(finalStats.elapsedSeconds, 0, 'f', 2)
                             .arg(finalStats.averageFps, 0, 'f', 2)
                             .arg(finalStats.averageCaptureMs, 0, 'f', 2);
    statusBar()->showMessage(QStringLiteral("预览已停止"), 2000);
}

void MainWindow::onSelectRegionRequested()
{
    if (running_ || !regionSelector_ || regionSelector_->isVisible()) {
        return;
    }
    revertToFullscreenOnCancel_ = false;
    beginRegionSelection();
}

void MainWindow::beginRegionSelection()
{
    if (!regionSelector_) {
        return;
    }
    statusBar()->showMessage(QStringLiteral("在屏幕上拖动鼠标框选采集区域，按 Esc 取消"), 0);
    regionSelector_->begin();
}

void MainWindow::onRegionRadioToggled(bool checked)
{
    if (!checked || running_) {
        return;
    }
    if (regionPhysical_.isEmpty()) {
        revertToFullscreenOnCancel_ = true;
        beginRegionSelection();
    } else {
        updateRegionLabel();
    }
}

void MainWindow::onRegionSelected(const QRect& localLogicalRect)
{
    revertToFullscreenOnCancel_ = false;

    const QRect physical = toPhysicalRegion(localLogicalRect).intersected(physicalFull_);
    if (physical.width() < kMinRegionSize || physical.height() < kMinRegionSize) {
        qWarning().noquote() << "Selected region is too small:" << localLogicalRect << "physical=" << physical;
        statusBar()->showMessage(QStringLiteral("所选区域过小，已取消"), 3000);
        return;
    }

    regionPhysical_ = physical;
    {
        QSignalBlocker blocker(regionRadio_);
        regionRadio_->setChecked(true);
    }
    updateRegionLabel();
    qInfo().noquote() << QStringLiteral("Region selected: local=%1,%2 %3x%4 physical=%5,%6 %7x%8")
                             .arg(localLogicalRect.x())
                             .arg(localLogicalRect.y())
                             .arg(localLogicalRect.width())
                             .arg(localLogicalRect.height())
                             .arg(physical.x())
                             .arg(physical.y())
                             .arg(physical.width())
                             .arg(physical.height());

    statusBar()->showMessage(QStringLiteral("区域已选定，正在开始预览…"), 2500);
    QTimer::singleShot(180, this, [this]() {
        if (!running_ && !capturer_->isRunning()) {
            startPreview();
        }
    });
}

void MainWindow::onRegionSelectionCanceled()
{
    revertToFullscreenOnCancel_ = false;
    statusBar()->showMessage(QStringLiteral("已取消区域选择"), 2500);
    qInfo() << "Region selection canceled";
    if (regionPhysical_.isEmpty()) {
        QSignalBlocker blocker(fullScreenRadio_);
        fullScreenRadio_->setChecked(true);
    }
    updateRegionLabel();
}

void MainWindow::pullPreviewFrame()
{
    if (const CaptureFramePtr frame = previewSlot_->takeLatest()) {
        preview_->setFrame(frame->image);
    }
}

void MainWindow::refreshStats()
{
    if (!capturer_) {
        return;
    }

    CaptureStats stats = capturer_->snapshot();

    // The capture thread can exit on its own after repeated GDI failures. In
    // that case UI state is still "running"; reap the thread, restore controls
    // and surface the real error instead of displaying a silent frozen frame.
    if (running_ && !capturer_->isRunning()) {
        const QString error = capturer_->lastError();
        capturer_->stop();
        previewTimer_.stop();
        statsTimer_.stop();
        logTimer_.stop();
        applyRunningState(false);
        stats = capturer_->snapshot();
        statsLabel_->setText(formatStats(stats));
        if (!error.isEmpty()) {
            qCritical().noquote() << "Capture stopped unexpectedly:" << error;
            showError(QStringLiteral("采集已停止"), error);
        }
        return;
    }

    statsLabel_->setText(formatStats(stats));
}

void MainWindow::logStats()
{
    if (!running_ || !capturer_) {
        return;
    }
    const CaptureStats stats = capturer_->snapshot();
    qInfo().noquote() << QStringLiteral("stats target=%1 fps measured_avg_fps=%2 capture_ms_avg=%3 frames=%4 attempts=%5 failures=%6 size=%7x%8 elapsed=%9s")
                             .arg(stats.targetFps)
                             .arg(stats.averageFps, 0, 'f', 2)
                             .arg(stats.averageCaptureMs, 0, 'f', 2)
                             .arg(stats.frames)
                             .arg(stats.attempts)
                             .arg(stats.failures)
                             .arg(stats.width)
                             .arg(stats.height)
                             .arg(stats.elapsedSeconds, 0, 'f', 1);
}

QString MainWindow::formatStats(const CaptureStats& stats) const
{
    QString state;
    if (running_) {
        state = QStringLiteral("预览中");
    } else if (stats.attempts > 0) {
        state = QStringLiteral("已停止");
    } else {
        state = QStringLiteral("未开始");
    }

    const int targetFps = fpsSpin_ ? fpsSpin_->value() : stats.targetFps;
    const QString measuredFps = stats.frames > 0 ? QString::number(stats.averageFps, 'f', 2) : QStringLiteral("—");
    const QString captureMs = stats.frames > 0 ? QString::number(stats.averageCaptureMs, 'f', 2) : QStringLiteral("—");
    const QString size = stats.width > 0
                             ? QStringLiteral("%1 × %2").arg(stats.width).arg(stats.height)
                             : QStringLiteral("—");

    return QStringLiteral("状态：%1    目标 %2 fps    实测 %3 fps    平均抓屏 %4 ms    已抓 %5 帧    失败 %6    分辨率 %7")
        .arg(state)
        .arg(targetFps)
        .arg(measuredFps)
        .arg(captureMs)
        .arg(stats.frames)
        .arg(stats.failures)
        .arg(size);
}

void MainWindow::showError(const QString& title, const QString& message)
{
    QMessageBox::warning(this, title, message);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (regionSelector_ && regionSelector_->isVisible()) {
        regionSelector_->hide();
    }
    stopPreview();
    event->accept();
}

} // namespace labbeam
