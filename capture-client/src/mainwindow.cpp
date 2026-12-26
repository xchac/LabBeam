#include "mainwindow.h"

#include "latestframeslot.h"
#include "logging.h"
#include "previewwidget.h"
#include "regionselector.h"
#include "screencapturer.h"

#include <QCloseEvent>
#include <QComboBox>
#include <QDebug>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QStyle>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

namespace labbeam {
namespace {

constexpr int kMinRegionSize = 16;

void setBoolStyleProperty(QWidget* widget, const char* name, bool value)
{
    if (!widget || widget->property(name).toBool() == value) {
        return;
    }
    widget->setProperty(name, value);
    if (QStyle* style = widget->style()) {
        style->unpolish(widget);
        style->polish(widget);
    }
}

const char* kStyleSheet = R"(
QMainWindow, QWidget#centralWidget {
    background: #eef2f7;
}
QLabel#titleLabel {
    color: #0f172a;
    font-size: 24px;
    font-weight: 700;
}
QLabel#subtitleLabel {
    color: #64748b;
    font-size: 11px;
}
QLabel#stageBadge {
    background: #e0ecff;
    color: #1d4ed8;
    border-radius: 11px;
    padding: 5px 12px;
    font-size: 11px;
    font-weight: 700;
}
QFrame#card {
    background: #ffffff;
    border: 1px solid #dfe6f0;
    border-radius: 12px;
}
QLabel#sectionTitle {
    color: #0f172a;
    font-size: 13px;
    font-weight: 700;
}
QLabel#fieldLabel {
    color: #475569;
    font-size: 12px;
    font-weight: 600;
}
QLabel#regionLabel {
    color: #475569;
    font-size: 12px;
}
QLabel#hintLabel {
    color: #94a3b8;
    font-size: 11px;
}
QRadioButton {
    color: #334155;
    spacing: 6px;
}
QRadioButton:disabled {
    color: #94a3b8;
}
QComboBox {
    background: #ffffff;
    border: 1px solid #cbd5e1;
    border-radius: 7px;
    padding: 5px 10px;
    min-height: 24px;
    color: #334155;
}
QComboBox:hover {
    border-color: #94a3b8;
}
QComboBox:disabled {
    background: #f1f5f9;
    color: #94a3b8;
}
QComboBox QAbstractItemView {
    background: #ffffff;
    border: 1px solid #cbd5e1;
    outline: 0;
    selection-background-color: #dbeafe;
    selection-color: #0f172a;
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
QFrame#divider {
    background: #e2e8f0;
    border: none;
    min-width: 1px;
    max-width: 1px;
}
QFrame#metricCard {
    background: #f8fafc;
    border: 1px solid #e2e8f0;
    border-radius: 9px;
}
QLabel#metricCaption {
    color: #64748b;
    font-size: 10px;
}
QLabel#metricValue {
    color: #0f172a;
    font-size: 15px;
    font-weight: 600;
}
QLabel#metricValue[live="true"] {
    color: #15803d;
}
QLabel#metricValue[warn="true"] {
    color: #b45309;
}
QLabel#liveBadge {
    background: #e2e8f0;
    color: #64748b;
    border-radius: 10px;
    padding: 3px 10px;
    font-size: 10px;
    font-weight: 700;
}
QLabel#liveBadge[live="true"] {
    background: #dcfce7;
    color: #15803d;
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
    root->setContentsMargins(20, 16, 20, 12);
    root->setSpacing(14);

    // ------------------------------------------------------------------ header
    auto* titleLabel = new QLabel(QStringLiteral("LabBeam · 屏幕采集预览"), central);
    titleLabel->setObjectName(QStringLiteral("titleLabel"));
    auto* subtitleLabel = new QLabel(
        QStringLiteral("GDI 独立采集线程  ·  最新帧槽预览  ·  H.264/AAC 编码与 RTMP 推流将在下一阶段接入"),
        central);
    subtitleLabel->setObjectName(QStringLiteral("subtitleLabel"));

    auto* titleColumn = new QVBoxLayout();
    titleColumn->setSpacing(3);
    titleColumn->addWidget(titleLabel);
    titleColumn->addWidget(subtitleLabel);

    auto* stageBadge = new QLabel(QStringLiteral("阶段 1A  ·  本地预览"), central);
    stageBadge->setObjectName(QStringLiteral("stageBadge"));
    stageBadge->setAlignment(Qt::AlignCenter);
    stageBadge->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    auto* headerRow = new QHBoxLayout();
    headerRow->addLayout(titleColumn);
    headerRow->addStretch(1);
    headerRow->addWidget(stageBadge, 0, Qt::AlignTop);
    root->addLayout(headerRow);

    // ------------------------------------------------------------ settings card
    auto* settingsCard = new QFrame(central);
    settingsCard->setObjectName(QStringLiteral("card"));
    auto* settingsLayout = new QVBoxLayout(settingsCard);
    settingsLayout->setContentsMargins(16, 12, 16, 14);
    settingsLayout->setSpacing(10);

    auto* settingsHeader = new QHBoxLayout();
    auto* settingsTitle = new QLabel(QStringLiteral("采集设置"), settingsCard);
    settingsTitle->setObjectName(QStringLiteral("sectionTitle"));
    auto* settingsHint = new QLabel(QStringLiteral("采集、预览与后续编码队列彼此解耦"), settingsCard);
    settingsHint->setObjectName(QStringLiteral("hintLabel"));
    settingsHeader->addWidget(settingsTitle);
    settingsHeader->addStretch(1);
    settingsHeader->addWidget(settingsHint);
    settingsLayout->addLayout(settingsHeader);

    auto* controls = new QHBoxLayout();
    controls->setSpacing(10);

    auto* sourceLabel = new QLabel(QStringLiteral("采集范围"), settingsCard);
    sourceLabel->setObjectName(QStringLiteral("fieldLabel"));
    fullScreenRadio_ = new QRadioButton(QStringLiteral("主屏全屏"), settingsCard);
    fullScreenRadio_->setChecked(true);
    fullScreenRadio_->setToolTip(QStringLiteral("采集主屏全部像素（物理分辨率）"));
    regionRadio_ = new QRadioButton(QStringLiteral("选定区域"), settingsCard);
    regionRadio_->setToolTip(QStringLiteral("在主屏上拖拽框选一个区域"));
    selectRegionButton_ = new QPushButton(QStringLiteral("框选区域…"), settingsCard);
    selectRegionButton_->setToolTip(QStringLiteral("重新框选区域并自动开始预览（Esc 取消）"));
    regionLabel_ = new QLabel(settingsCard);
    regionLabel_->setObjectName(QStringLiteral("regionLabel"));
    regionLabel_->setMinimumWidth(200);

    auto* divider = new QFrame(settingsCard);
    divider->setObjectName(QStringLiteral("divider"));
    divider->setFixedSize(1, 26);

    auto* fpsLabel = new QLabel(QStringLiteral("目标帧率"), settingsCard);
    fpsLabel->setObjectName(QStringLiteral("fieldLabel"));
    fpsCombo_ = new QComboBox(settingsCard);
    fpsCombo_->addItem(QStringLiteral("30 fps"), 30);
    fpsCombo_->addItem(QStringLiteral("60 fps"), 60);
    fpsCombo_->addItem(QStringLiteral("120 fps"), 120);
    fpsCombo_->setFixedWidth(108);
    fpsCombo_->setToolTip(QStringLiteral("采集节拍的目标帧率：30 / 60 / 120 fps；实际帧率以实测值为准"));

    startStopButton_ = new QPushButton(QStringLiteral("开始预览"), settingsCard);
    startStopButton_->setObjectName(QStringLiteral("primaryButton"));
    startStopButton_->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    startStopButton_->setIconSize(QSize(16, 16));
    startStopButton_->setMinimumWidth(136);
    startStopButton_->setCursor(Qt::PointingHandCursor);
    startStopButton_->setToolTip(QStringLiteral("开始或停止本地预览"));

    controls->addWidget(sourceLabel);
    controls->addWidget(fullScreenRadio_);
    controls->addWidget(regionRadio_);
    controls->addWidget(selectRegionButton_);
    controls->addWidget(regionLabel_);
    controls->addSpacing(4);
    controls->addWidget(divider);
    controls->addSpacing(4);
    controls->addWidget(fpsLabel);
    controls->addWidget(fpsCombo_);
    controls->addStretch(1);
    controls->addWidget(startStopButton_);
    settingsLayout->addLayout(controls);

    // ------------------------------------------------------------- preview card
    auto* previewCard = new QFrame(central);
    previewCard->setObjectName(QStringLiteral("card"));
    auto* previewLayout = new QVBoxLayout(previewCard);
    previewLayout->setContentsMargins(16, 12, 16, 16);
    previewLayout->setSpacing(10);

    auto* previewHeader = new QHBoxLayout();
    auto* previewTitle = new QLabel(QStringLiteral("实时预览"), previewCard);
    previewTitle->setObjectName(QStringLiteral("sectionTitle"));
    auto* previewHint = new QLabel(QStringLiteral("GDI  ·  独立采集线程  ·  最新帧槽"), previewCard);
    previewHint->setObjectName(QStringLiteral("hintLabel"));
    liveBadge_ = new QLabel(QStringLiteral("IDLE"), previewCard);
    liveBadge_->setObjectName(QStringLiteral("liveBadge"));
    liveBadge_->setAlignment(Qt::AlignCenter);
    previewHeader->addWidget(previewTitle);
    previewHeader->addSpacing(8);
    previewHeader->addWidget(previewHint);
    previewHeader->addStretch(1);
    previewHeader->addWidget(liveBadge_);
    previewLayout->addLayout(previewHeader);

    preview_ = new PreviewWidget(previewCard);
    previewLayout->addWidget(preview_, 1);

    auto makeMetricCard = [previewCard](const QString& caption, QLabel*& valueLabel) {
        auto* card = new QFrame(previewCard);
        card->setObjectName(QStringLiteral("metricCard"));
        auto* layout = new QVBoxLayout(card);
        layout->setContentsMargins(12, 8, 12, 9);
        layout->setSpacing(1);

        auto* captionLabel = new QLabel(caption, card);
        captionLabel->setObjectName(QStringLiteral("metricCaption"));
        valueLabel = new QLabel(QStringLiteral("—"), card);
        valueLabel->setObjectName(QStringLiteral("metricValue"));
        valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(captionLabel);
        layout->addWidget(valueLabel);
        return card;
    };

    auto* metrics = new QHBoxLayout();
    metrics->setSpacing(8);
    metrics->addWidget(makeMetricCard(QStringLiteral("状态"), statusValue_), 1);
    metrics->addWidget(makeMetricCard(QStringLiteral("目标帧率"), targetValue_), 1);
    metrics->addWidget(makeMetricCard(QStringLiteral("实测帧率"), measuredValue_), 1);
    metrics->addWidget(makeMetricCard(QStringLiteral("平均抓屏"), captureValue_), 1);
    metrics->addWidget(makeMetricCard(QStringLiteral("已抓帧数"), framesValue_), 1);
    metrics->addWidget(makeMetricCard(QStringLiteral("失败"), failuresValue_), 1);
    metrics->addWidget(makeMetricCard(QStringLiteral("分辨率"), sizeValue_), 1);
    previewLayout->addLayout(metrics);

    root->addWidget(settingsCard);
    root->addWidget(previewCard, 1);
    setCentralWidget(central);

    connect(startStopButton_, &QPushButton::clicked, this, &MainWindow::togglePreview);
    connect(selectRegionButton_, &QPushButton::clicked, this, &MainWindow::onSelectRegionRequested);
    connect(regionRadio_, &QRadioButton::toggled, this, &MainWindow::onRegionRadioToggled);
    connect(fullScreenRadio_, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked) {
            updateRegionLabel();
            if (!running_) {
                updateStats(CaptureStats{}); // clear last-run numbers when the source changes
            }
        }
    });
    connect(fpsCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        if (!running_) {
            updateStats(CaptureStats{}); // don't show old fps numbers under a new target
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

    resize(1180, 900);
    setMinimumSize(1040, 720);
    if (screen_) {
        const QRect available = screen_->availableGeometry();
        move(available.center() - QPoint(width() / 2, height() / 2));
    }

    applyRunningState(false);
}

void MainWindow::applyInitialOptions(const StartOptions& options)
{
    const int index = fpsCombo_->findData(options.fps);
    fpsCombo_->setCurrentIndex(index >= 0 ? index : fpsCombo_->findData(30));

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
    fpsCombo_->setEnabled(!running);

    if (running) {
        startStopButton_->setText(QStringLiteral("停止预览"));
        startStopButton_->setIcon(style()->standardIcon(QStyle::SP_MediaStop));
    } else {
        startStopButton_->setText(QStringLiteral("开始预览"));
        startStopButton_->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    }

    if (liveBadge_) {
        liveBadge_->setText(running ? QStringLiteral("LIVE") : QStringLiteral("IDLE"));
        setBoolStyleProperty(liveBadge_, "live", running);
    }
    if (statusValue_) {
        setBoolStyleProperty(statusValue_, "live", running);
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

int MainWindow::currentFps() const
{
    if (!fpsCombo_) {
        return 30;
    }
    const int fps = fpsCombo_->currentData().toInt();
    return fps > 0 ? fps : 30;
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
    config.targetFps = currentFps();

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
    updateStats(finalStats);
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
        updateStats(CaptureStats{}); // switching source invalidates the previous run's numbers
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
        updateStats(stats);
        if (!error.isEmpty()) {
            qCritical().noquote() << "Capture stopped unexpectedly:" << error;
            showError(QStringLiteral("采集已停止"), error);
        }
        return;
    }

    updateStats(stats);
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

void MainWindow::updateStats(const CaptureStats& stats)
{
    QString state;
    if (running_) {
        state = QStringLiteral("预览中");
    } else if (stats.attempts > 0) {
        state = QStringLiteral("已停止");
    } else {
        state = QStringLiteral("未开始");
    }

    if (statusValue_) {
        statusValue_->setText(state);
        setBoolStyleProperty(statusValue_, "live", running_);
    }
    if (targetValue_) {
        targetValue_->setText(QStringLiteral("%1 fps").arg(currentFps()));
    }
    if (measuredValue_) {
        measuredValue_->setText(stats.frames > 0
                                    ? QStringLiteral("%1 fps").arg(stats.averageFps, 0, 'f', 2)
                                    : QStringLiteral("—"));
    }
    if (captureValue_) {
        captureValue_->setText(stats.frames > 0
                                   ? QStringLiteral("%1 ms").arg(stats.averageCaptureMs, 0, 'f', 2)
                                   : QStringLiteral("—"));
    }
    if (framesValue_) {
        framesValue_->setText(QString::number(stats.frames));
    }
    if (failuresValue_) {
        failuresValue_->setText(QString::number(stats.failures));
        setBoolStyleProperty(failuresValue_, "warn", stats.failures > 0);
    }
    if (sizeValue_) {
        sizeValue_->setText(stats.width > 0 && stats.height > 0
                                ? QStringLiteral("%1 × %2").arg(stats.width).arg(stats.height)
                                : QStringLiteral("—"));
    }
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
