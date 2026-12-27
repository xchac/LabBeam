#include "mainwindow.h"

#include "framehub.h"
#include "latestframeslot.h"
#include "logging.h"
#include "mediapipeline.h"
#include "previewwidget.h"
#include "regionselector.h"
#include "screencapturer.h"

#include "ui/aboutpage.h"
#include "ui/apptabbar.h"
#include "ui/apptitlebar.h"
#include "ui/capturepage.h"
#include "ui/elidedlabel.h"
#include "ui/fluentcombobox.h"
#include "ui/icons.h"
#include "ui/infobar.h"
#include "ui/levelmeter.h"
#include "ui/logspage.h"
#include "ui/metriccard.h"
#include "ui/outputspage.h"
#include "ui/performancepage.h"
#include "ui/statuspill.h"
#include "ui/theme.h"
#include "ui/toggleswitch.h"

#include <QCloseEvent>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayoutItem>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <utility>

#ifdef Q_OS_WIN
#include <dwmapi.h>
#include <windows.h>
#include <windowsx.h>
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#endif

namespace labbeam {
namespace {

constexpr int kMinRegionSize = 16;
constexpr int kVideoBitrateKbps = 2500;
constexpr int kAudioBitrateKbps = 128;
constexpr int kOutputWidth = 1280;
constexpr int kOutputHeight = 720;
constexpr const char* kRtmpBase = "rtmp://127.0.0.1:1935/";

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

QString formatClock(double seconds)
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

bool isValidRoomId(const QString& room)
{
    static const QRegularExpression expression(QStringLiteral("^[A-Za-z0-9_-]{1,32}$"));
    return expression.match(room).hasMatch();
}

// UI 偏好设置与 capture.log、默认录制目录一起放在 AppLocalDataLocation 下。
// QSettings 的原生注册表存储在部分沙箱/代理启动的会话中会被拒绝
// （QSettings::AccessError），而该目录已知可写；显式使用 INI 文件可让
// 卡片选择在普通用户和自动化运行中都保持持久化。
QString uiSettingsPath()
{
    QString directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (directory.isEmpty()) {
        directory = QDir::tempPath();
    }
    QDir().mkpath(directory);
    return QDir(directory).filePath(QStringLiteral("ui.ini"));
}

QLabel* makeRoleLabel(const QString& text, const char* role, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setProperty("role", QString::fromLatin1(role));
    return label;
}

QFrame* makeCard(QWidget* parent)
{
    auto* card = new QFrame(parent);
    card->setObjectName(QStringLiteral("card"));
    return card;
}

QFrame* makeSegmentTrack(QWidget* parent)
{
    auto* track = new QFrame(parent);
    track->setObjectName(QStringLiteral("segmentTrack"));
    return track;
}

void configureSegmentRadio(QRadioButton* radio, const QString& tooltip)
{
    radio->setProperty("segment", true);
    radio->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    radio->setFixedHeight(30);
    radio->setCursor(Qt::PointingHandCursor);
    radio->setToolTip(tooltip);
}

} // 匿名命名空间

// ===========================================================================
// 构造 / 析构
// ===========================================================================

MainWindow::MainWindow(const StartOptions& options, QWidget* parent)
    : QMainWindow(parent)
{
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

    // 自绘无边框标题栏：去掉系统标题栏，品牌行与页面背景连成一体；
    // 窗口图标同时用于任务栏与 Alt+Tab。最小化/最大化/关闭由标题栏
    // 自绘按钮处理，拖动/双击/缩放/Aero Snap 由 nativeEvent 保持原生行为。
    setWindowFlag(Qt::FramelessWindowHint, true);
    setWindowIcon(QIcon(ui::iconPixmap(ui::Icon::Brand, ui::color::Accent, 64)));

    buildUi();

#ifdef Q_OS_WIN
    if (const HWND hwnd = reinterpret_cast<HWND>(winId())) {
        // 无边框窗口 + WS_THICKFRAME：保留系统缩放、Aero Snap 与阴影。
        // WM_NCCALCSIZE 会把非客户区让给客户区，因此不会露出系统边框。
        const LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
        SetWindowLongPtr(hwnd, GWL_STYLE, style | WS_THICKFRAME);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        // Windows 11：保留圆角与细描边，避免直角像“工具窗口”。
        const DWORD corner = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        const COLORREF border = RGB(0xE2, 0xE8, 0xF0);
        DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &border, sizeof(border));
    }
#endif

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

// ===========================================================================
// UI 构建
// ===========================================================================

void MainWindow::buildUi()
{
    auto* central = new QWidget(this);
    central->setObjectName(QStringLiteral("centralWidget"));

    // 自绘标题栏与页面同色，铺满窗口顶部；其余内容再按 20px 边距排版。
    // 无边框窗口的拖动/缩放/最大化由 MainWindow::nativeEvent 处理。
    auto* outer = new QVBoxLayout(central);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    titleBar_ = buildTitleBar(central);
    outer->addWidget(titleBar_);

    auto* content = new QWidget(central);
    content->setObjectName(QStringLiteral("contentArea"));
    auto* root = new QVBoxLayout(content);
    root->setContentsMargins(20, 2, 20, 6);
    root->setSpacing(0);

    tabBar_ = new ui::AppTabBar({QStringLiteral("采集"), QStringLiteral("性能"), QStringLiteral("输出"), QStringLiteral("日志"), QStringLiteral("关于")}, content);
    root->addWidget(tabBar_);
    root->addSpacing(8);

    infoBar_ = new ui::InfoBar(content);
    root->addWidget(infoBar_);

    pages_ = new QStackedWidget(content);
    pages_->setObjectName(QStringLiteral("pages"));
    pages_->setStyleSheet(QStringLiteral("QStackedWidget#pages { background: transparent; border: none; }"));

    // 采集页：指标带 + 预览舞台 + 右栏。控件仍由 MainWindow 持有并驱动，
    // CapturePage 只负责页面级布局。
    capturePage_ = new ui::CapturePage(pages_);
    metricsBand_ = new QWidget(capturePage_);
    metricsBand_->setObjectName(QStringLiteral("metricsBand"));
    // 采集页固定 4 张核心指标卡，顺序由 coreCardIds()（目录顺序）决定：
    // 实测帧率、输出码率、抓屏耗时、丢帧；不提供自定义/隐藏入口。
    auto* bandLayout = new QHBoxLayout(metricsBand_);
    bandLayout->setContentsMargins(0, 0, 0, 0);
    bandLayout->setSpacing(12);
    for (const QString& cardId : ui::coreCardIds()) {
        auto* card = new ui::MetricCard(cardId, metricsBand_);
        metricCards_.insert(cardId, card);
        bandLayout->addWidget(card, 1);
    }
    capturePage_->setMetricsBand(metricsBand_);
    capturePage_->setWorkspace(buildPreviewCard(capturePage_), buildRail(capturePage_));
    pages_->addWidget(capturePage_);

    performancePage_ = new ui::PerformancePage(pages_);
    pages_->addWidget(performancePage_);
    outputsPage_ = new ui::OutputsPage(pages_);
    pages_->addWidget(outputsPage_);
    logsPage_ = new ui::LogsPage(pages_);
    pages_->addWidget(logsPage_);
    aboutPage_ = new ui::AboutPage(pages_);
    pages_->addWidget(aboutPage_);
    root->addWidget(pages_, 1);
    outer->addWidget(content, 1);

    setCentralWidget(central);

    // 页脚：瞬态状态消息仍放在 QStatusBar 左侧；右侧为版本、目标帧率、
    // 输出规格、采样节拍与日志路径（可省略、可选中、tooltip 完整路径）。
    statusBar()->setSizeGripEnabled(false);
    auto* footerInfo = new QWidget(this);
    footerInfo->setObjectName(QStringLiteral("footerInfo"));
    footerInfo->setStyleSheet(QStringLiteral("background:transparent;"));
    auto* footerRow = new QHBoxLayout(footerInfo);
    footerRow->setContentsMargins(0, 0, 0, 0);
    footerRow->setSpacing(8);
    auto makeFooterLabel = [footerInfo](const QString& text) {
        auto* label = new QLabel(text, footerInfo);
        label->setStyleSheet(QStringLiteral("color:#5B6675;font-size:11px;background:transparent;"));
        return label;
    };
    auto addFooterDot = [footerInfo, footerRow, makeFooterLabel]() {
        auto* dot = makeFooterLabel(QStringLiteral("·"));
        dot->setStyleSheet(QStringLiteral("color:#CBD5E1;font-size:11px;background:transparent;"));
        footerRow->addWidget(dot, 0, Qt::AlignVCenter);
    };
    footerVersion_ = makeFooterLabel(QStringLiteral("v%1").arg(QStringLiteral(LABBEAM_VERSION)));
    footerTarget_ = makeFooterLabel(QStringLiteral("目标 %1 fps").arg(currentFps()));
    footerSpec_ = makeFooterLabel(QStringLiteral("H.264 + AAC · 1280×720"));
    footerSample_ = makeFooterLabel(QStringLiteral("每 1 秒采样"));
    footerRow->addWidget(footerVersion_, 0, Qt::AlignVCenter);
    addFooterDot();
    footerRow->addWidget(footerTarget_, 0, Qt::AlignVCenter);
    addFooterDot();
    footerRow->addWidget(footerSpec_, 0, Qt::AlignVCenter);
    addFooterDot();
    footerRow->addWidget(footerSample_, 0, Qt::AlignVCenter);
    addFooterDot();

    logPathLabel_ = new ui::ElidedLabel(footerInfo);
    logPathLabel_->setObjectName(QStringLiteral("logPathLabel"));
    logPathLabel_->applyFont(11, 400, false);
    logPathLabel_->setTextColor(QColor(QStringLiteral("#5B6675")));
    logPathLabel_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    logPathLabel_->setWidthCap(330);
    const QString logPath = logFilePath();
    if (logPath.isEmpty()) {
        logPathLabel_->setText(QStringLiteral("日志：不可用"));
        logPathLabel_->setToolTip(QStringLiteral("日志文件不可用"));
    } else {
        const QString nativePath = QDir::toNativeSeparators(logPath);
        logPathLabel_->setText(QStringLiteral("日志：%1").arg(nativePath));
        logPathLabel_->setToolTip(QStringLiteral("实时日志文件：%1").arg(nativePath));
    }
    footerRow->addWidget(logPathLabel_, 0, Qt::AlignVCenter);
    statusBar()->addPermanentWidget(footerInfo);
    // 一个很小的透明占位控件，让页脚文字在日志路径被宽度上限省略时
    // 仍保留清晰的右边距。
    auto* footerSpacer = new QWidget(this);
    footerSpacer->setFixedWidth(10);
    footerSpacer->setStyleSheet(QStringLiteral("background:transparent;"));
    statusBar()->addPermanentWidget(footerSpacer);

    setStyleSheet(ui::appStyleSheet());

    // 性能页排序：从 ui.ini 读取（旧 ui/metricCards 在读取时清理），
    // 排序变化由性能页发出 orderChanged，由 MainWindow 写回并记日志。
    {
        QSettings settings(uiSettingsPath(), QSettings::IniFormat);
        performancePage_->setOrder(ui::loadPerformanceOrder(settings));
    }
    connect(performancePage_, &ui::PerformancePage::orderChanged, this, [this](const QStringList& order) {
        QSettings settings(uiSettingsPath(), QSettings::IniFormat);
        ui::savePerformanceOrder(settings, order);
        qInfo().noquote() << QStringLiteral("Performance order: %1").arg(order.join(QLatin1Char(',')));
    });

    // 数据层与页面信号：输出历史加载（旧的进行中会话由 store 恢复为中断）、
    // 日志尾随路径、关于页路径与页面错误提示。
    QString historyError;
    bool historyChanged = false;
    if (!outputHistory_.load(&historyError, &historyChanged)) {
        qWarning().noquote() << QStringLiteral("Output history load failed: %1").arg(historyError);
        showError(QStringLiteral("输出历史读取失败"), historyError.isEmpty() ? QStringLiteral("无法读取输出历史文件。") : historyError);
    } else if (historyChanged) {
        saveOutputHistory();
    }
    outputsPage_->setStore(&outputHistory_);
    connect(outputsPage_, &ui::OutputsPage::errorOccurred, this,
            [this](const QString& title, const QString& message) { showError(title, message); });
    connect(outputsPage_, &ui::OutputsPage::statusMessage, this,
            [this](const QString& message) { statusBar()->showMessage(message, 3000); });

    logsPage_->setLogFilePath(logFilePath());
    connect(logsPage_, &ui::LogsPage::errorOccurred, this,
            [this](const QString& title, const QString& message) { showError(title, message); });
    connect(logsPage_, &ui::LogsPage::statusMessage, this,
            [this](const QString& message) { statusBar()->showMessage(message, 3000); });

    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    aboutPage_->setPaths(logFilePath(),
                         uiSettingsPath(),
                         outputHistory_.filePath(),
                         QDir(dataDir).filePath(QStringLiteral("recordings")));

    wireSignals();

    // 默认尺寸 1320x900，最小 1120x760；启动时按可用屏幕区域夹取
    // 初始尺寸，保证较小显示器也能得到可用窗口。
    resize(1320, 900);
    setMinimumSize(1120, 760);
    if (screen_) {
        const QRect available = screen_->availableGeometry();
        const int targetWidth = qMax(minimumWidth(), qMin(1320, available.width() - 32));
        const int targetHeight = qMax(minimumHeight(), qMin(900, available.height() - 32));
        resize(targetWidth, targetHeight);
        move(available.center() - QPoint(width() / 2, height() / 2));
    }

    shownStats_ = CaptureStats{};
    setRtmpAvailable(true);
    metrics_.reset(buildMetricInputs(CaptureStats{}, nullptr, false));
    refreshMetricCards();
    applyRunningState(false);
    updateRecordingUi();
    updateMicUi();
    updatePreviewMeta();
    updateFooter();
}

ui::AppTitleBar* MainWindow::buildTitleBar(QWidget* parent)
{
    auto* bar = new ui::AppTitleBar(parent);

    auto* mark = new QLabel(bar);
    mark->setPixmap(ui::iconPixmap(ui::Icon::Brand, ui::color::Accent, 28));
    mark->setFixedSize(28, 28);
    mark->setStyleSheet(QStringLiteral("background:transparent;"));
    mark->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    auto* brand = new QLabel(QStringLiteral("LabBeam"), bar);
    brand->setProperty("role", QStringLiteral("brand"));

    auto* divider = new QFrame(bar);
    divider->setFixedSize(1, 16);
    divider->setStyleSheet(QStringLiteral("background:#DDE4EE;border:none;"));

    auto* subtitle = new QLabel(QStringLiteral("采集工作台"), bar);
    subtitle->setProperty("role", QStringLiteral("brandSub"));

    stageBadge_ = new ui::StatusPill(bar);
    stageBadge_->setObjectName(QStringLiteral("stageBadge"));
    stageBadge_->setText(QStringLiteral("阶段 1D · 多页工作台"));
    stageBadge_->setTone(ui::StatusPill::Tone::Accent);

    // 全局状态：LIVE/IDLE、录制/推流与快速停止输出（切页不中断）。
    globalLiveBadge_ = new ui::StatusPill(bar);
    globalLiveBadge_->setObjectName(QStringLiteral("globalLiveBadge"));
    globalLiveBadge_->setText(QStringLiteral("IDLE"));
    globalLiveBadge_->setTone(ui::StatusPill::Tone::Neutral);
    globalLiveBadge_->setToolTip(QStringLiteral("预览状态：LIVE 预览中 / IDLE 未预览"));

    globalRecBadge_ = new ui::StatusPill(bar);
    globalRecBadge_->setObjectName(QStringLiteral("globalRecBadge"));
    globalRecBadge_->setText(QStringLiteral("REC 00:00"));
    globalRecBadge_->setTone(ui::StatusPill::Tone::Rec);
    globalRecBadge_->setVisible(false);
    globalRecBadge_->setToolTip(QStringLiteral("输出状态：录制 / 推流进行中；切换页面不会中断"));

    stopOutputButton_ = new QPushButton(QStringLiteral("停止输出"), bar);
    stopOutputButton_->setObjectName(QStringLiteral("stopOutputButton"));
    stopOutputButton_->setIcon(ui::icon(ui::Icon::Stop, QColor(QStringLiteral("#B91C1C")), 14));
    stopOutputButton_->setIconSize(QSize(14, 14));
    stopOutputButton_->setFixedHeight(30);
    stopOutputButton_->setCursor(Qt::PointingHandCursor);
    stopOutputButton_->setToolTip(QStringLiteral("停止当前本地录制 / RTMP 推流（预览继续运行）"));
    stopOutputButton_->setAccessibleName(QStringLiteral("停止输出"));
    stopOutputButton_->setVisible(false);

    bar->addLeading(mark);
    bar->addLeading(brand);
    bar->addLeading(divider);
    bar->addLeading(subtitle);
    bar->addLeading(stageBadge_);
    bar->addTrailing(globalLiveBadge_);
    bar->addTrailing(globalRecBadge_);
    bar->addTrailing(stopOutputButton_);

    connect(bar, &ui::AppTitleBar::minimizeRequested, this, &MainWindow::showMinimized);
    connect(bar, &ui::AppTitleBar::maximizeRestoreRequested, this, [this]() {
#ifdef Q_OS_WIN
        // 使用原生 SW_MAXIMIZE/SW_RESTORE，让自绘按钮与双击标题栏、Win+↑、
        // 任务栏还原保持同一个窗口状态（IsZoomed），避免只改了尺寸但系统认为未最大化。
        if (const HWND hwnd = reinterpret_cast<HWND>(winId())) {
            ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
            if (titleBar_) {
                titleBar_->setMaximizedState(IsZoomed(hwnd) != 0);
            }
            return;
        }
#endif
        if (isMaximized()) {
            showNormal();
        } else {
            showMaximized();
        }
    });
    connect(bar, &ui::AppTitleBar::closeRequested, this, &MainWindow::close);
    return bar;
}

QFrame* MainWindow::buildPreviewCard(QWidget* parent)
{
    auto* card = makeCard(parent);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(8);

    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);

    auto* title = makeRoleLabel(QStringLiteral("实时预览"), "sectionTitle", card);
    sourceChip_ = makeRoleLabel(QStringLiteral("主屏全屏"), "chip", card);
    sizeChip_ = makeRoleLabel(QStringLiteral("—"), "chip", card);
    fpsChip_ = makeRoleLabel(QStringLiteral("目标 30 fps"), "chip", card);

    recBadge_ = new ui::StatusPill(card);
    recBadge_->setObjectName(QStringLiteral("recBadge"));
    recBadge_->setText(QStringLiteral("REC 00:00"));
    recBadge_->setTone(ui::StatusPill::Tone::Rec);
    recBadge_->setVisible(false);

    liveBadge_ = new ui::StatusPill(card);
    liveBadge_->setObjectName(QStringLiteral("liveBadge"));
    liveBadge_->setText(QStringLiteral("IDLE"));
    liveBadge_->setTone(ui::StatusPill::Tone::Neutral);

    header->addWidget(title);
    header->addSpacing(2);
    header->addWidget(sourceChip_);
    header->addWidget(sizeChip_);
    header->addWidget(fpsChip_);
    header->addStretch(1);
    header->addWidget(recBadge_);
    header->addWidget(liveBadge_);
    layout->addLayout(header);

    preview_ = new PreviewWidget(card);
    preview_->setObjectName(QStringLiteral("preview"));
    layout->addWidget(preview_, 1);
    return card;
}

QFrame* MainWindow::buildScreenCard(QWidget* parent)
{
    auto* card = makeCard(parent);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(0);

    layout->addWidget(makeRoleLabel(QStringLiteral("画面"), "sectionTitle", card));
    layout->addSpacing(8);
    layout->addWidget(makeRoleLabel(QStringLiteral("采集范围"), "fieldLabel", card));
    layout->addSpacing(5);

    auto* track = makeSegmentTrack(card);
    auto* trackLayout = new QHBoxLayout(track);
    trackLayout->setContentsMargins(3, 3, 3, 3);
    trackLayout->setSpacing(3);

    fullScreenRadio_ = new QRadioButton(QStringLiteral("主屏全屏"), track);
    fullScreenRadio_->setChecked(true);
    configureSegmentRadio(fullScreenRadio_, QStringLiteral("采集主屏全部像素（物理分辨率）；预览中点击会切换为全屏并继续预览"));
    regionRadio_ = new QRadioButton(QStringLiteral("选定区域"), track);
    // 不再另设「框选区域…」按钮：点击「选定区域」即进入框选；已选中时再次点击可重选。
    configureSegmentRadio(regionRadio_, QStringLiteral("点击后在主屏上拖拽框选/重新框选区域；预览中会先暂停，选完自动恢复"));
    trackLayout->addWidget(fullScreenRadio_, 1);
    trackLayout->addWidget(regionRadio_, 1);
    layout->addWidget(track);
    layout->addSpacing(7);

    auto* regionRow = new QHBoxLayout();
    regionRow->setContentsMargins(0, 0, 0, 0);
    regionRow->setSpacing(6);
    auto* regionIcon = new QLabel(card);
    regionIcon->setPixmap(ui::iconPixmap(ui::Icon::Crop, ui::color::Text3, 14));
    regionIcon->setFixedSize(14, 14);
    regionIcon->setStyleSheet(QStringLiteral("background:transparent;"));
    regionIcon->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    regionLabel_ = new ui::ElidedLabel(card);
    regionLabel_->setObjectName(QStringLiteral("regionLabel"));
    regionLabel_->applyFont(11, 400, false);
    regionLabel_->setTextColor(ui::color::Text3);
    regionLabel_->setText(QStringLiteral("—"));
    regionRow->addWidget(regionIcon, 0, Qt::AlignVCenter);
    regionRow->addWidget(regionLabel_, 1);
    layout->addLayout(regionRow);
    layout->addSpacing(10);

    auto* fpsRow = new QHBoxLayout();
    fpsRow->setContentsMargins(0, 0, 0, 0);
    fpsRow->setSpacing(8);
    fpsRow->addWidget(makeRoleLabel(QStringLiteral("目标帧率"), "fieldLabel", card));
    fpsRow->addStretch(1);
    fpsCombo_ = new ui::FluentComboBox(card);
    fpsCombo_->setObjectName(QStringLiteral("fpsCombo"));
    fpsCombo_->addItem(QStringLiteral("30 fps"), 30);
    fpsCombo_->addItem(QStringLiteral("60 fps"), 60);
    fpsCombo_->addItem(QStringLiteral("120 fps"), 120);
    fpsCombo_->setFixedWidth(108);
    fpsCombo_->setToolTip(QStringLiteral("采集节拍的目标帧率：30 / 60 / 120 fps；实际帧率以实测值为准"));
    fpsRow->addWidget(fpsCombo_, 0);
    layout->addLayout(fpsRow);
    return card;
}

QFrame* MainWindow::buildOutputCard(QWidget* parent)
{
    auto* card = makeCard(parent);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(0);

    layout->addWidget(makeRoleLabel(QStringLiteral("输出"), "sectionTitle", card));
    layout->addSpacing(8);

    // 输出目标分段（本地 FLV / RTMP 推流）；RTMP 不可用时在旁边
    // 显示 "1C" 标签。
    auto* targetRow = new QHBoxLayout();
    targetRow->setContentsMargins(0, 0, 0, 0);
    targetRow->setSpacing(6);
    auto* targetTrack = makeSegmentTrack(card);
    auto* targetLayout = new QHBoxLayout(targetTrack);
    targetLayout->setContentsMargins(3, 3, 3, 3);
    targetLayout->setSpacing(3);
    outputLocalRadio_ = new QRadioButton(QStringLiteral("本地 FLV"), targetTrack);
    outputLocalRadio_->setChecked(true);
    configureSegmentRadio(outputLocalRadio_, QStringLiteral("录制 H.264（+ AAC）到本地 FLV 文件"));
    outputRtmpRadio_ = new QRadioButton(QStringLiteral("RTMP 推流"), targetTrack);
    configureSegmentRadio(outputRtmpRadio_, QStringLiteral("RTMP 推流到 MediaMTX"));
    targetLayout->addWidget(outputLocalRadio_, 1);
    targetLayout->addWidget(outputRtmpRadio_, 1);
    targetRow->addWidget(targetTrack, 1);

    rtmpTag_ = new QLabel(QStringLiteral("1C"), card);
    rtmpTag_->setProperty("role", QStringLiteral("tag"));
    rtmpTag_->setAlignment(Qt::AlignCenter);
    rtmpTag_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    targetRow->addWidget(rtmpTag_, 0, Qt::AlignVCenter);
    layout->addLayout(targetRow);
    layout->addSpacing(8);

    outputStack_ = new QStackedWidget(card);
    outputStack_->setObjectName(QStringLiteral("outputStack"));
    outputStack_->setStyleSheet(QStringLiteral("QStackedWidget#outputStack { background: transparent; border: none; }"));
    outputStack_->setFixedHeight(78);
    outputStack_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    // ---- 本地 FLV 页
    localOutputPage_ = new QWidget(outputStack_);
    auto* localLayout = new QVBoxLayout(localOutputPage_);
    localLayout->setContentsMargins(0, 0, 0, 0);
    localLayout->setSpacing(6);
    localLayout->addWidget(makeRoleLabel(QStringLiteral("保存位置"), "fieldLabel", localOutputPage_));

    recordPathEdit_ = new QLineEdit(localOutputPage_);
    recordPathEdit_->setObjectName(QStringLiteral("recordPathEdit"));
    recordPathEdit_->setPlaceholderText(QStringLiteral("FLV 输出路径，例如 D:\\videos\\labbeam.flv"));
    recordPathEdit_->setClearButtonEnabled(true);
    recordPathEdit_->setFixedHeight(36);
    recordPathEdit_->setToolTip(QStringLiteral("本地 FLV 输出文件；录制时写入，停止录制或停止预览时完成封装"));

    browseButton_ = new QPushButton(localOutputPage_);
    browseButton_->setObjectName(QStringLiteral("browseButton"));
    browseButton_->setProperty("variant", QStringLiteral("icon"));
    browseButton_->setIcon(ui::icon(ui::Icon::Folder, ui::color::Text2, 16));
    browseButton_->setIconSize(QSize(16, 16));
    browseButton_->setFixedSize(36, 36);
    browseButton_->setCursor(Qt::PointingHandCursor);
    browseButton_->setToolTip(QStringLiteral("选择本地 FLV 保存位置"));
    browseButton_->setAccessibleName(QStringLiteral("选择本地 FLV 保存位置"));

    auto* pathRow = new QHBoxLayout();
    pathRow->setContentsMargins(0, 0, 0, 0);
    pathRow->setSpacing(8);
    pathRow->addWidget(recordPathEdit_, 1);
    pathRow->addWidget(browseButton_, 0);
    localLayout->addLayout(pathRow);
    localLayout->addStretch(1);

    // ---- RTMP 页
    rtmpOutputPage_ = new QWidget(outputStack_);
    auto* rtmpLayout = new QVBoxLayout(rtmpOutputPage_);
    rtmpLayout->setContentsMargins(0, 0, 0, 0);
    rtmpLayout->setSpacing(4);
    rtmpLayout->addWidget(makeRoleLabel(QStringLiteral("房间 / 推流地址"), "fieldLabel", rtmpOutputPage_));

    rtmpTargetEdit_ = new QLineEdit(rtmpOutputPage_);
    rtmpTargetEdit_->setObjectName(QStringLiteral("rtmpTargetEdit"));
    rtmpTargetEdit_->setPlaceholderText(QStringLiteral("房间号或完整 rtmp:// 地址，如 demo"));
    rtmpTargetEdit_->setClearButtonEnabled(true);
    rtmpTargetEdit_->setFixedHeight(36);
    rtmpTargetEdit_->setToolTip(QStringLiteral("输入房间号（字母、数字、_、-，1–32 位）或完整 rtmp(s):// 地址；房间号解析为 rtmp://127.0.0.1:1935/room_<房间>"));

    rtmpResolvedLabel_ = new ui::ElidedLabel(rtmpOutputPage_);
    rtmpResolvedLabel_->setObjectName(QStringLiteral("rtmpResolvedLabel"));
    rtmpResolvedLabel_->applyFont(11, 400, false);
    rtmpResolvedLabel_->setTextColor(ui::color::Text3);
    rtmpResolvedLabel_->setText(QStringLiteral("→ 输入房间号或完整 RTMP 地址，如 demo"));

    rtmpLayout->addWidget(rtmpTargetEdit_);
    rtmpLayout->addWidget(rtmpResolvedLabel_);
    rtmpLayout->addStretch(1);

    outputStack_->addWidget(localOutputPage_);
    outputStack_->addWidget(rtmpOutputPage_);
    outputStack_->setCurrentWidget(localOutputPage_);
    layout->addWidget(outputStack_);
    layout->addSpacing(8);

    auto* divider = new QFrame(card);
    divider->setObjectName(QStringLiteral("divider"));
    divider->setFixedHeight(1);
    layout->addWidget(divider);
    layout->addSpacing(8);

    // ---- 麦克风行
    auto* micRow = new QHBoxLayout();
    micRow->setContentsMargins(0, 0, 0, 0);
    micRow->setSpacing(6);
    auto* micIcon = new QLabel(card);
    micIcon->setPixmap(ui::iconPixmap(ui::Icon::Mic, ui::color::Text2, 16));
    micIcon->setFixedSize(16, 16);
    micIcon->setStyleSheet(QStringLiteral("background:transparent;"));
    micIcon->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    micRow->addWidget(micIcon);
    micRow->addWidget(makeRoleLabel(QStringLiteral("麦克风"), "fieldLabel", card));
    micRow->addStretch(1);
    micSwitch_ = new ui::ToggleSwitch(card);
    micSwitch_->setObjectName(QStringLiteral("micSwitch"));
    micSwitch_->setChecked(true);
    micSwitch_->setToolTip(QStringLiteral("开启后随录制/推流采集麦克风（48 kHz 立体声 → AAC 128 kbps）；输出中不可切换"));
    micSwitch_->setAccessibleName(QStringLiteral("麦克风开关"));
    micRow->addWidget(micSwitch_, 0, Qt::AlignVCenter);
    layout->addLayout(micRow);
    layout->addSpacing(3);

    auto* micCaptionRow = new QHBoxLayout();
    micCaptionRow->setContentsMargins(0, 0, 0, 0);
    micCaptionRow->setSpacing(8);
    micStatusLabel_ = new ui::ElidedLabel(card);
    micStatusLabel_->setObjectName(QStringLiteral("micStatusLabel"));
    micStatusLabel_->applyFont(11, 400, false);
    micStatusLabel_->setTextColor(ui::color::Text3);
    micStatusLabel_->setText(QStringLiteral("录制时采集 · 48 kHz 立体声 · AAC 128 kbps"));
    audioMeter_ = new ui::LevelMeter(card);
    audioMeter_->setObjectName(QStringLiteral("audioMeter"));
    audioMeter_->setVisible(false);
    micCaptionRow->addWidget(micStatusLabel_, 1);
    micCaptionRow->addWidget(audioMeter_, 0);
    layout->addLayout(micCaptionRow);
    return card;
}

QFrame* MainWindow::buildControlCard(QWidget* parent)
{
    auto* card = makeCard(parent);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(14, 11, 14, 12);
    layout->setSpacing(6);

    startStopButton_ = new QPushButton(QStringLiteral("开始预览"), card);
    startStopButton_->setObjectName(QStringLiteral("primaryButton"));
    startStopButton_->setIcon(ui::icon(ui::Icon::Play, QColor(QStringLiteral("#FFFFFF")), 16));
    startStopButton_->setIconSize(QSize(16, 16));
    startStopButton_->setFixedHeight(38);
    startStopButton_->setCursor(Qt::PointingHandCursor);
    startStopButton_->setToolTip(QStringLiteral("开始或停止本地预览"));

    recordButton_ = new QPushButton(QStringLiteral("开始录制 FLV"), card);
    recordButton_->setObjectName(QStringLiteral("recordButton"));
    recordButton_->setIcon(ui::icon(ui::Icon::Record, ui::color::Danger, 16));
    recordButton_->setIconSize(QSize(16, 16));
    recordButton_->setFixedHeight(38);
    recordButton_->setCursor(Qt::PointingHandCursor);
    recordButton_->setToolTip(QStringLiteral("开始/停止本地 FLV 录制；如果预览未运行会先启动预览"));

    recordStatus_ = new QLabel(QStringLiteral("未录制"), card);
    recordStatus_->setObjectName(QStringLiteral("recordStatus"));
    recordStatus_->setWordWrap(true);
    recordStatus_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    recordStatus_->setMinimumHeight(16);

    layout->addWidget(startStopButton_);
    layout->addWidget(recordButton_);
    layout->addWidget(recordStatus_);
    return card;
}

QWidget* MainWindow::buildRail(QWidget* parent)
{
    auto* rail = new QWidget(parent);
    rail->setObjectName(QStringLiteral("rail"));
    rail->setFixedWidth(300);

    auto* railLayout = new QVBoxLayout(rail);
    railLayout->setContentsMargins(0, 0, 0, 0);
    railLayout->setSpacing(12);

    auto* scroll = new QScrollArea(rail);
    scroll->setObjectName(QStringLiteral("railScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->viewport()->setObjectName(QStringLiteral("railViewport"));
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setStyleSheet(QStringLiteral(
        "QScrollArea#railScroll { background: transparent; border: none; }"
        "QWidget#railViewport { background: transparent; }"
        "QWidget#railScrollContent { background: transparent; }"));

    auto* content = new QWidget();
    content->setObjectName(QStringLiteral("railScrollContent"));
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(12);
    contentLayout->addWidget(buildScreenCard(content));
    contentLayout->addWidget(buildOutputCard(content));
    contentLayout->addStretch(1);
    scroll->setWidget(content);

    railLayout->addWidget(scroll, 1);
    railLayout->addWidget(buildControlCard(rail), 0);
    return rail;
}

void MainWindow::wireSignals()
{
    connect(tabBar_, &ui::AppTabBar::currentChanged, pages_, &QStackedWidget::setCurrentIndex);
    connect(stopOutputButton_, &QPushButton::clicked, this, [this]() {
        if (activePipeline_) {
            stopRecording(false);
        }
    });
    connect(startStopButton_, &QPushButton::clicked, this, &MainWindow::togglePreview);
    // 「选定区域」既是模式按钮也是唯一入口：点击即框选（已选中时再点可重选）。
    // 用 pressed 记录点击前的模式，供取消时恢复；用 clicked 而不是 toggled，
    // 保证已激活时再次点击仍能重新框选。
    connect(regionRadio_, &QRadioButton::pressed, this, [this]() {
        regionWasSelectedBeforeClick_ = regionRadio_->isChecked();
    });
    connect(regionRadio_, &QRadioButton::clicked, this, &MainWindow::onRegionRadioClicked);
    connect(browseButton_, &QPushButton::clicked, this, &MainWindow::onBrowseRecordPath);
    connect(recordButton_, &QPushButton::clicked, this, &MainWindow::toggleRecording);

    connect(fullScreenRadio_, &QRadioButton::toggled, this, [this](bool checked) {
        if (!checked || activePipeline_) {
            return;
        }
        if (regionSelector_ && regionSelector_->isVisible()) {
            return;
        }
        updateRegionLabel();
        if (running_ || capturer_->isRunning()) {
            // 预览中切回全屏：先停再以全屏重启，保持预览继续。
            stopPreview();
            startPreview();
        } else {
            resetMetricsIdle(); // 来源变化时清除上一次运行的数值
        }
    });
    connect(fpsCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        updateFooter();
        if (!running_) {
            resetMetricsIdle(); // 新目标下不显示旧的帧率数值
        }
    });

    connect(outputLocalRadio_, &QRadioButton::toggled, this, [this](bool checked) {
        if (!checked) {
            return;
        }
        if (outputStack_ && localOutputPage_) {
            outputStack_->setCurrentWidget(localOutputPage_);
        }
        updateRtmpResolved();
        updateRecordingUi();
        metrics_.updateContext(buildMetricInputs(CaptureStats{}, nullptr, false));
        refreshMetricCards();
    });
    connect(outputRtmpRadio_, &QRadioButton::toggled, this, [this](bool checked) {
        if (!checked) {
            return;
        }
        if (outputStack_ && rtmpOutputPage_) {
            outputStack_->setCurrentWidget(rtmpOutputPage_);
        }
        updateRtmpResolved();
        updateRecordingUi();
        metrics_.updateContext(buildMetricInputs(CaptureStats{}, nullptr, false));
        refreshMetricCards();
    });
    connect(rtmpTargetEdit_, &QLineEdit::textChanged, this, [this](const QString&) { updateRtmpResolved(); });

    connect(micSwitch_, &QCheckBox::toggled, this, [this](bool checked) {
        audioEnabled_ = checked;
        updateMicUi();
        updateFooter();
        metrics_.updateContext(buildMetricInputs(CaptureStats{}, nullptr, false));
        refreshMetricCards();
    });
}

// ===========================================================================
// 状态 / 标签（保留既有行为，更新呈现）
// ===========================================================================

void MainWindow::applyInitialOptions(const StartOptions& options)
{
    const int index = fpsCombo_->findData(options.fps);
    fpsCombo_->setCurrentIndex(index >= 0 ? index : fpsCombo_->findData(30));

    audioEnabled_ = options.audioEnabled;
    const QString recordPath = options.recordPath.trimmed().isEmpty() ? defaultRecordingPath()
                                                                       : options.recordPath.trimmed();
    recordPathEdit_->setText(QDir::toNativeSeparators(recordPath));
    recordPathEdit_->setCursorPosition(0);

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
    updateRtmpResolved();
    updateMicUi();
    updateFooter();
    resetMetricsIdle();
}

void MainWindow::applyRunningState(bool running)
{
    running_ = running;

    // 预览中可以更改采集范围（选区域时会短暂暂停并自动恢复）；
    // 只有录制/推流进行中才禁用范围切换，避免动到已启动的输出管线。
    updateRegionControlsEnabled();
    fpsCombo_->setEnabled(!running);

    if (running) {
        startStopButton_->setText(QStringLiteral("停止预览"));
        startStopButton_->setIcon(ui::icon(ui::Icon::Stop, QColor(QStringLiteral("#FFFFFF")), 16));
        startStopButton_->setToolTip(QStringLiteral("停止预览（若正在录制/推流会先完成收尾）"));
    } else {
        startStopButton_->setText(QStringLiteral("开始预览"));
        startStopButton_->setIcon(ui::icon(ui::Icon::Play, QColor(QStringLiteral("#FFFFFF")), 16));
        startStopButton_->setToolTip(QStringLiteral("开始或停止本地预览"));
    }
    startStopButton_->setIconSize(QSize(16, 16));

    if (liveBadge_) {
        liveBadge_->setText(running ? QStringLiteral("LIVE") : QStringLiteral("IDLE"));
        liveBadge_->setTone(running ? ui::StatusPill::Tone::Live : ui::StatusPill::Tone::Neutral);
    }
    if (globalLiveBadge_) {
        globalLiveBadge_->setText(running ? QStringLiteral("LIVE") : QStringLiteral("IDLE"));
        globalLiveBadge_->setTone(running ? ui::StatusPill::Tone::Live : ui::StatusPill::Tone::Neutral);
    }
    if (preview_) {
        preview_->setRunning(running);
    }
    if (!running && recBadge_) {
        recBadge_->setVisible(false);
    }
    updatePreviewMeta();
}

void MainWindow::updateRegionControlsEnabled()
{
    const bool canChange = activePipeline_ == nullptr;
    if (fullScreenRadio_) {
        fullScreenRadio_->setEnabled(canChange);
        fullScreenRadio_->setToolTip(canChange
                                         ? QStringLiteral("采集主屏全部像素（物理分辨率）；预览中点击会切换为全屏并继续预览")
                                         : QStringLiteral("录制/推流中不可切换采集范围；停止输出后可更改"));
    }
    if (regionRadio_) {
        regionRadio_->setEnabled(canChange);
        regionRadio_->setToolTip(canChange
                                     ? QStringLiteral("点击后在主屏上拖拽框选/重新框选区域；预览中会先暂停，选完自动恢复")
                                     : QStringLiteral("录制/推流中不可更改采集区域；停止输出后可重新框选"));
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
            regionLabel_->setToolTip(QStringLiteral("点击上方「选定区域」在主屏上拖拽选择采集区域"));
        } else {
            regionLabel_->setText(QStringLiteral("区域 %1 × %2 @ (%3, %4)")
                                      .arg(regionPhysical_.width())
                                      .arg(regionPhysical_.height())
                                      .arg(regionPhysical_.x())
                                      .arg(regionPhysical_.y()));
            regionLabel_->setToolTip(QStringLiteral("选定区域（物理像素）：%1 × %2 @ (%3, %4)；点击上方「选定区域」可重新框选")
                                         .arg(regionPhysical_.width())
                                         .arg(regionPhysical_.height())
                                         .arg(regionPhysical_.x())
                                         .arg(regionPhysical_.y()));
        }
    } else {
        regionLabel_->setText(QStringLiteral("%1 × %2").arg(physicalFull_.width()).arg(physicalFull_.height()));
        regionLabel_->setToolTip(QStringLiteral("主屏全屏（物理像素 %1 × %2）；点击上方「选定区域」可框选区域")
                                     .arg(physicalFull_.width())
                                     .arg(physicalFull_.height()));
    }
    updatePreviewMeta();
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

bool MainWindow::isRtmpMode() const
{
    return outputRtmpRadio_ && outputRtmpRadio_->isChecked();
}

QString MainWindow::resolveRtmpUrl(const QString& roomOrUrl) const
{
    const QString trimmed = roomOrUrl.trimmed();
    if (isRtmpOutputUrl(trimmed)) {
        return trimmed;
    }
    return QString::fromLatin1(kRtmpBase) + QStringLiteral("room_") + trimmed;
}

void MainWindow::updateStageBadge()
{
    if (stageBadge_) {
        stageBadge_->setText(rtmpAvailable_ ? QStringLiteral("阶段 1D · 多页工作台")
                                            : QStringLiteral("阶段 1B · 本地 FLV"));
    }
    setWindowTitle(rtmpAvailable_ ? QStringLiteral("LabBeam 采集工作台（阶段 1D）")
                                  : QStringLiteral("LabBeam 采集工作台（阶段 1B）"));
}

void MainWindow::setRtmpAvailable(bool available)
{
    rtmpAvailable_ = available;
    if (!available && outputRtmpRadio_ && outputRtmpRadio_->isChecked() && !activePipeline_) {
        {
            QSignalBlocker blocker(outputLocalRadio_);
            outputLocalRadio_->setChecked(true);
        }
        if (outputStack_ && localOutputPage_) {
            outputStack_->setCurrentWidget(localOutputPage_);
        }
    }
    updateStageBadge();
    if (!startStopButton_) {
        return;
    }
    updateOutputTargetsEnabled();
    updateRecordingUi();
    updateRtmpResolved();
    if (fpsCombo_) {
        metrics_.updateContext(buildMetricInputs(CaptureStats{}, nullptr, false));
        refreshMetricCards();
    }
    qInfo().noquote() << QStringLiteral("RTMP output target %1")
                             .arg(available ? QStringLiteral("enabled") : QStringLiteral("disabled"));
}

void MainWindow::updatePreviewMeta()
{
    if (!sourceChip_) {
        return;
    }
    QString source = QStringLiteral("主屏全屏");
    QSize dims = physicalFull_.size();
    if (regionRadio_ && regionRadio_->isChecked()) {
        source = QStringLiteral("选定区域");
        dims = regionPhysical_.size();
    }
    if (shownStats_.width > 0 && shownStats_.height > 0) {
        dims = QSize(shownStats_.width, shownStats_.height);
    }
    sourceChip_->setText(source);
    sizeChip_->setText(dims.isValid() && dims.width() > 0 && dims.height() > 0
                           ? QStringLiteral("%1 × %2").arg(dims.width()).arg(dims.height())
                           : QStringLiteral("—"));
    fpsChip_->setText(QStringLiteral("目标 %1 fps").arg(currentFps()));
}

void MainWindow::updateOutputTargetsEnabled()
{
    const bool recording = activePipeline_ != nullptr;
    if (outputLocalRadio_) {
        outputLocalRadio_->setEnabled(!recording);
    }
    if (outputRtmpRadio_) {
        outputRtmpRadio_->setEnabled(rtmpAvailable_ && !recording);
        outputRtmpRadio_->setToolTip(rtmpAvailable_
                                         ? QStringLiteral("RTMP 推流到 MediaMTX（房间号解析为 rtmp://127.0.0.1:1935/room_<房间>）")
                                         : QStringLiteral("RTMP 推流能力未启用（后端未就绪）"));
    }
    if (rtmpTag_) {
        rtmpTag_->setVisible(!rtmpAvailable_);
        rtmpTag_->setToolTip(rtmpAvailable_ ? QString() : QStringLiteral("RTMP 推流能力未启用"));
    }
    if (rtmpTargetEdit_) {
        rtmpTargetEdit_->setEnabled(rtmpAvailable_ && !recording && isRtmpMode());
    }
}

void MainWindow::updateRtmpResolved()
{
    if (!rtmpResolvedLabel_ || !rtmpTargetEdit_) {
        return;
    }
    const QString raw = rtmpTargetEdit_->text().trimmed();
    if (raw.isEmpty()) {
        rtmpResolvedLabel_->setText(QStringLiteral("→ 输入房间号或完整 RTMP 地址，如 demo"));
        rtmpResolvedLabel_->setTextColor(ui::color::Text3);
        rtmpResolvedLabel_->setToolTip(QStringLiteral("输入房间号（字母、数字、_、-，1–32 位）或完整 rtmp(s):// 地址；房间号解析为 rtmp://127.0.0.1:1935/room_<房间>"));
        return;
    }
    if (isRtmpOutputUrl(raw) || isValidRoomId(raw)) {
        const QString url = resolveRtmpUrl(raw);
        rtmpResolvedLabel_->setText(QStringLiteral("→ %1").arg(url));
        rtmpResolvedLabel_->setTextColor(ui::color::Text3);
        rtmpResolvedLabel_->setToolTip(QStringLiteral("推流地址：%1").arg(url));
    } else {
        const QString hint = QStringLiteral("房间号仅支持字母、数字、_、-（1–32 位）或完整 URL");
        rtmpResolvedLabel_->setText(hint);
        rtmpResolvedLabel_->setTextColor(ui::color::WarningInk);
        rtmpResolvedLabel_->setToolTip(QStringLiteral("房间号仅支持字母、数字、_、-（1–32 位），或输入完整 rtmp(s):// 地址"));
    }
}

void MainWindow::updateMicUi()
{
    if (!micStatusLabel_ || !micSwitch_) {
        return;
    }
    const bool outputActive = activePipeline_ != nullptr;
    QString caption;
    QColor tone = ui::color::Text3;
    QString tip;
    bool meterVisible = false;

    if (outputActive) {
        const MediaPipelineStats stats = activePipeline_->stats();
        if (stats.audioActive) {
            const quint64 audioDrops = stats.audioPcmDropped + stats.audioPacketsDropped;
            caption = QStringLiteral("采集中 · AAC 128k · 音频丢 %1").arg(audioDrops);
            tip = stats.audioDevice.isEmpty() ? QStringLiteral("麦克风采集中")
                                              : QStringLiteral("输入设备：%1").arg(stats.audioDevice);
            meterVisible = true;
        } else if (stats.audioRequested) {
            caption = QStringLiteral("麦克风不可用 · 仅视频");
            tone = ui::color::WarningInk;
            tip = stats.audioError.isEmpty() ? QStringLiteral("麦克风启动失败，录制/推流继续但仅包含视频")
                                             : stats.audioError;
        } else {
            caption = QStringLiteral("已关闭 · 仅视频");
        }
    } else if (audioEnabled_) {
        caption = QStringLiteral("录制时采集 · 48 kHz 立体声 · AAC 128 kbps");
        tip = QStringLiteral("开启后，录制/推流时采集 48 kHz 立体声 PCM 并编码为 AAC 128 kbps");
    } else {
        caption = QStringLiteral("已关闭 · 仅视频");
        tip = QStringLiteral("麦克风已关闭（--no-audio 或手动关闭），输出仅包含视频");
    }

    micStatusLabel_->setText(caption);
    micStatusLabel_->setTextColor(tone);
    micStatusLabel_->setToolTip(tip);

    if (audioMeter_) {
        audioMeter_->setVisible(meterVisible);
        if (!meterVisible) {
            audioMeter_->setLevel(0.0);
        }
    }
    audioMeterActive_ = meterVisible;
    if (!meterVisible) {
        audioMeterLevel_ = 0.0;
        audioMeterTick_ = 0;
    }

    {
        QSignalBlocker blocker(micSwitch_);
        micSwitch_->setChecked(audioEnabled_);
        micSwitch_->setEnabled(!outputActive);
    }
    micSwitch_->setToolTip(outputActive ? QStringLiteral("输出进行中不可切换麦克风；停止后可在下次录制/推流前修改")
                                        : QStringLiteral("开启后随录制/推流采集麦克风（48 kHz 立体声 → AAC 128 kbps）"));
}

void MainWindow::updateAudioMeter()
{
    if (!audioMeter_) {
        return;
    }
    if (!audioMeterActive_ || !activePipeline_) {
        audioMeterTick_ = 0;
        return;
    }
    // 约 30 Hz：用真实的原子值 audioLevel 重绘小电平表；不新增
    // 定时器或线程（复用现有的 16 ms 预览定时器）。
    if (++audioMeterTick_ < 2) {
        return;
    }
    audioMeterTick_ = 0;
    const double peak = activePipeline_->stats().audioLevel;
    const double db = peak > 0.0 ? 20.0 * std::log10(std::max(peak, 1e-4)) : -100.0;
    const double target = std::clamp((db + 60.0) / 60.0, 0.0, 1.0);
    if (target > audioMeterLevel_) {
        audioMeterLevel_ = target; // 快速上升
    } else {
        audioMeterLevel_ += (target - audioMeterLevel_) * 0.22; // 缓慢衰减
    }
    audioMeter_->setLevel(audioMeterLevel_);
}

// ===========================================================================
// 预览控制（既有逻辑）
// ===========================================================================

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
        return; // 绝不采集选区遮罩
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

    if (infoBar_ && infoBar_->hasError()) {
        infoBar_->clear();
    }
    applyRunningState(true);
    previewTimer_.start();
    statsTimer_.start();
    logTimer_.start();
    shownStats_ = CaptureStats{};
    updatePreviewMeta();

    // 新的运行：清空历史，对初始（通常为空）状态采样一次，
    // 并重新开始 1 Hz 采样节拍。
    metricSampleClock_.restart();
    metrics_.reset(buildMetricInputs(CaptureStats{}, nullptr, false));
    sampleMetricsNow();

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

    // 先收尾本地录制 / RTMP 推流：封装器必须在采集线程仍可能产帧时
    // 完成排空并关闭输出。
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
    finishCaptureMetrics(finalStats);
    qInfo().noquote() << QStringLiteral("Preview stopped: frames=%1 attempts=%2 failures=%3 elapsed=%4s avg_fps=%5 avg_capture_ms=%6")
                             .arg(finalStats.frames)
                             .arg(finalStats.attempts)
                             .arg(finalStats.failures)
                             .arg(finalStats.elapsedSeconds, 0, 'f', 2)
                             .arg(finalStats.averageFps, 0, 'f', 2)
                             .arg(finalStats.averageCaptureMs, 0, 'f', 2);
    statusBar()->showMessage(QStringLiteral("预览已停止"), 2000);
}

void MainWindow::onRegionRadioClicked()
{
    // 预览中也可以重选区域：先停预览（避免把选区遮罩采进画面），
    // 选区确认后自动按新区域重新开始预览；取消则恢复原模式和预览。
    if (!regionSelector_ || regionSelector_->isVisible() || activePipeline_) {
        return;
    }
    const bool wasRegionMode = regionWasSelectedBeforeClick_;
    const bool wasRunning = running_ || capturer_->isRunning();
    resumePreviewAfterRegionSelection_ = wasRunning;
    revertToFullscreenOnCancel_ = !wasRegionMode;
    if (wasRunning) {
        stopPreview();
    }
    beginRegionSelection();
    statusBar()->showMessage(wasRunning
                                 ? QStringLiteral("预览已暂停；拖动鼠标框选新区域，按 Esc 取消并恢复预览")
                                 : QStringLiteral("在屏幕上拖动鼠标框选采集区域，按 Esc 取消"),
                             0);
}

void MainWindow::beginRegionSelection()
{
    if (!regionSelector_) {
        return;
    }
    regionSelector_->begin();
}

void MainWindow::onRegionSelected(const QRect& localLogicalRect)
{
    const QRect physical = toPhysicalRegion(localLogicalRect).intersected(physicalFull_);
    if (physical.width() < kMinRegionSize || physical.height() < kMinRegionSize) {
        qWarning().noquote() << "Selected region is too small:" << localLogicalRect << "physical=" << physical;
        statusBar()->showMessage(QStringLiteral("所选区域过小，已取消"), 3000);
        // 过小按取消处理：恢复原模式，并在之前正在预览时恢复预览。
        const bool resumePreview = resumePreviewAfterRegionSelection_;
        resumePreviewAfterRegionSelection_ = false;
        if (revertToFullscreenOnCancel_) {
            QSignalBlocker blocker(fullScreenRadio_);
            fullScreenRadio_->setChecked(true);
        } else {
            QSignalBlocker blocker(regionRadio_);
            regionRadio_->setChecked(true);
        }
        revertToFullscreenOnCancel_ = false;
        updateRegionLabel();
        if (resumePreview) {
            startPreview();
        }
        return;
    }

    revertToFullscreenOnCancel_ = false;
    resumePreviewAfterRegionSelection_ = false;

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
    const bool resumePreview = resumePreviewAfterRegionSelection_;
    resumePreviewAfterRegionSelection_ = false;
    statusBar()->showMessage(QStringLiteral("已取消区域选择"), 2500);
    qInfo() << "Region selection canceled";

    // 恢复点击「选定区域」前的模式（全屏或原有区域）与该区域信息。
    if (revertToFullscreenOnCancel_) {
        QSignalBlocker blocker(fullScreenRadio_);
        fullScreenRadio_->setChecked(true);
    } else {
        QSignalBlocker blocker(regionRadio_);
        regionRadio_->setChecked(true);
    }
    revertToFullscreenOnCancel_ = false;
    updateRegionLabel();

    if (resumePreview) {
        startPreview();
        statusBar()->showMessage(QStringLiteral("已取消区域选择，已恢复预览"), 2500);
    }
}

QString MainWindow::defaultRecordingPath() const
{
    // AppLocalDataLocation（本机为 LocalLow\LabBeam\LabBeamCapture）的
    // 可写性与日志文件所在环境一致。在本机测试中，代理启动的进程
    // 通过 FFmpeg 文件协议写入 Videos/Downloads/Temp 被拒，而该目录
    // 和工作区可写。用户仍可浏览选择任意可写位置。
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

// ===========================================================================
// 输出控制（本地 FLV 或 RTMP；保留既有流程，并感知输出目标）
// ===========================================================================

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

    const bool rtmp = isRtmpMode();
    const QString failureTitle = rtmp ? QStringLiteral("无法开始推流") : QStringLiteral("无法开始录制");
    QString outputUrl;
    if (rtmp) {
        const QString raw = rtmpTargetEdit_->text().trimmed();
        if (raw.isEmpty()) {
            showError(failureTitle, QStringLiteral("请填写房间号或 RTMP 推流地址。"));
            rtmpTargetEdit_->setFocus();
            return;
        }
        if (!isRtmpOutputUrl(raw) && !isValidRoomId(raw)) {
            showError(failureTitle, QStringLiteral("房间号仅支持字母、数字、_、-（1–32 位），或输入完整 rtmp(s):// 地址。"));
            rtmpTargetEdit_->setFocus();
            return;
        }
        outputUrl = resolveRtmpUrl(raw);
        updateRtmpResolved();
    } else {
        QString outputPath = recordPathEdit_->text().trimmed();
        if (outputPath.isEmpty()) {
            showError(failureTitle, QStringLiteral("请填写本地 FLV 输出路径。"));
            recordPathEdit_->setFocus();
            return;
        }
        if (!outputPath.endsWith(QStringLiteral(".flv"), Qt::CaseInsensitive)) {
            outputPath += QStringLiteral(".flv");
            recordPathEdit_->setText(QDir::toNativeSeparators(outputPath));
            recordPathEdit_->setCursorPosition(0);
        }
        outputUrl = outputPath;
    }

    const QRect region = currentPhysicalRegion();
    if (region.width() < kMinRegionSize || region.height() < kMinRegionSize) {
        showError(failureTitle,
                  QStringLiteral("没有可用的采集区域，请先选择主屏全屏或重新框选区域。"));
        return;
    }

    MediaPipelineConfig config;
    config.outputUrl = outputUrl;
    config.inputWidth = region.width();
    config.inputHeight = region.height();
    config.outputWidth = kOutputWidth;
    config.outputHeight = kOutputHeight;
    config.fps = currentFps();
    config.bitrateKbps = kVideoBitrateKbps;
    config.audioEnabled = audioEnabled_;
    config.audioBitrateKbps = kAudioBitrateKbps;
    config.rawQueueCapacity = 8;
    config.packetQueueCapacity = 32;

    auto pipeline = std::make_shared<MediaPipeline>(config);
    QString error;
    if (!pipeline->start(&error)) {
        qWarning().noquote() << (rtmp ? "Failed to start RTMP pipeline:" : "Failed to start local recording pipeline:")
                             << error;
        showError(failureTitle, error.isEmpty() ? (rtmp ? QStringLiteral("RTMP/FLV 推流管线启动失败。")
                                                        : QStringLiteral("H.264/FLV 管线启动失败。"))
                                                : error);
        return;
    }

    activePipeline_ = pipeline;
    pipelineHub_->setPipeline(pipeline);
    if (infoBar_ && infoBar_->hasError()) {
        infoBar_->clear();
    }
    setBoolStyleProperty(recordStatus_, "saved", false);
    setBoolStyleProperty(recordStatus_, "error", false);
    recordStatus_->setText(rtmp ? QStringLiteral("推流中…") : QStringLiteral("录制中…"));
    updateRecordingUi();

    if (!running_ && !capturer_->isRunning()) {
        startPreview();
        if (!running_) {
            // startPreview() 已经显示了采集错误。管线可能留下空文件或
            // 部分文件；把本次会话标记为未录制。
            pipelineHub_->setPipeline(nullptr);
            activePipeline_->stop();
            activePipeline_.reset();
            updateRecordingUi();
            setBoolStyleProperty(recordStatus_, "error", false);
            setBoolStyleProperty(recordStatus_, "saved", false);
            recordStatus_->setText(QStringLiteral("未录制"));
            updateMicUi();
            resetMetricsIdle();
            return;
        }
    }

    // 阶段 1D：管线已启动且预览已就绪，开始记录输出会话。
    {
        OutputSession session;
        session.kind = rtmp ? OutputKind::Rtmp : OutputKind::LocalFlv;
        session.target = outputUrl;
        session.captureWidth = region.width();
        session.captureHeight = region.height();
        session.fps = config.fps;
        session.outputWidth = kOutputWidth;
        session.outputHeight = kOutputHeight;
        activeOutputSessionId_ = outputHistory_.begin(session);
        if (const OutputSession* stored = outputHistory_.find(activeOutputSessionId_)) {
            activeOutputSession_ = *stored;
        } else {
            activeOutputSession_ = session;
            activeOutputSession_.id = activeOutputSessionId_;
        }
        activeOutputSession_.error.clear();
        saveOutputHistory();
        if (outputsPage_) {
            outputsPage_->refresh();
        }
    }

    if (rtmp) {
        qInfo().noquote() << QStringLiteral("RTMP push started: output=%1 region=%2,%3 %4x%5 target=%6 fps codec=h264/aac output=1280x720 bitrate=2500kbps audio=%7")
                                 .arg(outputUrl)
                                 .arg(region.x())
                                 .arg(region.y())
                                 .arg(region.width())
                                 .arg(region.height())
                                 .arg(config.fps)
                                 .arg(audioEnabled_ ? 1 : 0);
        statusBar()->showMessage(QStringLiteral("推流中…"), 2000);
    } else {
        qInfo().noquote() << QStringLiteral("Local recording started: output=%1 region=%2,%3 %4x%5 target=%6 fps codec=h264/FLV output=1280x720 bitrate=2500kbps raw_queue=8 packet_queue=32")
                                 .arg(outputUrl)
                                 .arg(region.x())
                                 .arg(region.y())
                                 .arg(region.width())
                                 .arg(region.height())
                                 .arg(config.fps);
        statusBar()->showMessage(QStringLiteral("本地录制中…"), 2000);
    }

    // 立即开始输出的采样窗口，让输出类卡片从 "未开始输出" 马上
    // 切换为实时数值。
    metricSampleClock_.restart();
    sampleMetricsNow();
    updateMicUi();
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
    const bool rtmp = finalStats.live;
    const bool wroteData = finalStats.framesEncoded > 0 && finalStats.packetsWritten > 0;
    const bool ok = error.isEmpty() && wroteData;
    // RTMP 没有本地文件：成功与否由上面的 lastError 以及编码帧数/
    // 写出包数决定。文件大小只对 FLV 有意义。
    const qint64 fileSize = (!rtmp && QFileInfo(finalStats.outputUrl).exists())
                                ? QFileInfo(finalStats.outputUrl).size()
                                : -1;
    const std::uint64_t dropped = finalStats.rawFramesDropped + finalStats.packetsDropped + finalStats.audioPcmDropped;

    if (rtmp) {
        qInfo().noquote() << QStringLiteral("RTMP push finished: ok=%1 output=%2 frames_encoded=%3 packets_written=%4 raw_dropped=%5 packet_dropped=%6 audio_active=%7 audio_frames=%8 audio_packets=%9 audio_pcm_dropped=%10 timeline_clamps=%11 elapsed=%12s payload_bytes=%13 error=%14 audio_error=%15")
                                 .arg(ok ? 1 : 0)
                                 .arg(finalStats.outputUrl)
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
    } else {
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
    }

    // 为输出类卡片保留最后一次输出会话（"上次 · …"）。
    const CaptureStats captureNow = capturer_ ? capturer_->snapshot() : CaptureStats{};
    metrics_.noteOutputFinished(buildMetricInputs(captureNow, &finalStats, true));

    // 阶段 1D：写入输出历史（完成/失败；本地补最终文件大小，RTMP 保持 0）。
    if (!activeOutputSessionId_.isEmpty()) {
        OutputSession session = activeOutputSession_;
        session.durationSeconds = finalStats.elapsedSeconds;
        session.framesEncoded = finalStats.framesEncoded;
        session.packetsWritten = finalStats.packetsWritten;
        session.bytesWritten = finalStats.bytesWritten;
        session.rawDropped = finalStats.rawFramesDropped;
        session.packetDropped = finalStats.packetsDropped;
        session.audioPcmDropped = finalStats.audioPcmDropped;
        session.timelineClamps = finalStats.timelineClamps;
        session.audioActive = finalStats.audioActive;
        session.audioFramesEncoded = finalStats.audioFramesEncoded;
        session.audioPacketsWritten = finalStats.audioPacketsWritten;
        session.fileBytes = (!rtmp && fileSize > 0) ? static_cast<quint64>(fileSize) : 0;
        session.endedAt = QDateTime::currentDateTimeUtc();
        if (!error.isEmpty()) {
            session.status = OutputStatus::Failed;
            session.error = error;
        } else if (!wroteData) {
            session.status = OutputStatus::Failed;
            session.error = rtmp ? QStringLiteral("推流管线没有写出任何视频帧。") : QStringLiteral("录制管线没有写出任何视频帧。");
        } else {
            session.status = OutputStatus::Completed;
            session.error.clear();
        }
        outputHistory_.finish(session);
        qInfo().noquote() << QStringLiteral("Output session finished: id=%1 kind=%2 status=%3 duration=%4s frames=%5 packets=%6 file_bytes=%7 error=%8")
                                 .arg(session.id)
                                 .arg(rtmp ? QStringLiteral("rtmp") : QStringLiteral("local"))
                                 .arg(session.status == OutputStatus::Completed ? QStringLiteral("completed") : QStringLiteral("failed"))
                                 .arg(session.durationSeconds, 0, 'f', 2)
                                 .arg(session.framesEncoded)
                                 .arg(session.packetsWritten)
                                 .arg(session.fileBytes)
                                 .arg(session.error.isEmpty() ? QStringLiteral("none") : session.error);
        activeOutputSessionId_.clear();
        saveOutputHistory();
        if (outputsPage_) {
            outputsPage_->refresh();
        }
    }

    updateRecordingUi();
    setBoolStyleProperty(recordStatus_, "live", false);
    setBoolStyleProperty(recordStatus_, "error", !ok);
    setBoolStyleProperty(recordStatus_, "saved", ok);
    if (ok) {
        recordStatus_->setText(rtmp
                                   ? QStringLiteral("已停止推流 · 编码 %1 帧 · 丢 %2").arg(finalStats.framesEncoded).arg(dropped)
                                   : QStringLiteral("已保存 · 编码 %1 帧 · 丢 %2").arg(finalStats.framesEncoded).arg(dropped));
    } else {
        if (!error.isEmpty()) {
            recordStatus_->setText(rtmp ? QStringLiteral("推流失败") : QStringLiteral("录制失败"));
        } else {
            recordStatus_->setText(rtmp ? QStringLiteral("推流失败 · 未写出帧") : QStringLiteral("录制失败 · 未写入帧"));
        }
    }
    if (recBadge_) {
        recBadge_->setVisible(false);
    }
    refreshMetricCards();
    updateMicUi();

    if (!error.isEmpty()) {
        qCritical().noquote() << (rtmp ? "RTMP push failed:" : "Local recording failed:") << error;
        showError(rtmp ? QStringLiteral("推流失败") : QStringLiteral("录制失败"), error);
    } else if (!wroteData && !dueToPreviewStop) {
        showError(rtmp ? QStringLiteral("推流失败") : QStringLiteral("录制失败"),
                  rtmp ? QStringLiteral("推流管线没有写出任何视频帧。")
                       : QStringLiteral("录制管线没有写出任何视频帧。"));
    } else if (ok && !dueToPreviewStop) {
        statusBar()->showMessage(rtmp ? QStringLiteral("推流已停止") : QStringLiteral("本地录制已保存"), 3000);
    }
}

void MainWindow::updateRecordingUi()
{
    const bool recording = activePipeline_ != nullptr;
    const bool rtmp = isRtmpMode();
    if (recordButton_) {
        const QString label = recording ? (rtmp ? QStringLiteral("停止推流") : QStringLiteral("停止录制"))
                                        : (rtmp ? QStringLiteral("开始推流") : QStringLiteral("开始录制 FLV"));
        recordButton_->setText(label);
        recordButton_->setIcon(recording ? ui::icon(ui::Icon::Stop, QColor(QStringLiteral("#FFFFFF")), 16)
                                         : ui::icon(ui::Icon::Record, ui::color::Danger, 16));
        recordButton_->setIconSize(QSize(16, 16));
        setBoolStyleProperty(recordButton_, "recording", recording);
        recordButton_->setToolTip(rtmp
                                      ? QStringLiteral("开始/停止 RTMP 推流（推到 MediaMTX）；如果预览未运行会先启动预览")
                                      : QStringLiteral("开始/停止 H.264 + AAC → 本地 FLV 录制；如果预览未运行会先启动预览"));
    }
    if (recordPathEdit_) {
        recordPathEdit_->setEnabled(!recording);
    }
    if (browseButton_) {
        browseButton_->setEnabled(!recording);
    }
    if (recordStatus_) {
        setBoolStyleProperty(recordStatus_, "live", recording);
        if (recording) {
            setBoolStyleProperty(recordStatus_, "saved", false);
            setBoolStyleProperty(recordStatus_, "error", false);
        }
    }
    if (recBadge_) {
        recBadge_->setVisible(recording);
    }
    if (globalRecBadge_) {
        globalRecBadge_->setVisible(recording);
    }
    if (stopOutputButton_) {
        stopOutputButton_->setVisible(recording);
        stopOutputButton_->setEnabled(recording);
    }
    if (micSwitch_) {
        micSwitch_->setEnabled(!recording);
    }
    updateOutputTargetsEnabled();
    updateRegionControlsEnabled();
}

void MainWindow::updateRecordingStatus()
{
    if (!activePipeline_ || !recordStatus_) {
        return;
    }
    const MediaPipelineStats stats = activePipeline_->stats();
    const std::uint64_t dropped = stats.rawFramesDropped + stats.packetsDropped + stats.audioPcmDropped;
    const QString clock = formatClock(stats.elapsedSeconds);
    const bool live = stats.live;
    recordStatus_->setText(QStringLiteral("%1 %2 · 编码 %3 帧 · 丢 %4")
                               .arg(live ? QStringLiteral("推流中") : QStringLiteral("录制中"), clock)
                               .arg(stats.framesEncoded)
                               .arg(dropped));
    if (recBadge_) {
        recBadge_->setText(live ? QStringLiteral("推流 %1").arg(clock) : QStringLiteral("REC %1").arg(clock));
        recBadge_->setVisible(true);
    }
    if (globalRecBadge_) {
        globalRecBadge_->setText(live ? QStringLiteral("推流 %1").arg(clock) : QStringLiteral("REC %1").arg(clock));
        globalRecBadge_->setVisible(true);
    }
}

// ===========================================================================
// 指标：固定核心卡与性能页快照
// ===========================================================================

void MainWindow::refreshMetricCards()
{
    for (auto it = metricCards_.cbegin(); it != metricCards_.cend(); ++it) {
        it.value()->setView(metrics_.view(it.key()));
    }
    updatePerformanceSnapshot();
}

// ===========================================================================
// 指标：1 Hz 采样（复用现有的 200 ms 状态定时器）
// ===========================================================================

ui::MetricInputs MainWindow::buildMetricInputs(const CaptureStats& capture,
                                               const MediaPipelineStats* pipeline,
                                               bool outputActive) const
{
    ui::MetricInputs in;
    in.targetFps = currentFps();
    in.videoBitrateKbps = kVideoBitrateKbps;
    in.audioBitrateKbps = kAudioBitrateKbps;
    in.outputWidth = kOutputWidth;
    in.outputHeight = kOutputHeight;
    in.outputActive = outputActive && pipeline != nullptr;
    in.outputIsRtmp = in.outputActive ? pipeline->live : isRtmpMode();
    in.audioRequested = in.outputActive ? pipeline->audioRequested : audioEnabled_;
    in.captureRunning = running_;
    in.captureElapsed = capture.elapsedSeconds;
    in.captureFrames = capture.frames;
    in.captureAttempts = capture.attempts;
    in.captureFailures = capture.failures;
    in.averageFps = capture.averageFps;
    in.averageCaptureMs = capture.averageCaptureMs;
    in.width = capture.width;
    in.height = capture.height;
    if (in.outputActive) {
        in.outputElapsed = pipeline->elapsedSeconds;
        in.framesEncoded = pipeline->framesEncoded;
        in.packetsWritten = pipeline->packetsWritten;
        in.bytesWritten = pipeline->bytesWritten;
        in.timelineClamps = pipeline->timelineClamps;
        in.rawDropped = pipeline->rawFramesDropped;
        in.packetsDropped = pipeline->packetsDropped;
        in.audioPcmDropped = pipeline->audioPcmDropped;
        in.audioPacketsDropped = pipeline->audioPacketsDropped;
        in.audioFramesEncoded = pipeline->audioFramesEncoded;
        in.audioPacketsWritten = pipeline->audioPacketsWritten;
        in.audioActive = pipeline->audioActive;
        in.audioLevel = pipeline->audioLevel;
        in.audioError = pipeline->audioError;
        in.audioDevice = pipeline->audioDevice;
    }
    return in;
}

void MainWindow::sampleMetricsNow()
{
    const CaptureStats capture = capturer_ ? capturer_->snapshot() : CaptureStats{};
    if (activePipeline_) {
        const MediaPipelineStats pipelineStats = activePipeline_->stats();
        metrics_.sample(buildMetricInputs(capture, &pipelineStats, true));
        // 输出会话进行中：同步真实计数到历史存储，并刷新输出页的进行中行。
        syncActiveOutputSession();
        if (outputsPage_) {
            outputsPage_->refresh();
        }
    } else {
        metrics_.sample(buildMetricInputs(capture, nullptr, false));
    }
    refreshMetricCards();
}

void MainWindow::resetMetricsIdle()
{
    shownStats_ = CaptureStats{};
    metrics_.reset(buildMetricInputs(CaptureStats{}, nullptr, false));
    refreshMetricCards();
    updatePreviewMeta();
}

void MainWindow::finishCaptureMetrics(const CaptureStats& finalStats)
{
    metrics_.finishCapture(buildMetricInputs(finalStats, nullptr, false));
    refreshMetricCards();
}

void MainWindow::pullPreviewFrame()
{
    if (const CaptureFramePtr frame = previewSlot_->takeLatest()) {
        preview_->setFrame(frame->image);
    }
    updateAudioMeter();
}

void MainWindow::refreshStats()
{
    if (!capturer_) {
        return;
    }

    CaptureStats stats = capturer_->snapshot();

    // 采集线程可能在反复 GDI 失败后自行退出。此时 UI 状态仍是
    // "运行中"；应回收线程、恢复控件并显示真实错误，而不是
    // 展示一帧无声卡住的画面。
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
        finishCaptureMetrics(stats);
        if (!error.isEmpty()) {
            qCritical().noquote() << "Capture stopped unexpectedly:" << error;
            showError(QStringLiteral("采集已停止"), error);
        }
        return;
    }

    updateStats(stats);

    if (activePipeline_) {
        if (activePipeline_->hasFailed()) {
            // 编码/封装/网络错误：停止并只上报一次真实的 FFmpeg 错误。
            stopRecording(false);
            return;
        }
        updateRecordingStatus();
        updateMicUi();
    }

    // 1 Hz 指标历史采样；上面的 200 ms 节拍继续保证实时标签和
    // 错误处理及时响应，同时不增加定时器或线程。
    if (running_ && metricSampleClock_.elapsed() >= 1000) {
        metricSampleClock_.restart();
        sampleMetricsNow();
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
    shownStats_ = stats;
    updatePreviewMeta();
}

void MainWindow::updateFooter()
{
    if (footerTarget_) {
        footerTarget_->setText(QStringLiteral("目标 %1 fps").arg(currentFps()));
    }
    if (footerSpec_) {
        footerSpec_->setText(audioEnabled_ ? QStringLiteral("H.264 + AAC · 1280×720")
                                           : QStringLiteral("H.264（仅视频） · 1280×720"));
    }
}

void MainWindow::updatePerformanceSnapshot()
{
    if (!performancePage_) {
        return;
    }
    QHash<QString, ui::MetricView> views;
    const QVector<ui::MetricDescriptor>& catalog = ui::metricCatalog();
    views.reserve(catalog.size());
    for (const ui::MetricDescriptor& descriptor : catalog) {
        views.insert(descriptor.id, metrics_.view(descriptor.id));
    }
    performancePage_->setSnapshot(views, metrics_.displayInputs(), metrics_.hasOutputSession());
}

void MainWindow::syncActiveOutputSession()
{
    if (!activePipeline_ || activeOutputSessionId_.isEmpty()) {
        return;
    }
    const MediaPipelineStats stats = activePipeline_->stats();
    activeOutputSession_.durationSeconds = stats.elapsedSeconds;
    activeOutputSession_.framesEncoded = stats.framesEncoded;
    activeOutputSession_.packetsWritten = stats.packetsWritten;
    activeOutputSession_.bytesWritten = stats.bytesWritten;
    activeOutputSession_.rawDropped = stats.rawFramesDropped;
    activeOutputSession_.packetDropped = stats.packetsDropped;
    activeOutputSession_.audioPcmDropped = stats.audioPcmDropped;
    activeOutputSession_.timelineClamps = stats.timelineClamps;
    activeOutputSession_.audioActive = stats.audioActive;
    activeOutputSession_.audioFramesEncoded = stats.audioFramesEncoded;
    activeOutputSession_.audioPacketsWritten = stats.audioPacketsWritten;
    outputHistory_.update(activeOutputSession_);
}

bool MainWindow::saveOutputHistory()
{
    QString error;
    if (!outputHistory_.save(&error)) {
        qWarning().noquote() << QStringLiteral("Output history save failed: %1").arg(error);
        showError(QStringLiteral("输出历史保存失败"), error.isEmpty() ? QStringLiteral("无法写入输出历史文件。") : error);
        return false;
    }
    return true;
}

void MainWindow::showError(const QString& title, const QString& message)
{
    // 非模态、不抢焦点的错误展示。同时写入日志，这样 InfoBar 被
    // 关闭后失败信息仍保留在 capture.log 中。
    qWarning().noquote() << QStringLiteral("UI error: %1 — %2").arg(title, message);
    if (infoBar_) {
        infoBar_->showError(title, message);
    }
}

void MainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    if (event && event->type() == QEvent::WindowStateChange && titleBar_) {
        bool maximized = isMaximized();
#ifdef Q_OS_WIN
        // 自绘标题栏：以原生 IsZoomed 为准，覆盖原生双击/吸附与自绘按钮两条路径。
        if (const HWND hwnd = reinterpret_cast<HWND>(winId())) {
            maximized = IsZoomed(hwnd) != 0;
        }
#endif
        titleBar_->setMaximizedState(maximized);
    }
}

bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    // 无边框窗口的原生命中测试：
    //  - 窗口四边/四角 7px 返回缩放命中，保持可拖拽改变大小；
    //  - 标题栏内、且不在任何按钮/交互控件上的位置返回 HTCAPTION，
    //    让系统原生处理拖动、双击最大化/还原和 Aero Snap；
    //  - 其余位置交回 Qt 默认处理。
    if (message && result
        && (eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG")) {
        MSG* msg = static_cast<MSG*>(message);
        const HWND hwnd = msg->hwnd;
        if (msg->message == WM_NCCALCSIZE && msg->wParam == TRUE) {
            // 非最大化时让客户区铺满整个窗口（去掉系统非客户区边框）；
            // 最大化时保留系统计算，避免盖住任务栏或超出工作区。
            // 注意：创建窗口期间也会收到本消息，必须使用 msg->hwnd，
            // 不能回调 winId()，否则会递归/创建失败。
            if (hwnd && !IsZoomed(hwnd)) {
                *result = 0;
                return true;
            }
        }
        if (msg->message == WM_NCHITTEST) {
            RECT wr{};
            if (hwnd && GetWindowRect(hwnd, &wr)) {
                if (!IsZoomed(hwnd) && !isMinimized() && !isFullScreen()) {
                    const int x = GET_X_LPARAM(msg->lParam);
                    const int y = GET_Y_LPARAM(msg->lParam);
                    const int border = qMax(5, qRound(7.0 * devicePixelRatioF()));
                    const bool left = x >= wr.left && x < wr.left + border;
                    const bool right = x < wr.right && x >= wr.right - border;
                    const bool top = y >= wr.top && y < wr.top + border;
                    const bool bottom = y < wr.bottom && y >= wr.bottom - border;
                    if (left || right || top || bottom) {
                        if (top && left) {
                            *result = HTTOPLEFT;
                        } else if (top && right) {
                            *result = HTTOPRIGHT;
                        } else if (bottom && left) {
                            *result = HTBOTTOMLEFT;
                        } else if (bottom && right) {
                            *result = HTBOTTOMRIGHT;
                        } else if (left) {
                            *result = HTLEFT;
                        } else if (right) {
                            *result = HTRIGHT;
                        } else if (top) {
                            *result = HTTOP;
                        } else {
                            *result = HTBOTTOM;
                        }
                        return true;
                    }
                }
                if (!isMinimized() && titleBar_) {
                    // 用命中测试的屏幕坐标（lParam）换算到 Qt 逻辑客户区坐标，
                    // 不依赖 QCursor::pos()，保证合成/真实消息下的命中一致。
                    POINT pt{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
                    if (ScreenToClient(hwnd, &pt)) {
                        const qreal dpr = devicePixelRatioF() > 0.0 ? devicePixelRatioF() : 1.0;
                        const QPoint local(qRound(pt.x / dpr), qRound(pt.y / dpr));
                        if (titleBar_->isCaptionPoint(local)) {
                            *result = HTCAPTION;
                            return true;
                        }
                    }
                }
            }
        }
    }
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (regionSelector_ && regionSelector_->isVisible()) {
        regionSelector_->hide();
    }
    stopPreview();
    event->accept();
}

} // 命名空间 labbeam
