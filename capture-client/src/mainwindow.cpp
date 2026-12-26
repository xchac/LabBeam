#include "mainwindow.h"

#include "framehub.h"
#include "latestframeslot.h"
#include "logging.h"
#include "previewwidget.h"
#include "regionselector.h"
#include "screencapturer.h"
#include "mediapipeline.h"

#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QStandardPaths>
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
QLineEdit {
    background: #ffffff;
    border: 1px solid #cbd5e1;
    border-radius: 7px;
    padding: 5px 9px;
    min-height: 24px;
    color: #334155;
    selection-background-color: #bfdbfe;
}
QLineEdit:focus {
    border-color: #60a5fa;
}
QLineEdit:disabled {
    background: #f1f5f9;
    color: #94a3b8;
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
QPushButton#recordButton {
    background: #0f766e;
    color: #ffffff;
    border: none;
    border-radius: 7px;
    padding: 7px 14px;
    font-weight: 600;
    min-height: 22px;
}
QPushButton#recordButton:hover {
    background: #0d625c;
}
QPushButton#recordButton:pressed {
    background: #0b514c;
}
QPushButton#recordButton[recording="true"] {
    background: #b91c1c;
}
QPushButton#recordButton[recording="true"]:hover {
    background: #991b1b;
}
QPushButton#recordButton:disabled {
    background: #94a3b8;
}
QLabel#recordStatus {
    color: #64748b;
    font-size: 11px;
    min-width: 150px;
}
QLabel#recordStatus[live="true"] {
    color: #b91c1c;
    font-weight: 600;
}
QLabel#recordStatus[error="true"] {
    color: #b91c1c;
    font-weight: 600;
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
    setWindowTitle(QStringLiteral("LabBeam 采集与本地录制（阶段 1B）"));

    screen_ = QGuiApplication::primaryScreen();
    dpr_ = screen_ ? screen_->devicePixelRatio() : 1.0;
    physicalFull_ = primaryScreenPhysicalRect();
    if (physicalFull_.isEmpty() && screen_) {
        physicalFull_ = QRect(0, 0,
                              qRound(screen_->geometry().width() * dpr_),
                              qRound(screen_->geometry().height() * dpr_));
    }

    previewSlot_ = std::make_shared<LatestFrameSlot>();
    pipelineHub_ = std::make_shared<FramePipelineHub>();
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
    if (pipelineHub_) {
        pipelineHub_->setPipeline(nullptr);
    }
    if (activePipeline_) {
        activePipeline_->stop();
        activePipeline_.reset();
    }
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
    auto* titleLabel = new QLabel(QStringLiteral("LabBeam · 屏幕采集与本地录制"), central);
    titleLabel->setObjectName(QStringLiteral("titleLabel"));
    auto* subtitleLabel = new QLabel(
        QStringLiteral("GDI 独立采集线程  ·  最新帧槽预览  ·  H.264 编码 + 本地 FLV 封装（音频与 RTMP 在阶段 1C）"),
        central);
    subtitleLabel->setObjectName(QStringLiteral("subtitleLabel"));

    auto* titleColumn = new QVBoxLayout();
    titleColumn->setSpacing(3);
    titleColumn->addWidget(titleLabel);
    titleColumn->addWidget(subtitleLabel);

    auto* stageBadge = new QLabel(QStringLiteral("阶段 1B  ·  本地 FLV"), central);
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
    auto* settingsHint = new QLabel(QStringLiteral("采集 → 编码 → 封装，通过有界队列解耦"), settingsCard);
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

    // Local FLV recording row.
    auto* recordRow = new QHBoxLayout();
    recordRow->setSpacing(10);

    auto* recordLabel = new QLabel(QStringLiteral("本地录制"), settingsCard);
    recordLabel->setObjectName(QStringLiteral("fieldLabel"));
    recordPathEdit_ = new QLineEdit(settingsCard);
    recordPathEdit_->setObjectName(QStringLiteral("recordPathEdit"));
    recordPathEdit_->setPlaceholderText(QStringLiteral("FLV 输出路径，例如 D:\\videos\\labbeam.flv"));
    recordPathEdit_->setClearButtonEnabled(true);
    recordPathEdit_->setToolTip(QStringLiteral("本地 FLV 输出文件；录制时写入，停止或关闭预览时完成封装"));
    browseButton_ = new QPushButton(QStringLiteral("浏览…"), settingsCard);
    browseButton_->setToolTip(QStringLiteral("选择本地 FLV 保存位置"));
    recordButton_ = new QPushButton(QStringLiteral("开始录制 FLV"), settingsCard);
    recordButton_->setObjectName(QStringLiteral("recordButton"));
    recordButton_->setMinimumWidth(136);
    recordButton_->setCursor(Qt::PointingHandCursor);
    recordButton_->setToolTip(QStringLiteral("开始/停止 H.264 → FLV 本地录制；如果预览未运行会先启动预览"));
    recordStatus_ = new QLabel(QStringLiteral("未录制"), settingsCard);
    recordStatus_->setObjectName(QStringLiteral("recordStatus"));

    recordRow->addWidget(recordLabel);
    recordRow->addWidget(recordPathEdit_, 1);
    recordRow->addWidget(browseButton_);
    recordRow->addWidget(recordButton_);
    recordRow->addWidget(recordStatus_);
    settingsLayout->addLayout(recordRow);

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
    connect(browseButton_, &QPushButton::clicked, this, &MainWindow::onBrowseRecordPath);
    connect(recordButton_, &QPushButton::clicked, this, &MainWindow::toggleRecording);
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

    resize(1180, 960);
    setMinimumSize(1040, 800);
    if (screen_) {
        const QRect available = screen_->availableGeometry();
        move(available.center() - QPoint(width() / 2, height() / 2));
    }

    applyRunningState(false);
    updateRecordingUi();
}

void MainWindow::applyInitialOptions(const StartOptions& options)
{
    const int index = fpsCombo_->findData(options.fps);
    fpsCombo_->setCurrentIndex(index >= 0 ? index : fpsCombo_->findData(30));

    audioEnabled_ = options.audioEnabled;
    const QString recordPath = options.recordPath.trimmed().isEmpty() ? defaultRecordingPath()
                                                                       : options.recordPath.trimmed();
    recordPathEdit_->setText(QDir::toNativeSeparators(recordPath));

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
    const auto hub = pipelineHub_;
    const bool started = capturer_->start(config, [slot, hub](const CaptureFramePtr& frame) {
        slot->submit(frame);
        hub->submit(frame);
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
        if (activePipeline_) {
            stopRecording(true);
        }
        return;
    }

    // Finish the local recording first: its muxer must drain and write the FLV
    // trailer while the capture thread may still be producing preview frames.
    if (activePipeline_) {
        stopRecording(true);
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

QString MainWindow::defaultRecordingPath() const
{
    // AppLocalDataLocation (LocalLow\LabBeam\LabBeamCapture on this machine) is
    // writable in the same environment where the log file is written. On this
    // test machine Videos/Downloads/Temp were refused by FFmpeg's file protocol
    // for the agent-launched process, while this directory and the workspace
    // worked. Users can still browse to any writable location.
    QString directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (directory.isEmpty()) {
        directory = QDir::tempPath();
    }
    directory = QDir(directory).filePath(QStringLiteral("recordings"));
    QDir().mkpath(directory);
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    return QDir(directory).filePath(QStringLiteral("labbeam-%1.flv").arg(stamp));
}

void MainWindow::onBrowseRecordPath()
{
    if (activePipeline_) {
        return;
    }
    const QString current = recordPathEdit_->text().trimmed();
    const QString initial = current.isEmpty() ? defaultRecordingPath() : current;
    QString selected = QFileDialog::getSaveFileName(this, QStringLiteral("选择本地 FLV 输出文件"), initial,
                                                    QStringLiteral("FLV 视频 (*.flv)"));
    if (selected.isEmpty()) {
        return;
    }
    if (!selected.endsWith(QStringLiteral(".flv"), Qt::CaseInsensitive)) {
        selected += QStringLiteral(".flv");
    }
    recordPathEdit_->setText(QDir::toNativeSeparators(selected));
}

void MainWindow::toggleRecording()
{
    if (activePipeline_) {
        stopRecording(false);
    } else {
        startRecording();
    }
}

void MainWindow::startRecording()
{
    if (activePipeline_) {
        return;
    }
    if (regionSelector_ && regionSelector_->isVisible()) {
        return;
    }

    QString outputPath = recordPathEdit_->text().trimmed();
    if (outputPath.isEmpty()) {
        showError(QStringLiteral("无法开始录制"), QStringLiteral("请填写本地 FLV 输出路径。"));
        return;
    }
    if (!outputPath.endsWith(QStringLiteral(".flv"), Qt::CaseInsensitive)) {
        outputPath += QStringLiteral(".flv");
        recordPathEdit_->setText(QDir::toNativeSeparators(outputPath));
    }

    const QRect region = currentPhysicalRegion();
    if (region.width() < kMinRegionSize || region.height() < kMinRegionSize) {
        showError(QStringLiteral("无法开始录制"),
                  QStringLiteral("没有可用的采集区域，请先选择主屏全屏或重新框选区域。"));
        return;
    }

    MediaPipelineConfig config;
    config.outputUrl = outputPath;
    config.inputWidth = region.width();
    config.inputHeight = region.height();
    config.outputWidth = 1280;
    config.outputHeight = 720;
    config.fps = currentFps();
    config.bitrateKbps = 2500;
    config.audioEnabled = audioEnabled_;
    config.rawQueueCapacity = 8;
    config.packetQueueCapacity = 32;

    auto pipeline = std::make_shared<MediaPipeline>(config);
    QString error;
    if (!pipeline->start(&error)) {
        qWarning().noquote() << "Failed to start local recording pipeline:" << error;
        showError(QStringLiteral("无法开始录制"), error.isEmpty() ? QStringLiteral("H.264/FLV 管线启动失败。") : error);
        return;
    }

    activePipeline_ = pipeline;
    pipelineHub_->setPipeline(pipeline);
    setBoolStyleProperty(recordStatus_, "error", false);
    setBoolStyleProperty(recordStatus_, "live", true);
    recordStatus_->setText(QStringLiteral("录制中…"));
    updateRecordingUi();

    if (!running_ && !capturer_->isRunning()) {
        startPreview();
        if (!running_) {
            // startPreview() already showed the capture error. The pipeline
            // may have an empty/partial file; mark this session as not recorded.
            pipelineHub_->setPipeline(nullptr);
            activePipeline_->stop();
            activePipeline_.reset();
            updateRecordingUi();
            setBoolStyleProperty(recordStatus_, "error", false);
            recordStatus_->setText(QStringLiteral("未录制"));
            return;
        }
    }

    qInfo().noquote() << QStringLiteral("Local recording started: output=%1 region=%2,%3 %4x%5 target=%6 fps codec=h264/FLV output=1280x720 bitrate=2500kbps raw_queue=8 packet_queue=32")
                             .arg(outputPath)
                             .arg(region.x())
                             .arg(region.y())
                             .arg(region.width())
                             .arg(region.height())
                             .arg(config.fps);
    statusBar()->showMessage(QStringLiteral("本地录制中…"), 2000);
    updateRecordingStatus();
}

void MainWindow::stopRecording(bool dueToPreviewStop)
{
    if (!activePipeline_) {
        return;
    }

    auto pipeline = activePipeline_;
    activePipeline_.reset();
    pipelineHub_->setPipeline(nullptr);
    pipeline->stop();

    const MediaPipelineStats finalStats = pipeline->stats();
    const QString error = pipeline->lastError();
    const qint64 fileSize = QFileInfo(finalStats.outputUrl).exists() ? QFileInfo(finalStats.outputUrl).size() : -1;
    const std::uint64_t dropped = finalStats.rawFramesDropped + finalStats.packetsDropped + finalStats.audioPcmDropped;
    const bool wroteData = finalStats.framesEncoded > 0 && finalStats.packetsWritten > 0;
    const bool ok = error.isEmpty() && wroteData;

    qInfo().noquote() << QStringLiteral("Local recording finished: ok=%1 output=%2 file_bytes=%3 frames_encoded=%4 packets_written=%5 raw_dropped=%6 packet_dropped=%7 audio_active=%8 audio_frames=%9 audio_packets=%10 audio_pcm_dropped=%11 timeline_clamps=%12 elapsed=%13s payload_bytes=%14 error=%15 audio_error=%16")
                             .arg(ok ? 1 : 0)
                             .arg(finalStats.outputUrl)
                             .arg(fileSize)
                             .arg(finalStats.framesEncoded)
                             .arg(finalStats.packetsWritten)
                             .arg(finalStats.rawFramesDropped)
                             .arg(finalStats.packetsDropped)
                             .arg(finalStats.audioActive ? 1 : 0)
                             .arg(finalStats.audioFramesEncoded)
                             .arg(finalStats.audioPacketsWritten)
                             .arg(finalStats.audioPcmDropped)
                             .arg(finalStats.timelineClamps)
                             .arg(finalStats.elapsedSeconds, 0, 'f', 2)
                             .arg(finalStats.bytesWritten)
                             .arg(error.isEmpty() ? QStringLiteral("none") : error)
                             .arg(finalStats.audioError.isEmpty() ? QStringLiteral("none") : finalStats.audioError);

    updateRecordingUi();
    setBoolStyleProperty(recordStatus_, "live", false);
    setBoolStyleProperty(recordStatus_, "error", !ok);
    if (ok) {
        recordStatus_->setText(QStringLiteral("已保存 · 编码 %1 帧 · 丢 %2").arg(finalStats.framesEncoded).arg(dropped));
    } else {
        recordStatus_->setText(error.isEmpty() ? QStringLiteral("录制失败 · 未写入帧") : QStringLiteral("录制失败"));
    }

    if (!error.isEmpty()) {
        qCritical().noquote() << "Local recording failed:" << error;
        showError(QStringLiteral("录制失败"), error);
    } else if (!wroteData && !dueToPreviewStop) {
        showError(QStringLiteral("录制失败"), QStringLiteral("录制管线没有写出任何视频帧。"));
    } else if (ok && !dueToPreviewStop) {
        statusBar()->showMessage(QStringLiteral("本地录制已保存"), 3000);
    }
}

void MainWindow::updateRecordingUi()
{
    const bool recording = activePipeline_ != nullptr;
    if (recordButton_) {
        recordButton_->setText(recording ? QStringLiteral("停止录制") : QStringLiteral("开始录制 FLV"));
        setBoolStyleProperty(recordButton_, "recording", recording);
    }
    if (recordPathEdit_) {
        recordPathEdit_->setEnabled(!recording);
    }
    if (browseButton_) {
        browseButton_->setEnabled(!recording);
    }
    if (recordStatus_) {
        setBoolStyleProperty(recordStatus_, "live", recording);
    }
}

void MainWindow::updateRecordingStatus()
{
    if (!activePipeline_ || !recordStatus_) {
        return;
    }
    const MediaPipelineStats stats = activePipeline_->stats();
    const std::uint64_t dropped = stats.rawFramesDropped + stats.packetsDropped + stats.audioPcmDropped;
    recordStatus_->setText(QStringLiteral("录制中 · 编码 %1 帧 · 丢 %2").arg(stats.framesEncoded).arg(dropped));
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
        if (activePipeline_) {
            stopRecording(true);
        }
        capturer_->stop();
        previewTimer_.stop();
        statsTimer_.stop();
        logTimer_.stop();
        applyRunningState(false);
        stats = capturer_->snapshot();
        updateStats(stats);
        updateRecordingUi();
        if (!error.isEmpty()) {
            qCritical().noquote() << "Capture stopped unexpectedly:" << error;
            showError(QStringLiteral("采集已停止"), error);
        }
        return;
    }

    updateStats(stats);

    if (activePipeline_) {
        if (activePipeline_->hasFailed()) {
            // Encoder/mux error: stop and surface the real FFmpeg error once.
            stopRecording(false);
            return;
        }
        updateRecordingStatus();
    }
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

    if (activePipeline_) {
        const MediaPipelineStats recording = activePipeline_->stats();
        qInfo().noquote() << QStringLiteral("recording stats encoded=%1 packets_written=%2 raw_dropped=%3 packet_dropped=%4 payload_bytes=%5 elapsed=%6s")
                                 .arg(recording.framesEncoded)
                                 .arg(recording.packetsWritten)
                                 .arg(recording.rawFramesDropped)
                                 .arg(recording.packetsDropped)
                                 .arg(recording.bytesWritten)
                                 .arg(recording.elapsedSeconds, 0, 'f', 1);
    }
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
