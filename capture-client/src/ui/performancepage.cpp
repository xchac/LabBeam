#include "performancepage.h"

#include "icons.h"
#include "performancechart.h"
#include "performanceobjectlist.h"
#include "segmentedcontrol.h"
#include "theme.h"

#include <QCursor>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace labbeam::ui {

namespace {

QString num(quint64 value)
{
    return QLocale(QLocale::English, QLocale::UnitedStates).toString(static_cast<qulonglong>(value));
}

QString fmt1(double value)
{
    return QString::number(value, 'f', 1);
}

QString fmt2(double value)
{
    return QString::number(value, 'f', 2);
}

QString durationText(double seconds)
{
    const int total = qMax(0, qRound(seconds));
    if (total >= 3600) {
        return QStringLiteral("%1:%2:%3")
            .arg(total / 3600)
            .arg((total % 3600) / 60, 2, 10, QLatin1Char('0'))
            .arg(total % 60, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(total / 60, 2, 10, QLatin1Char('0')).arg(total % 60, 2, 10, QLatin1Char('0'));
}

QString bytesText(quint64 bytes)
{
    if (bytes >= 1000000000ULL) {
        return QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / 1e9, 0, 'f', 2);
    }
    if (bytes >= 1000000ULL) {
        return QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / 1e6, 0, 'f', 2);
    }
    if (bytes >= 1000ULL) {
        return QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1e3, 0, 'f', 1);
    }
    return QStringLiteral("%1 B").arg(bytes);
}

QString bitrateShort(double kbps)
{
    if (kbps >= 1000.0) {
        return QStringLiteral("%1 Mbps").arg(kbps / 1000.0, 0, 'f', 1);
    }
    return QStringLiteral("%1 kbps").arg(qRound(kbps));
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

double minOf(const QVector<double>& values)
{
    return values.isEmpty() ? 0.0 : *std::min_element(values.cbegin(), values.cend());
}

double maxOf(const QVector<double>& values)
{
    return values.isEmpty() ? 0.0 : *std::max_element(values.cbegin(), values.cend());
}

double meanOf(const QVector<double>& values)
{
    if (values.isEmpty()) {
        return 0.0;
    }
    double sum = 0.0;
    for (double v : values) {
        sum += v;
    }
    return sum / static_cast<double>(values.size());
}

double lastOf(const QVector<double>& values)
{
    return values.isEmpty() ? 0.0 : values.last();
}

int countAbove(const QVector<double>& values, double threshold)
{
    int count = 0;
    for (double v : values) {
        if (v > threshold + 1e-9) {
            ++count;
        }
    }
    return count;
}

QString audioStateLabel(bool outputLive, bool outputRetained, const MetricInputs& in)
{
    if (outputLive) {
        if (!in.audioRequested) {
            return QStringLiteral("已关闭");
        }
        return in.audioActive ? QStringLiteral("采集中") : QStringLiteral("麦克风不可用");
    }
    if (outputRetained) {
        if (!in.audioRequested) {
            return QStringLiteral("上次 · 已关闭");
        }
        return in.audioActive ? QStringLiteral("上次 · 有音频") : QStringLiteral("上次 · 麦克风不可用");
    }
    return in.audioRequested ? QStringLiteral("待机 · 麦克风已开启") : QStringLiteral("待机 · 已关闭");
}

QString captureStateLabel(bool running, bool hasData)
{
    if (running) {
        return QStringLiteral("实时采样");
    }
    return hasData ? QStringLiteral("已停止 · 保留上次数据") : QStringLiteral("未开始预览");
}

QString outputStateLabel(bool live, bool retained)
{
    if (live) {
        return QStringLiteral("进行中");
    }
    return retained ? QStringLiteral("上次会话（已停止）") : QStringLiteral("无");
}

Icon iconForMetric(const QString& id)
{
    if (id == QLatin1String("fps")) {
        return Icon::Activity;
    }
    if (id == QLatin1String("bitrate")) {
        return Icon::Broadcast;
    }
    if (id == QLatin1String("capture")) {
        return Icon::Timer;
    }
    if (id == QLatin1String("drops")) {
        return Icon::FrameDrop;
    }
    if (id == QLatin1String("duration")) {
        return Icon::Timer;
    }
    if (id == QLatin1String("encoded")) {
        return Icon::Broadcast;
    }
    if (id == QLatin1String("captured")) {
        return Icon::Activity;
    }
    if (id == QLatin1String("failures")) {
        return Icon::Warning;
    }
    if (id == QLatin1String("resolution")) {
        return Icon::Crop;
    }
    if (id == QLatin1String("target")) {
        return Icon::Sliders;
    }
    if (id == QLatin1String("audio")) {
        return Icon::Volume;
    }
    return Icon::Layers;
}

QFrame* makeNoteStrip(QWidget* parent, QLabel** labelOut, const QString& text)
{
    auto* strip = new QFrame(parent);
    strip->setObjectName(QStringLiteral("noteStrip"));
    auto* row = new QHBoxLayout(strip);
    row->setContentsMargins(12, 8, 12, 8);
    row->setSpacing(8);

    auto* icon = new QLabel(strip);
    icon->setPixmap(iconPixmap(Icon::Info, color::Text3, 16));
    icon->setFixedSize(16, 16);
    icon->setStyleSheet(QStringLiteral("background:transparent;"));
    icon->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    auto* label = new QLabel(text, strip);
    label->setProperty("role", QStringLiteral("noteText"));
    label->setWordWrap(true);
    label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);

    row->addWidget(icon, 0, Qt::AlignTop);
    row->addWidget(label, 1);
    *labelOut = label;
    return strip;
}

} // 匿名命名空间

PerformancePage::PerformancePage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("performancePage"));
    order_ = defaultPerformanceOrder();
    selectedId_ = order_.value(0);
    buildUi();
    list_->setObjects(listObjects());
    applySelectedObject();
    updateOrderButtons();
}

void PerformancePage::buildUi()
{
    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(20, 12, 20, 12);
    root->setSpacing(16);

    // ---- 左列：排序工具条 + 可滚动性能对象列表。
    auto* left = new QWidget(this);
    left->setObjectName(QStringLiteral("perfLeft"));
    left->setFixedWidth(312);
    auto* leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 6, 0);
    leftLayout->setSpacing(6);

    auto* leftHeader = new QHBoxLayout();
    leftHeader->setContentsMargins(0, 0, 0, 0);
    leftHeader->setSpacing(8);
    auto* leftTitle = new QLabel(QStringLiteral("性能对象"), left);
    leftTitle->setProperty("role", QStringLiteral("leftTitle"));
    auto* leftHint = new QLabel(QStringLiteral("12 项 · 每 1 秒采样"), left);
    leftHint->setProperty("role", QStringLiteral("leftHint"));
    leftHeader->addWidget(leftTitle);
    leftHeader->addStretch(1);
    leftHeader->addWidget(leftHint);
    leftLayout->addLayout(leftHeader);

    auto* toolbar = new QHBoxLayout();
    toolbar->setContentsMargins(0, 0, 0, 0);
    toolbar->setSpacing(4);
    auto makeOrderButton = [left](const QString& text, const QString& tip, const QString& accessible) {
        auto* button = new QPushButton(text, left);
        button->setProperty("small", true);
        button->setProperty("variant", QStringLiteral("ghost"));
        button->setFixedHeight(26);
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(tip);
        button->setAccessibleName(accessible);
        return button;
    };
    upButton_ = makeOrderButton(QStringLiteral("↑ 上移"), QStringLiteral("将选中对象上移一位（Alt+↑）"), QStringLiteral("上移选中性能对象"));
    downButton_ = makeOrderButton(QStringLiteral("↓ 下移"), QStringLiteral("将选中对象下移一位（Alt+↓）"), QStringLiteral("下移选中性能对象"));
    topButton_ = makeOrderButton(QStringLiteral("⤒ 置顶"), QStringLiteral("将选中对象移到列表顶部（Alt+Home）"), QStringLiteral("置顶选中性能对象"));
    resetOrderButton_ = makeOrderButton(QStringLiteral("恢复默认"), QStringLiteral("恢复为指标目录的默认顺序"), QStringLiteral("恢复默认性能对象顺序"));
    toolbar->addWidget(upButton_);
    toolbar->addWidget(downButton_);
    toolbar->addWidget(topButton_);
    toolbar->addStretch(1);
    toolbar->addWidget(resetOrderButton_);
    leftLayout->addLayout(toolbar);

    listScroll_ = new QScrollArea(left);
    listScroll_->setObjectName(QStringLiteral("perfListScroll"));
    listScroll_->setWidgetResizable(true);
    listScroll_->setFrameShape(QFrame::NoFrame);
    listScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    listScroll_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    listScroll_->setStyleSheet(QStringLiteral(
        "QScrollArea#perfListScroll { background: transparent; border: none; }"
        "QScrollArea#perfListScroll > QWidget > QWidget { background: transparent; }"));
    list_ = new PerformanceObjectList();
    list_->setObjectName(QStringLiteral("performanceObjectList"));
    listScroll_->setWidget(list_);
    leftLayout->addWidget(listScroll_, 1);
    root->addWidget(left, 0);

    // ---- 右侧白色面板。
    auto* panel = new QFrame(this);
    panel->setObjectName(QStringLiteral("perfPanel"));
    panel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto* panelLayout = new QVBoxLayout(panel);
    panelLayout->setContentsMargins(22, 18, 22, 16);
    panelLayout->setSpacing(12);

    auto* headerRow = new QHBoxLayout();
    headerRow->setContentsMargins(0, 0, 0, 0);
    headerRow->setSpacing(12);
    auto* titleBox = new QVBoxLayout();
    titleBox->setContentsMargins(0, 0, 0, 0);
    titleBox->setSpacing(2);
    titleLabel_ = new QLabel(QStringLiteral("实测帧率"), panel);
    titleLabel_->setProperty("role", QStringLiteral("panelTitle"));
    subtitleLabel_ = new QLabel(panel);
    subtitleLabel_->setProperty("role", QStringLiteral("panelSub"));
    titleBox->addWidget(titleLabel_);
    titleBox->addWidget(subtitleLabel_);
    headerRow->addLayout(titleBox);
    headerRow->addStretch(1);

    modeControl_ = new SegmentedControl({QStringLiteral("概览"), QStringLiteral("详情")}, panel, 30);
    modeControl_->setObjectName(QStringLiteral("performanceMode"));
    modeControl_->setAccessibleName(QStringLiteral("性能视图切换"));
    headerRow->addWidget(modeControl_, 0, Qt::AlignVCenter);
    panelLayout->addLayout(headerRow);

    modeStack_ = new QStackedWidget(panel);
    modeStack_->setObjectName(QStringLiteral("performanceModeStack"));
    modeStack_->setStyleSheet(QStringLiteral("QStackedWidget#performanceModeStack { background: transparent; border: none; }"));

    auto* overview = new QWidget(modeStack_);
    auto* overviewLayout = new QVBoxLayout(overview);
    overviewLayout->setContentsMargins(0, 0, 0, 0);
    overviewLayout->setSpacing(10);

    chart_ = new PerformanceChart(overview);
    chart_->setMinimumHeight(220);
    overviewLayout->addWidget(chart_, 1);

    auto* statsHost = new QWidget(overview);
    statsHost->setObjectName(QStringLiteral("perfStats"));
    statsLayout_ = new QGridLayout(statsHost);
    statsLayout_->setContentsMargins(0, 2, 0, 2);
    statsLayout_->setHorizontalSpacing(28);
    statsLayout_->setVerticalSpacing(12);
    for (int i = 0; i < 6; ++i) {
        auto* tile = new QWidget(statsHost);
        auto* tileLayout = new QVBoxLayout(tile);
        tileLayout->setContentsMargins(0, 0, 0, 0);
        tileLayout->setSpacing(2);

        auto* label = new QLabel(tile);
        label->setProperty("role", QStringLiteral("statLabel"));
        auto* valueRow = new QHBoxLayout();
        valueRow->setContentsMargins(0, 0, 0, 0);
        valueRow->setSpacing(4);
        auto* value = new QLabel(QStringLiteral("—"), tile);
        value->setProperty("role", QStringLiteral("statValue"));
        auto* suffix = new QLabel(tile);
        suffix->setProperty("role", QStringLiteral("statSuffix"));
        valueRow->addWidget(value, 0, Qt::AlignBaseline);
        valueRow->addWidget(suffix, 0, Qt::AlignBaseline);
        valueRow->addStretch(1);
        tileLayout->addWidget(label);
        tileLayout->addLayout(valueRow);

        statLabels_.append(label);
        statValues_.append(value);
        statSuffixes_.append(suffix);
        statsLayout_->addWidget(tile, i / 3, i % 3);
    }
    statsLayout_->setColumnStretch(0, 1);
    statsLayout_->setColumnStretch(1, 1);
    statsLayout_->setColumnStretch(2, 1);
    overviewLayout->addWidget(statsHost);
    overviewLayout->addWidget(makeNoteStrip(overview, &overviewNote_, QString()));
    modeStack_->addWidget(overview);

    auto* detail = new QWidget(modeStack_);
    auto* detailPageLayout = new QVBoxLayout(detail);
    detailPageLayout->setContentsMargins(0, 0, 0, 0);
    detailPageLayout->setSpacing(10);

    detailHost_ = new QWidget(detail);
    detailHost_->setObjectName(QStringLiteral("perfDetailHost"));
    detailLayout_ = new QGridLayout(detailHost_);
    detailLayout_->setContentsMargins(0, 4, 0, 4);
    detailLayout_->setHorizontalSpacing(18);
    detailLayout_->setVerticalSpacing(10);
    detailLayout_->setColumnMinimumWidth(0, 150);
    detailLayout_->setColumnMinimumWidth(2, 150);
    detailLayout_->setColumnStretch(1, 1);
    detailLayout_->setColumnStretch(3, 1);
    detailPageLayout->addWidget(detailHost_);
    detailPageLayout->addStretch(1);
    detailPageLayout->addWidget(makeNoteStrip(detail, &detailNote_, QString()));
    modeStack_->addWidget(detail);

    panelLayout->addWidget(modeStack_, 1);
    root->addWidget(panel, 1);

    connect(list_, &PerformanceObjectList::currentChanged, this, [this](int index) {
        const QString id = order_.value(index);
        if (id.isEmpty() || id == selectedId_) {
            updateOrderButtons();
            return;
        }
        selectedId_ = id;
        applySelectedObject();
        updateOrderButtons();
        ensureSelectedVisible();
        emit currentObjectChanged(index);
    });
    connect(list_, &PerformanceObjectList::reorderRequested, this, &PerformancePage::moveItem);
    connect(list_, &PerformanceObjectList::dragStateChanged, this, [this](bool dragging) {
        if (!dragScrollTimer_) {
            dragScrollTimer_ = new QTimer(this);
            dragScrollTimer_->setInterval(30);
            connect(dragScrollTimer_, &QTimer::timeout, this, [this]() {
                if (!listScroll_ || !list_) {
                    return;
                }
                const QPoint local = listScroll_->viewport()->mapFromGlobal(QCursor::pos());
                QScrollBar* bar = listScroll_->verticalScrollBar();
                const int margin = 28;
                if (local.y() >= 0 && local.y() < margin) {
                    bar->setValue(bar->value() - 10);
                } else if (local.y() > listScroll_->viewport()->height() - margin
                           && local.y() <= listScroll_->viewport()->height() + 12) {
                    bar->setValue(bar->value() + 10);
                }
            });
        }
        if (dragging) {
            dragScrollTimer_->start();
        } else {
            dragScrollTimer_->stop();
        }
    });
    connect(upButton_, &QPushButton::clicked, this, [this]() { moveSelected(-1, false); });
    connect(downButton_, &QPushButton::clicked, this, [this]() { moveSelected(1, false); });
    connect(topButton_, &QPushButton::clicked, this, [this]() { moveSelected(0, true); });
    connect(resetOrderButton_, &QPushButton::clicked, this, &PerformancePage::resetOrder);
    connect(modeControl_, &SegmentedControl::currentChanged, this, [this](int index) {
        mode_ = index;
        modeStack_->setCurrentIndex(index);
    });
}

MetricView PerformancePage::viewOf(const QString& id) const
{
    return views_.value(id);
}

QVector<PerformanceObject> PerformancePage::listObjects() const
{
    QVector<PerformanceObject> objects;
    objects.reserve(order_.size());
    const bool outputLive = inputs_.outputActive;
    const bool outputRetained = !outputLive && hasOutputSession_;
    for (const QString& id : order_) {
        const MetricDescriptor* descriptor = findMetric(id);
        if (!descriptor) {
            continue;
        }
        const MetricView view = viewOf(id);
        PerformanceObject object;
        object.id = id;
        object.title = descriptor->title;
        object.value = view.value;
        object.unit = view.unit;
        object.subtitle = view.subtitle;
        object.badge = descriptor->badge;
        object.samples = view.samples;
        object.color = hueColor(descriptor->hue);
        object.icon = iconForMetric(id);
        object.warning = view.warning;

        // 紧凑行内使用更短的语境说明，完整信息见右侧统计与详情。
        if (id == QLatin1String("queue")) {
            object.value = QStringLiteral("—");
            object.unit.clear();
            object.subtitle = QStringLiteral("后续 · 暂不可用");
        } else if (id == QLatin1String("fps") && !view.samples.isEmpty()) {
            object.subtitle = QStringLiteral("本次平均 %1 fps").arg(fmt2(inputs_.averageFps));
        } else if (id == QLatin1String("drops") && view.value != QStringLiteral("—")) {
            object.subtitle = QStringLiteral("raw %1 · pkt %2 · pcm %3")
                                  .arg(inputs_.rawDropped)
                                  .arg(inputs_.packetsDropped)
                                  .arg(inputs_.audioPcmDropped);
        } else if (id == QLatin1String("audio")) {
            if (view.value == QStringLiteral("—")) {
                if (outputLive) {
                    object.subtitle = inputs_.audioRequested ? QStringLiteral("麦克风不可用") : QStringLiteral("已关闭");
                } else if (outputRetained) {
                    object.subtitle = QStringLiteral("上次 · 未采集");
                } else {
                    object.subtitle = QStringLiteral("未开始输出");
                }
            } else {
                object.subtitle = QStringLiteral("采集中 · AAC 128k");
            }
        }
        objects.append(object);
    }
    return objects;
}

void PerformancePage::setOrder(const QStringList& order)
{
    order_ = normalizePerformanceOrder(order);
    if (!order_.contains(selectedId_)) {
        selectedId_ = order_.value(0);
    }
    if (!list_) {
        return;
    }
    list_->setObjects(listObjects());
    const int index = order_.indexOf(selectedId_);
    list_->setCurrentIndex(index, false);
    applySelectedObject();
    updateOrderButtons();
    ensureSelectedVisible();
}

void PerformancePage::setSnapshot(const QHash<QString, MetricView>& views, const MetricInputs& inputs, bool hasOutputSession)
{
    views_ = views;
    inputs_ = inputs;
    hasOutputSession_ = hasOutputSession;
    if (list_) {
        list_->setObjects(listObjects());
    }
    applySelectedObject();
}

void PerformancePage::setCurrentObject(int index, bool animate)
{
    if (!list_ || order_.isEmpty()) {
        return;
    }
    index = qBound(0, index, order_.size() - 1);
    list_->setCurrentIndex(index, animate);
    if (order_.value(index) == selectedId_) {
        ensureSelectedVisible();
    }
}

void PerformancePage::setMode(int mode, bool animate)
{
    mode = qBound(0, 1, mode);
    mode_ = mode;
    modeStack_->setCurrentIndex(mode);
    modeControl_->setCurrentIndex(mode, animate);
}

void PerformancePage::moveItem(int from, int to)
{
    if (from < 0 || from >= order_.size() || to < 0 || to >= order_.size() || from == to) {
        return;
    }
    const QString dragged = order_.takeAt(from);
    order_.insert(to, dragged);
    order_ = normalizePerformanceOrder(order_);
    const int selectedIndex = qMax(0, order_.indexOf(selectedId_));
    list_->applyOrder(listObjects(), selectedIndex, true);
    applySelectedObject();
    updateOrderButtons();
    ensureSelectedVisible();
    emit orderChanged(order_);
}

void PerformancePage::moveSelected(int delta, bool toTop)
{
    const int index = order_.indexOf(selectedId_);
    if (index < 0) {
        return;
    }
    const int target = toTop ? 0 : qBound(0, index + delta, order_.size() - 1);
    if (target != index) {
        moveItem(index, target);
    }
}

void PerformancePage::resetOrder()
{
    const QStringList defaults = defaultPerformanceOrder();
    if (order_ == defaults) {
        return;
    }
    order_ = defaults;
    const int selectedIndex = qMax(0, order_.indexOf(selectedId_));
    list_->applyOrder(listObjects(), selectedIndex, true);
    applySelectedObject();
    updateOrderButtons();
    ensureSelectedVisible();
    emit orderChanged(order_);
}

void PerformancePage::updateOrderButtons()
{
    const int index = order_.indexOf(selectedId_);
    const int count = order_.size();
    if (upButton_) {
        upButton_->setEnabled(index > 0);
    }
    if (downButton_) {
        downButton_->setEnabled(index >= 0 && index < count - 1);
    }
    if (topButton_) {
        topButton_->setEnabled(index > 0);
    }
    if (resetOrderButton_) {
        resetOrderButton_->setEnabled(order_ != defaultPerformanceOrder());
    }
}

void PerformancePage::ensureSelectedVisible()
{
    if (!listScroll_ || !list_) {
        return;
    }
    // 初次构建/页面尚未显示时视口还没有有效高度，此时不应滚动列表。
    if (!isVisible() || listScroll_->viewport()->height() <= 8) {
        return;
    }
    const int index = order_.indexOf(selectedId_);
    if (index < 0) {
        return;
    }
    const int y = list_->yForIndex(index);
    const int h = list_->rowHeight();
    listScroll_->ensureVisible(0, y + h / 2, 0, h / 2 + 8);
}

void PerformancePage::applySelectedObject()
{
    if (!titleLabel_ || !chart_) {
        return;
    }
    const ObjectContent content = contentFor(selectedId_);
    titleLabel_->setText(content.title);
    subtitleLabel_->setText(content.subtitle);
    chart_->setConfig(content.chart);

    for (int i = 0; i < statLabels_.size(); ++i) {
        const bool has = i < content.stats.size();
        statLabels_.at(i)->setText(has ? content.stats.at(i).label : QString());
        statValues_.at(i)->setText(has ? content.stats.at(i).value : QStringLiteral("—"));
        statSuffixes_.at(i)->setText(has ? content.stats.at(i).suffix : QString());
        statSuffixes_.at(i)->setVisible(has && !content.stats.at(i).suffix.isEmpty());
    }

    while (QLayoutItem* item = detailLayout_->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            delete widget;
        }
        delete item;
    }
    detailLabels_.clear();
    detailValues_.clear();
    const int count = content.details.size();
    const int leftCount = (count + 1) / 2;
    for (int i = 0; i < count; ++i) {
        const int column = i < leftCount ? 0 : 2;
        const int row = i < leftCount ? i : i - leftCount;
        auto* label = new QLabel(detailHost_);
        label->setProperty("role", QStringLiteral("detailLabel"));
        auto* value = new QLabel(detailHost_);
        value->setProperty("role", QStringLiteral("detailValue"));
        value->setWordWrap(true);
        value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        detailLayout_->addWidget(label, row, column);
        detailLayout_->addWidget(value, row, column + 1);
        detailLabels_.append(label);
        detailValues_.append(value);
    }
    for (int i = 0; i < count; ++i) {
        detailLabels_.at(i)->setText(content.details.at(i).first);
        detailValues_.at(i)->setText(content.details.at(i).second);
        detailValues_.at(i)->setToolTip(content.details.at(i).second);
    }
    detailLayout_->setRowStretch(leftCount, 1);

    overviewNote_->setText(content.overviewNote);
    detailNote_->setText(content.detailNote);
}

PerformancePage::ObjectContent PerformancePage::contentFor(const QString& id) const
{
    ObjectContent content;
    auto stat = [](const QString& label, const QString& value, const QString& suffix = QString()) {
        return Stat{label, value, suffix};
    };
    auto viewText = [](const MetricView& view, const QString& empty = QStringLiteral("—")) {
        if (view.value.isEmpty() || view.value == QStringLiteral("—")) {
            return empty;
        }
        return view.value;
    };
    auto viewWithUnit = [&viewText](const MetricView& view, const QString& empty = QStringLiteral("—")) {
        const QString value = viewText(view, empty);
        if (value == empty) {
            return value;
        }
        return view.unit.isEmpty() ? value : QStringLiteral("%1 %2").arg(value, view.unit);
    };

    const MetricView fps = viewOf(QStringLiteral("fps"));
    const MetricView capture = viewOf(QStringLiteral("capture"));
    const MetricView bitrate = viewOf(QStringLiteral("bitrate"));
    const MetricView drops = viewOf(QStringLiteral("drops"));
    const MetricView audio = viewOf(QStringLiteral("audio"));
    const MetricView duration = viewOf(QStringLiteral("duration"));
    const MetricView encoded = viewOf(QStringLiteral("encoded"));
    const MetricView captured = viewOf(QStringLiteral("captured"));
    const MetricView failures = viewOf(QStringLiteral("failures"));
    const MetricView resolution = viewOf(QStringLiteral("resolution"));
    const MetricView target = viewOf(QStringLiteral("target"));

    const bool outputLive = inputs_.outputActive;
    const bool outputRetained = !outputLive && hasOutputSession_;
    const bool hasOutputData = outputLive || outputRetained;
    const bool captureRunning = inputs_.captureRunning;
    const bool hasCaptureData = captureRunning || inputs_.captureElapsed > 0.0 || inputs_.captureFrames > 0;
    const double budgetMs = 1000.0 / static_cast<double>(qMax(1, inputs_.targetFps));
    const QString audioState = audioStateLabel(outputLive, outputRetained, inputs_);
    const QString outputName = inputs_.outputIsRtmp ? QStringLiteral("RTMP 推流") : QStringLiteral("本地 FLV");
    const QString captureState = captureStateLabel(captureRunning, hasCaptureData);
    const QString outputState = outputStateLabel(outputLive, outputRetained);
    const QString outputSessionState = outputLive ? (inputs_.outputIsRtmp ? QStringLiteral("RTMP 推流中") : QStringLiteral("本地录制中"))
                                                  : (outputRetained ? QStringLiteral("已停止 · 保留上次会话") : QStringLiteral("未开始输出"));
    const QString captureNote = (captureRunning || !hasCaptureData) ? QString() : QStringLiteral(" 预览已停止，图表与数值保留停止前状态（上次）。");
    const QString outputNote = outputRetained ? QStringLiteral(" 当前无输出，以上为上一次会话（上次）数据。") : QString();
    const QString chartEmptyCapture = QStringLiteral("开始预览后每秒采样");
    const QString chartEmptyOutput = outputRetained ? QStringLiteral("上次会话未产生采样") : QStringLiteral("开始录制或推流后每秒采样");
    const double audioBudget = 0.0;

    if (id == QLatin1String("fps")) {
        content.title = QStringLiteral("实测帧率");
        content.subtitle = QStringLiteral("目标 %1 fps · %2").arg(inputs_.targetFps).arg(captureState);
        content.chart.color = hueColor(MetricHue::Blue);
        content.chart.samples = fps.samples;
        content.chart.unit = QStringLiteral("fps");
        content.chart.legend = QStringLiteral("实测帧率");
        content.chart.hasGuide = fps.hasGuide;
        content.chart.guide = fps.guide;
        content.chart.guideLabel = QStringLiteral("目标 %1 fps").arg(inputs_.targetFps);
        content.chart.emptyText = chartEmptyCapture;
        content.stats = {
            stat(QStringLiteral("当前实测"), viewText(fps), fps.value == QStringLiteral("—") ? QString() : fps.unit),
            stat(QStringLiteral("目标帧率"), QString::number(inputs_.targetFps), QStringLiteral("fps")),
            stat(QStringLiteral("本次平均"), hasCaptureData ? fmt2(inputs_.averageFps) : QStringLiteral("—"), hasCaptureData ? QStringLiteral("fps") : QString()),
            stat(QStringLiteral("窗口最低"), fps.samples.isEmpty() ? QStringLiteral("—") : fmt2(minOf(fps.samples)), fps.samples.isEmpty() ? QString() : QStringLiteral("fps")),
            stat(QStringLiteral("窗口最高"), fps.samples.isEmpty() ? QStringLiteral("—") : fmt2(maxOf(fps.samples)), fps.samples.isEmpty() ? QString() : QStringLiteral("fps")),
            stat(QStringLiteral("抓屏失败"), hasCaptureData ? num(inputs_.captureFailures) : QStringLiteral("—"), hasCaptureData ? QStringLiteral("次") : QString()),
        };
        content.details = {
            {QStringLiteral("当前实测帧率"), viewWithUnit(fps)},
            {QStringLiteral("目标帧率"), QStringLiteral("%1 fps").arg(inputs_.targetFps)},
            {QStringLiteral("本次平均帧率"), hasCaptureData ? QStringLiteral("%1 fps").arg(fmt2(inputs_.averageFps)) : QStringLiteral("—")},
            {QStringLiteral("已抓帧数"), hasCaptureData ? num(inputs_.captureFrames) : QStringLiteral("—")},
            {QStringLiteral("抓屏尝试"), hasCaptureData ? num(inputs_.captureAttempts) : QStringLiteral("—")},
            {QStringLiteral("抓屏失败"), hasCaptureData ? num(inputs_.captureFailures) : QStringLiteral("—")},
            {QStringLiteral("采集分辨率"), inputs_.width > 0 ? QStringLiteral("%1 × %2").arg(inputs_.width).arg(inputs_.height) : QStringLiteral("—")},
            {QStringLiteral("本次运行时长"), hasCaptureData ? durationText(inputs_.captureElapsed) : QStringLiteral("—")},
            {QStringLiteral("窗口最低 / 最高"), fps.samples.isEmpty() ? QStringLiteral("—") : QStringLiteral("%1 / %2 fps").arg(fmt2(minOf(fps.samples)), fmt2(maxOf(fps.samples)))},
            {QStringLiteral("窗口采样点数"), num(static_cast<quint64>(fps.samples.size()))},
            {QStringLiteral("数据状态"), captureRunning ? QStringLiteral("实时采样") : (hasCaptureData ? QStringLiteral("已停止 · 保留上次数据") : QStringLiteral("无数据"))},
        };
        content.overviewNote = QStringLiteral("实测帧率 = 最近约 1 秒的采集帧数增量 ÷ 时间增量，并做 EMA 平滑；虚线为目标帧率。") + captureNote;
        content.detailNote = QStringLiteral("采样口径：每 1 秒一次（复用 200 ms 状态定时器），历史最多保留 60 点；统计窗口不足 60 秒时按实际采样点数计算（图上标注“最近 N 秒”）。平均帧率来自 CaptureStats.averageFps。");
    } else if (id == QLatin1String("bitrate")) {
        content.title = QStringLiteral("输出码率");
        content.subtitle = QStringLiteral("%1 · 目标 %2").arg(outputSessionState, bitrateShort(bitrate.guide));
        content.chart.color = hueColor(MetricHue::Violet);
        content.chart.samples = bitrate.samples;
        content.chart.unit = QStringLiteral("Mbps");
        content.chart.valueScale = 0.001;
        content.chart.legend = QStringLiteral("输出码率");
        content.chart.hasGuide = bitrate.hasGuide;
        content.chart.guide = bitrate.guide;
        content.chart.guideLabel = QStringLiteral("目标 %1").arg(bitrateShort(bitrate.guide));
        content.chart.emptyText = chartEmptyOutput;
        content.stats = {
            stat(QStringLiteral("当前码率"), viewText(bitrate), bitrate.value == QStringLiteral("—") ? QString() : bitrate.unit),
            stat(QStringLiteral("目标码率"), bitrateShort(bitrate.guide), QString()),
            stat(QStringLiteral("输出目标"), hasOutputData ? outputName : QStringLiteral("—"), QString()),
            stat(QStringLiteral("输出时长"), duration.value, QString()),
            stat(QStringLiteral("已编码帧数"), encoded.value, encoded.value == QStringLiteral("—") ? QString() : encoded.unit),
            stat(QStringLiteral("写出包数"), hasOutputData ? num(inputs_.packetsWritten) : QStringLiteral("—"), hasOutputData ? QStringLiteral("包") : QString()),
        };
        content.details = {
            {QStringLiteral("当前码率"), viewWithUnit(bitrate)},
            {QStringLiteral("目标码率"), QStringLiteral("%1 kbps（%2）").arg(qRound(bitrate.guide)).arg(bitrateShort(bitrate.guide))},
            {QStringLiteral("输出目标"), hasOutputData ? outputName : QStringLiteral("—")},
            {QStringLiteral("会话状态"), outputState},
            {QStringLiteral("输出时长"), duration.value},
            {QStringLiteral("已编码帧数"), encoded.value},
            {QStringLiteral("写出包数"), hasOutputData ? num(inputs_.packetsWritten) : QStringLiteral("—")},
            {QStringLiteral("写出负载"), hasOutputData ? bytesText(inputs_.bytesWritten) : QStringLiteral("—")},
            {QStringLiteral("时间轴钳制"), hasOutputData ? num(inputs_.timelineClamps) : QStringLiteral("—")},
            {QStringLiteral("丢帧合计（raw + pkt + pcm）"), hasOutputData ? num(inputs_.rawDropped + inputs_.packetsDropped + inputs_.audioPcmDropped) : QStringLiteral("—")},
            {QStringLiteral("音频轨道"), !hasOutputData ? QStringLiteral("—") : (inputs_.audioActive ? QStringLiteral("已采集（AAC）") : (inputs_.audioRequested ? QStringLiteral("不可用") : QStringLiteral("关闭")))},
        };
        content.overviewNote = QStringLiteral("输出码率 = 窗口内写出负载字节 × 8 ÷ 时间；RTMP 的成功判定使用 lastError + 编码帧数/写出包数，而不是文件大小。") + outputNote;
        content.detailNote = QStringLiteral("目标码率 = 视频 %1 kbps + 音频 %2 kbps（音频仅在本次输出实际采集时计入）。停止输出后保留上次会话数值；开始新的输出采样时重置历史。")
                                 .arg(inputs_.videoBitrateKbps)
                                 .arg(inputs_.audioBitrateKbps);
    } else if (id == QLatin1String("capture")) {
        content.title = QStringLiteral("抓屏耗时");
        content.subtitle = QStringLiteral("帧预算 %1 ms · %2").arg(fmt1(budgetMs)).arg(captureState);
        content.chart.color = hueColor(MetricHue::Amber);
        content.chart.samples = capture.samples;
        content.chart.unit = QStringLiteral("ms");
        content.chart.legend = QStringLiteral("抓屏耗时");
        content.chart.hasGuide = capture.hasGuide;
        content.chart.guide = capture.guide;
        content.chart.guideLabel = QStringLiteral("帧预算 %1 ms").arg(fmt1(budgetMs));
        content.chart.emptyText = chartEmptyCapture;
        content.stats = {
            stat(QStringLiteral("当前平均"), viewText(capture), capture.value == QStringLiteral("—") ? QString() : capture.unit),
            stat(QStringLiteral("帧预算"), fmt1(budgetMs), QStringLiteral("ms")),
            stat(QStringLiteral("窗口平均"), capture.samples.isEmpty() ? QStringLiteral("—") : fmt1(meanOf(capture.samples)), capture.samples.isEmpty() ? QString() : QStringLiteral("ms")),
            stat(QStringLiteral("窗口峰值"), capture.samples.isEmpty() ? QStringLiteral("—") : fmt1(maxOf(capture.samples)), capture.samples.isEmpty() ? QString() : QStringLiteral("ms")),
            stat(QStringLiteral("超预算次数"), capture.samples.isEmpty() ? QStringLiteral("—") : num(static_cast<quint64>(countAbove(capture.samples, budgetMs))), capture.samples.isEmpty() ? QString() : QStringLiteral("次")),
            stat(QStringLiteral("已抓帧数"), hasCaptureData ? num(inputs_.captureFrames) : QStringLiteral("—")),
        };
        content.details = {
            {QStringLiteral("当前单帧平均"), viewWithUnit(capture)},
            {QStringLiteral("帧预算（1000 / 目标帧率）"), QStringLiteral("%1 ms").arg(fmt1(budgetMs))},
            {QStringLiteral("目标帧率"), QStringLiteral("%1 fps").arg(inputs_.targetFps)},
            {QStringLiteral("窗口平均"), capture.samples.isEmpty() ? QStringLiteral("—") : QStringLiteral("%1 ms").arg(fmt1(meanOf(capture.samples)))},
            {QStringLiteral("窗口峰值"), capture.samples.isEmpty() ? QStringLiteral("—") : QStringLiteral("%1 ms").arg(fmt1(maxOf(capture.samples)))},
            {QStringLiteral("窗口最低"), capture.samples.isEmpty() ? QStringLiteral("—") : QStringLiteral("%1 ms").arg(fmt1(minOf(capture.samples)))},
            {QStringLiteral("超预算采样次数"), capture.samples.isEmpty() ? QStringLiteral("—") : num(static_cast<quint64>(countAbove(capture.samples, budgetMs)))},
            {QStringLiteral("已抓帧数"), hasCaptureData ? num(inputs_.captureFrames) : QStringLiteral("—")},
            {QStringLiteral("抓屏尝试"), hasCaptureData ? num(inputs_.captureAttempts) : QStringLiteral("—")},
            {QStringLiteral("抓屏失败"), hasCaptureData ? num(inputs_.captureFailures) : QStringLiteral("—")},
            {QStringLiteral("采集分辨率"), inputs_.width > 0 ? QStringLiteral("%1 × %2").arg(inputs_.width).arg(inputs_.height) : QStringLiteral("—")},
        };
        content.overviewNote = QStringLiteral("抓屏耗时取每 1 秒窗口内的平均单帧耗时；帧预算 = 1000 / 目标帧率。虚线为预算，超出预算的采样点计数用于定位卡顿。") + captureNote;
        content.detailNote = QStringLiteral("采样口径：平均抓屏耗时 = 窗口内抓屏总耗时增量 ÷ 成功帧数增量（EMA 平滑）。帧预算仅作参考，不参与采集节拍控制。");
    } else if (id == QLatin1String("drops")) {
        content.title = QStringLiteral("丢帧");
        content.subtitle = QStringLiteral("raw + packet + pcm 合计 · %1").arg(outputLive ? QStringLiteral("实时累计") : (outputRetained ? QStringLiteral("上次会话") : (hasCaptureData ? QStringLiteral("仅采集") : QStringLiteral("未开始"))));
        content.chart.color = hueColor(MetricHue::Rose);
        content.chart.samples = drops.samples;
        content.chart.unit = QStringLiteral("帧/s");
        content.chart.legend = QStringLiteral("每秒丢帧");
        content.chart.emptyText = QStringLiteral("开始预览或输出后每秒采样");
        content.stats = {
            stat(QStringLiteral("累计丢帧"), viewText(drops), drops.value == QStringLiteral("—") ? QString() : drops.unit),
            stat(QStringLiteral("抓屏失败"), hasCaptureData ? num(inputs_.captureFailures) : QStringLiteral("—"), hasCaptureData ? QStringLiteral("次") : QString()),
            stat(QStringLiteral("raw 丢帧"), hasOutputData ? num(inputs_.rawDropped) : QStringLiteral("—"), hasOutputData ? QStringLiteral("帧") : QString()),
            stat(QStringLiteral("包队列丢帧"), hasOutputData ? num(inputs_.packetsDropped) : QStringLiteral("—"), hasOutputData ? QStringLiteral("包") : QString()),
            stat(QStringLiteral("音频 PCM 丢帧"), hasOutputData ? num(inputs_.audioPcmDropped) : QStringLiteral("—"), hasOutputData ? QStringLiteral("帧") : QString()),
            stat(QStringLiteral("每秒丢帧峰值"), drops.samples.isEmpty() ? QStringLiteral("—") : fmt2(maxOf(drops.samples)), drops.samples.isEmpty() ? QString() : QStringLiteral("帧/s")),
        };
        content.details = {
            {QStringLiteral("累计丢帧（上次/当前）"), viewWithUnit(drops)},
            {QStringLiteral("raw 帧丢帧"), hasOutputData ? num(inputs_.rawDropped) : QStringLiteral("—")},
            {QStringLiteral("包队列丢帧"), hasOutputData ? num(inputs_.packetsDropped) : QStringLiteral("—")},
            {QStringLiteral("音频 PCM 丢帧"), hasOutputData ? num(inputs_.audioPcmDropped) : QStringLiteral("—")},
            {QStringLiteral("音频包丢帧"), hasOutputData ? num(inputs_.audioPacketsDropped) : QStringLiteral("—")},
            {QStringLiteral("抓屏失败"), hasCaptureData ? num(inputs_.captureFailures) : QStringLiteral("—")},
            {QStringLiteral("每秒丢帧峰值"), drops.samples.isEmpty() ? QStringLiteral("—") : QStringLiteral("%1 帧/s").arg(fmt2(maxOf(drops.samples)))},
            {QStringLiteral("每秒丢帧均值"), drops.samples.isEmpty() ? QStringLiteral("—") : QStringLiteral("%1 帧/s").arg(fmt2(meanOf(drops.samples)))},
            {QStringLiteral("数据状态"), outputLive ? QStringLiteral("实时累计") : (outputRetained ? QStringLiteral("上次会话 · 已停止") : (hasCaptureData ? QStringLiteral("仅采集（无输出）") : QStringLiteral("无数据")))},
        };
        content.overviewNote = QStringLiteral("丢帧累计 = rawFramesDropped + packetsDropped + audioPcmDropped；抓屏失败（CaptureStats.failures）单独统计。曲线为每秒新增丢帧，累计值见左侧与统计。") + outputNote;
        content.detailNote = QStringLiteral("口径：raw 丢帧发生在采集帧提交阶段（有界队列满）；包队列丢帧发生在封装写出队列；音频 PCM 丢帧发生在采集侧音频队列。三者均为真实后端计数，不做估算。");
    } else if (id == QLatin1String("duration")) {
        content.title = QStringLiteral("输出时长");
        content.subtitle = QStringLiteral("%1 · 每 1 秒累计").arg(outputSessionState);
        content.chart.color = hueColor(MetricHue::Teal);
        content.chart.samples = duration.samples;
        content.chart.unit = QStringLiteral("s");
        content.chart.legend = QStringLiteral("输出时长");
        content.chart.emptyText = chartEmptyOutput;
        content.stats = {
            stat(QStringLiteral("当前时长"), duration.value, QString()),
            stat(QStringLiteral("输出目标"), hasOutputData ? outputName : QStringLiteral("—"), QString()),
            stat(QStringLiteral("会话状态"), outputState, QString()),
            stat(QStringLiteral("已编码帧数"), encoded.value, encoded.value == QStringLiteral("—") ? QString() : encoded.unit),
            stat(QStringLiteral("写出负载"), hasOutputData ? bytesText(inputs_.bytesWritten) : QStringLiteral("—"), QString()),
            stat(QStringLiteral("写出包数"), hasOutputData ? num(inputs_.packetsWritten) : QStringLiteral("—"), hasOutputData ? QStringLiteral("包") : QString()),
        };
        content.details = {
            {QStringLiteral("当前输出时长"), duration.value},
            {QStringLiteral("输出目标"), hasOutputData ? outputName : QStringLiteral("—")},
            {QStringLiteral("会话状态"), outputState},
            {QStringLiteral("已编码帧数"), encoded.value},
            {QStringLiteral("写出包数"), hasOutputData ? num(inputs_.packetsWritten) : QStringLiteral("—")},
            {QStringLiteral("写出负载"), hasOutputData ? bytesText(inputs_.bytesWritten) : QStringLiteral("—")},
            {QStringLiteral("时间轴钳制"), hasOutputData ? num(inputs_.timelineClamps) : QStringLiteral("—")},
            {QStringLiteral("音频轨道"), !hasOutputData ? QStringLiteral("—") : (inputs_.audioActive ? QStringLiteral("已采集（AAC）") : (inputs_.audioRequested ? QStringLiteral("不可用") : QStringLiteral("关闭")))},
            {QStringLiteral("数据状态"), outputLive ? QStringLiteral("实时累计") : (outputRetained ? QStringLiteral("上次会话 · 已停止") : QStringLiteral("无数据"))},
        };
        content.overviewNote = QStringLiteral("输出时长为本次/上一次输出会话的实际运行时间（后端 elapsedSeconds，按 1 秒采样累计）；停止后保留上次会话。") + outputNote;
        content.detailNote = QStringLiteral("采样口径：输出时长曲线为每秒采样时的已运行秒数（单调递增）；空态时显示“—”，不补零。停止输出后图表与数值保留为“上次”。");
    } else if (id == QLatin1String("encoded")) {
        content.title = QStringLiteral("已编码帧数");
        content.subtitle = QStringLiteral("%1 · 累计与每秒编码速率").arg(outputSessionState);
        content.chart.color = hueColor(MetricHue::Sky);
        content.chart.samples = encoded.samples;
        content.chart.unit = QStringLiteral("帧/s");
        content.chart.legend = QStringLiteral("编码速率");
        content.chart.emptyText = chartEmptyOutput;
        content.stats = {
            stat(QStringLiteral("已编码帧数"), viewText(encoded), encoded.value == QStringLiteral("—") ? QString() : encoded.unit),
            stat(QStringLiteral("编码速率"), encoded.samples.isEmpty() ? QStringLiteral("—") : fmt1(lastOf(encoded.samples)), encoded.samples.isEmpty() ? QString() : QStringLiteral("帧/s")),
            stat(QStringLiteral("写出包数"), hasOutputData ? num(inputs_.packetsWritten) : QStringLiteral("—"), hasOutputData ? QStringLiteral("包") : QString()),
            stat(QStringLiteral("时间轴钳制"), hasOutputData ? num(inputs_.timelineClamps) : QStringLiteral("—"), hasOutputData ? QStringLiteral("次") : QString()),
            stat(QStringLiteral("输出时长"), duration.value, QString()),
            stat(QStringLiteral("丢帧合计"), viewText(drops), drops.value == QStringLiteral("—") ? QString() : drops.unit),
        };
        content.details = {
            {QStringLiteral("已编码帧数"), viewWithUnit(encoded)},
            {QStringLiteral("当前编码速率"), encoded.samples.isEmpty() ? QStringLiteral("—") : QStringLiteral("%1 帧/s").arg(fmt1(lastOf(encoded.samples)))},
            {QStringLiteral("写出包数"), hasOutputData ? num(inputs_.packetsWritten) : QStringLiteral("—")},
            {QStringLiteral("写出负载"), hasOutputData ? bytesText(inputs_.bytesWritten) : QStringLiteral("—")},
            {QStringLiteral("时间轴钳制"), hasOutputData ? num(inputs_.timelineClamps) : QStringLiteral("—")},
            {QStringLiteral("输出时长"), duration.value},
            {QStringLiteral("丢帧合计"), viewWithUnit(drops)},
            {QStringLiteral("数据状态"), outputLive ? QStringLiteral("实时累计") : (outputRetained ? QStringLiteral("上次会话 · 已停止") : QStringLiteral("无数据"))},
        };
        content.overviewNote = QStringLiteral("编码速率 = 窗口内新增编码帧数 ÷ 时间；已编码帧数为本次/上次输出会话的累计值。写出包数与时间轴钳制来自 MediaPipelineStats。") + outputNote;
        content.detailNote = QStringLiteral("采样口径：每 1 秒采样一次；编码速率为窗口增量比值，用于观察编码是否跟得上目标帧率。停止输出后保留上次会话。");
    } else if (id == QLatin1String("captured")) {
        content.title = QStringLiteral("已抓帧数");
        content.subtitle = QStringLiteral("累计抓帧 · 每秒抓取速率 · %1").arg(captureState);
        content.chart.color = hueColor(MetricHue::Blue);
        content.chart.samples = captured.samples;
        content.chart.unit = QStringLiteral("帧/s");
        content.chart.legend = QStringLiteral("抓取速率");
        content.chart.emptyText = chartEmptyCapture;
        content.stats = {
            stat(QStringLiteral("已抓帧数"), viewText(captured), captured.value == QStringLiteral("—") ? QString() : captured.unit),
            stat(QStringLiteral("抓取速率"), captured.samples.isEmpty() ? QStringLiteral("—") : fmt1(lastOf(captured.samples)), captured.samples.isEmpty() ? QString() : QStringLiteral("帧/s")),
            stat(QStringLiteral("平均帧率"), hasCaptureData ? fmt2(inputs_.averageFps) : QStringLiteral("—"), hasCaptureData ? QStringLiteral("fps") : QString()),
            stat(QStringLiteral("抓屏尝试"), hasCaptureData ? num(inputs_.captureAttempts) : QStringLiteral("—"), hasCaptureData ? QStringLiteral("次") : QString()),
            stat(QStringLiteral("抓屏失败"), hasCaptureData ? num(inputs_.captureFailures) : QStringLiteral("—"), hasCaptureData ? QStringLiteral("次") : QString()),
            stat(QStringLiteral("运行时长"), hasCaptureData ? durationText(inputs_.captureElapsed) : QStringLiteral("—"), QString()),
        };
        content.details = {
            {QStringLiteral("已抓帧数"), viewWithUnit(captured)},
            {QStringLiteral("当前抓取速率"), captured.samples.isEmpty() ? QStringLiteral("—") : QStringLiteral("%1 帧/s").arg(fmt1(lastOf(captured.samples)))},
            {QStringLiteral("平均帧率"), hasCaptureData ? QStringLiteral("%1 fps").arg(fmt2(inputs_.averageFps)) : QStringLiteral("—")},
            {QStringLiteral("抓屏尝试"), hasCaptureData ? num(inputs_.captureAttempts) : QStringLiteral("—")},
            {QStringLiteral("抓屏失败"), hasCaptureData ? num(inputs_.captureFailures) : QStringLiteral("—")},
            {QStringLiteral("采集分辨率"), inputs_.width > 0 ? QStringLiteral("%1 × %2").arg(inputs_.width).arg(inputs_.height) : QStringLiteral("—")},
            {QStringLiteral("运行时长"), hasCaptureData ? durationText(inputs_.captureElapsed) : QStringLiteral("—")},
            {QStringLiteral("数据状态"), captureRunning ? QStringLiteral("实时采集") : (hasCaptureData ? QStringLiteral("已停止 · 保留上次数据") : QStringLiteral("无数据"))},
        };
        content.overviewNote = QStringLiteral("已抓帧数为采集线程成功抓取的累计帧数；曲线为每秒新增帧数（抓取速率）。抓屏尝试与失败来自 CaptureStats。") + captureNote;
        content.detailNote = QStringLiteral("采样口径：抓取速率 = 窗口内新增抓帧数 ÷ 时间；平均帧率 = 累计抓帧数 ÷ 运行时长。停止预览后保留最后一次数值。");
    } else if (id == QLatin1String("failures")) {
        content.title = QStringLiteral("抓屏失败");
        content.subtitle = QStringLiteral("累计抓屏失败 · 每秒失败速率 · %1").arg(captureState);
        content.chart.color = hueColor(MetricHue::Amber);
        content.chart.samples = failures.samples;
        content.chart.unit = QStringLiteral("次/s");
        content.chart.legend = QStringLiteral("失败速率");
        content.chart.emptyText = chartEmptyCapture;
        content.stats = {
            stat(QStringLiteral("累计失败"), viewText(failures), failures.value == QStringLiteral("—") ? QString() : failures.unit),
            stat(QStringLiteral("失败速率"), failures.samples.isEmpty() ? QStringLiteral("—") : fmt1(lastOf(failures.samples)), failures.samples.isEmpty() ? QString() : QStringLiteral("次/s")),
            stat(QStringLiteral("窗口峰值"), failures.samples.isEmpty() ? QStringLiteral("—") : fmt1(maxOf(failures.samples)), failures.samples.isEmpty() ? QString() : QStringLiteral("次/s")),
            stat(QStringLiteral("已抓帧数"), hasCaptureData ? num(inputs_.captureFrames) : QStringLiteral("—"), hasCaptureData ? QStringLiteral("帧") : QString()),
            stat(QStringLiteral("抓屏尝试"), hasCaptureData ? num(inputs_.captureAttempts) : QStringLiteral("—"), hasCaptureData ? QStringLiteral("次") : QString()),
            stat(QStringLiteral("运行时长"), hasCaptureData ? durationText(inputs_.captureElapsed) : QStringLiteral("—"), QString()),
        };
        content.details = {
            {QStringLiteral("累计抓屏失败"), viewWithUnit(failures)},
            {QStringLiteral("当前失败速率"), failures.samples.isEmpty() ? QStringLiteral("—") : QStringLiteral("%1 次/s").arg(fmt1(lastOf(failures.samples)))},
            {QStringLiteral("窗口峰值"), failures.samples.isEmpty() ? QStringLiteral("—") : QStringLiteral("%1 次/s").arg(fmt1(maxOf(failures.samples)))},
            {QStringLiteral("已抓帧数"), hasCaptureData ? num(inputs_.captureFrames) : QStringLiteral("—")},
            {QStringLiteral("抓屏尝试"), hasCaptureData ? num(inputs_.captureAttempts) : QStringLiteral("—")},
            {QStringLiteral("运行时长"), hasCaptureData ? durationText(inputs_.captureElapsed) : QStringLiteral("—")},
            {QStringLiteral("采集分辨率"), inputs_.width > 0 ? QStringLiteral("%1 × %2").arg(inputs_.width).arg(inputs_.height) : QStringLiteral("—")},
            {QStringLiteral("数据状态"), captureRunning ? QStringLiteral("实时采集") : (hasCaptureData ? QStringLiteral("已停止 · 保留上次数据") : QStringLiteral("无数据"))},
        };
        content.overviewNote = QStringLiteral("抓屏失败为 CaptureStats.failures 的累计值，曲线为每秒新增失败次数；大于 0 时以提醒色显示。") + captureNote;
        content.detailNote = QStringLiteral("采样口径：失败速率 = 窗口内新增失败次数 ÷ 时间。抓屏失败与输出丢帧（raw/packet/pcm）分开统计，不混入丢帧合计。");
    } else if (id == QLatin1String("resolution")) {
        content.title = QStringLiteral("采集分辨率");
        content.chart.kind = ChartKind::Aspect;
        content.chart.placeholderValue = inputs_.width > 0 ? QStringLiteral("%1 × %2").arg(inputs_.width).arg(inputs_.height) : QStringLiteral("—");
        content.chart.placeholderNote = inputs_.width > 0
                                            ? QStringLiteral("采集画面 · %1 · 输出 %2 × %3（%4）")
                                                  .arg(aspectText(inputs_.width, inputs_.height))
                                                  .arg(inputs_.outputWidth)
                                                  .arg(inputs_.outputHeight)
                                                  .arg(aspectText(inputs_.outputWidth, inputs_.outputHeight))
                                            : QStringLiteral("开始预览后显示采集分辨率");
        content.subtitle = QStringLiteral("%1 · 输出 %2 × %3").arg(captureState).arg(inputs_.outputWidth).arg(inputs_.outputHeight);
        content.stats = {
            stat(QStringLiteral("采集分辨率"), resolution.value, QString()),
            stat(QStringLiteral("输出分辨率"), QStringLiteral("%1 × %2").arg(inputs_.outputWidth).arg(inputs_.outputHeight), QString()),
            stat(QStringLiteral("采集比例"), inputs_.width > 0 ? aspectText(inputs_.width, inputs_.height) : QStringLiteral("—"), QString()),
            stat(QStringLiteral("输出比例"), aspectText(inputs_.outputWidth, inputs_.outputHeight), QString()),
            stat(QStringLiteral("目标帧率"), QString::number(inputs_.targetFps), QStringLiteral("fps")),
            stat(QStringLiteral("数据状态"), captureRunning ? QStringLiteral("实时采集") : (hasCaptureData ? QStringLiteral("已停止 · 保留上次数据") : QStringLiteral("无数据")), QString()),
        };
        content.details = {
            {QStringLiteral("采集分辨率"), resolution.value},
            {QStringLiteral("输出分辨率"), QStringLiteral("%1 × %2").arg(inputs_.outputWidth).arg(inputs_.outputHeight)},
            {QStringLiteral("采集画面比例"), inputs_.width > 0 ? aspectText(inputs_.width, inputs_.height) : QStringLiteral("—")},
            {QStringLiteral("输出画面比例"), aspectText(inputs_.outputWidth, inputs_.outputHeight)},
            {QStringLiteral("编码"), QStringLiteral("H.264 · 输出 1280 × 720")},
            {QStringLiteral("目标帧率"), QStringLiteral("%1 fps").arg(inputs_.targetFps)},
            {QStringLiteral("数据状态"), captureRunning ? QStringLiteral("实时采集") : (hasCaptureData ? QStringLiteral("已停止 · 保留上次数据") : QStringLiteral("无数据"))},
        };
        content.overviewNote = QStringLiteral("采集分辨率为实际采集帧的物理像素尺寸（来自 CaptureStats）；输出统一缩放为 1280 × 720（16:9）。本项以 16:9 比例框占位展示，不绘制伪造曲线。");
        content.detailNote = QStringLiteral("口径：采集分辨率来自 CaptureStats.width/height；输出分辨率为管线固定输出尺寸 1280 × 720。画面比例按最大公约数约分。");
    } else if (id == QLatin1String("target")) {
        content.title = QStringLiteral("目标帧率");
        content.chart.kind = ChartKind::Ruler;
        content.chart.placeholderValue = QString::number(inputs_.targetFps);
        content.chart.placeholderUnit = QStringLiteral("fps");
        content.chart.placeholderNote = QStringLiteral("帧预算 %1 ms · 在采集页 30 / 60 / 120 fps 间调整").arg(fmt1(budgetMs));
        content.subtitle = QStringLiteral("采集节拍设置 · 本页仅展示，不修改配置");
        content.stats = {
            stat(QStringLiteral("目标帧率"), QString::number(inputs_.targetFps), QStringLiteral("fps")),
            stat(QStringLiteral("帧预算"), fmt1(budgetMs), QStringLiteral("ms")),
            stat(QStringLiteral("当前实测"), viewText(fps), fps.value == QStringLiteral("—") ? QString() : fps.unit),
            stat(QStringLiteral("本次平均"), hasCaptureData ? fmt2(inputs_.averageFps) : QStringLiteral("—"), hasCaptureData ? QStringLiteral("fps") : QString()),
            stat(QStringLiteral("可选档位"), QStringLiteral("30 / 60 / 120"), QStringLiteral("fps")),
            stat(QStringLiteral("数据状态"), captureRunning ? QStringLiteral("实时采样") : (hasCaptureData ? QStringLiteral("已停止 · 保留上次数据") : QStringLiteral("未开始预览")), QString()),
        };
        content.details = {
            {QStringLiteral("目标帧率"), QStringLiteral("%1 fps").arg(inputs_.targetFps)},
            {QStringLiteral("帧预算"), QStringLiteral("%1 ms").arg(fmt1(budgetMs))},
            {QStringLiteral("当前实测帧率"), viewWithUnit(fps)},
            {QStringLiteral("本次平均帧率"), hasCaptureData ? QStringLiteral("%1 fps").arg(fmt2(inputs_.averageFps)) : QStringLiteral("—")},
            {QStringLiteral("可选档位"), QStringLiteral("30 / 60 / 120 fps")},
            {QStringLiteral("采集分辨率"), inputs_.width > 0 ? QStringLiteral("%1 × %2").arg(inputs_.width).arg(inputs_.height) : QStringLiteral("—")},
            {QStringLiteral("数据状态"), captureRunning ? QStringLiteral("实时采样") : (hasCaptureData ? QStringLiteral("已停止 · 保留上次数据") : QStringLiteral("未开始预览"))},
        };
        content.overviewNote = QStringLiteral("目标帧率是当前采集节拍设置（30 / 60 / 120 fps，来自采集页）；标尺为当前目标位置，不代表历史曲线。本页只展示，不直接修改配置。");
        content.detailNote = QStringLiteral("口径：目标帧率来自命令行 --fps 或采集页下拉框；帧预算 = 1000 / 目标帧率。修改目标帧率请到“采集”页。");
    } else if (id == QLatin1String("audio")) {
        content.title = QStringLiteral("音频电平");
        content.subtitle = QStringLiteral("%1 · AAC %2 kbps").arg(audioState).arg(inputs_.audioBitrateKbps);
        content.chart.color = hueColor(MetricHue::Green);
        content.chart.samples = audio.samples;
        content.chart.unit = QStringLiteral("dBFS");
        content.chart.legend = QStringLiteral("音频峰值");
        content.chart.fixedRange = true;
        content.chart.fixedMin = -60.0;
        content.chart.fixedMax = 0.0;
        content.chart.emptyText = QStringLiteral("开始输出并采集麦克风后每秒采样");
        const bool audioEngaged = hasOutputData && inputs_.audioActive;
        content.stats = {
            stat(QStringLiteral("当前电平"), viewText(audio), audio.value == QStringLiteral("—") ? QString() : audio.unit),
            stat(QStringLiteral("音频状态"), audioState, QString()),
            stat(QStringLiteral("音频编码包"), audioEngaged ? num(inputs_.audioPacketsWritten) : QStringLiteral("—"), audioEngaged ? QStringLiteral("包") : QString()),
            stat(QStringLiteral("音频丢帧"), audioEngaged ? num(inputs_.audioPcmDropped + inputs_.audioPacketsDropped) : QStringLiteral("—"), audioEngaged ? QStringLiteral("帧") : QString()),
            stat(QStringLiteral("窗口峰值"), audio.samples.isEmpty() ? QStringLiteral("—") : fmt1(maxOf(audio.samples)), audio.samples.isEmpty() ? QString() : QStringLiteral("dBFS")),
            stat(QStringLiteral("窗口平均"), audio.samples.isEmpty() ? QStringLiteral("—") : fmt1(meanOf(audio.samples)), audio.samples.isEmpty() ? QString() : QStringLiteral("dBFS")),
        };
        content.details = {
            {QStringLiteral("当前音频峰值"), viewWithUnit(audio)},
            {QStringLiteral("音频状态"), audioState},
            {QStringLiteral("输入设备"), inputs_.audioDevice.isEmpty() ? QStringLiteral("—") : inputs_.audioDevice},
            {QStringLiteral("编码参数"), QStringLiteral("AAC · %1 kbps · 48 kHz 立体声").arg(inputs_.audioBitrateKbps)},
            {QStringLiteral("音频编码帧"), audioEngaged ? num(inputs_.audioFramesEncoded) : QStringLiteral("—")},
            {QStringLiteral("音频写出包"), audioEngaged ? num(inputs_.audioPacketsWritten) : QStringLiteral("—")},
            {QStringLiteral("音频 PCM 丢帧"), audioEngaged ? num(inputs_.audioPcmDropped) : QStringLiteral("—")},
            {QStringLiteral("音频包丢帧"), audioEngaged ? num(inputs_.audioPacketsDropped) : QStringLiteral("—")},
            {QStringLiteral("窗口峰值 / 平均"), audio.samples.isEmpty() ? QStringLiteral("—") : QStringLiteral("%1 / %2 dBFS").arg(fmt1(maxOf(audio.samples)), fmt1(meanOf(audio.samples)))},
            {QStringLiteral("错误信息"), inputs_.audioError.isEmpty() ? QStringLiteral("—") : inputs_.audioError},
        };
        content.overviewNote = QStringLiteral("音频电平取 MediaPipelineStats.audioLevel（每个 PCM 块峰值）换算的 dBFS（-60..0）；静音时贴近 -60 dBFS 属正常，并非故障。") + outputNote;
        content.detailNote = QStringLiteral("口径：dBFS = 20 × log10(峰值)，下限钳制 -60 dBFS。未输出或未启用麦克风时显示“—”，不虚构波形。麦克风不可用时界面显示“麦克风不可用 · 仅视频”，并给出后端 audioError。");
    } else if (id == QLatin1String("queue")) {
        content.title = QStringLiteral("队列深度");
        content.chart.kind = ChartKind::Empty;
        content.chart.placeholderNote = QStringLiteral("后端暂未暴露队列长度（后续）");
        content.subtitle = QStringLiteral("后续接入 · 当前不展示数值，不估算、不造数");
        content.stats = {
            stat(QStringLiteral("当前队列深度"), QStringLiteral("—"), QString()),
            stat(QStringLiteral("原始帧队列"), QStringLiteral("—"), QString()),
            stat(QStringLiteral("写出包队列"), QStringLiteral("—"), QString()),
            stat(QStringLiteral("窗口峰值"), QStringLiteral("—"), QString()),
            stat(QStringLiteral("数据来源"), QStringLiteral("后端待暴露"), QString()),
            stat(QStringLiteral("数据状态"), QStringLiteral("后续接入"), QString()),
        };
        content.details = {
            {QStringLiteral("当前队列深度"), QStringLiteral("—")},
            {QStringLiteral("原始帧队列深度"), QStringLiteral("—")},
            {QStringLiteral("写出包队列深度"), QStringLiteral("—")},
            {QStringLiteral("历史峰值"), QStringLiteral("—")},
            {QStringLiteral("数据来源"), QStringLiteral("MediaPipelineStats 暂无队列长度字段")},
            {QStringLiteral("接入计划"), QStringLiteral("由后端暴露队列长度后按 1 秒采样接入")},
            {QStringLiteral("数据状态"), QStringLiteral("后续接入（不估算、不造数）")},
        };
        content.overviewNote = QStringLiteral("队列深度需要后端额外暴露原始帧/包队列长度；当前阶段以“后续”占位，不读取、不估算、不伪造任何数值。此指标已在性能页保留位置，便于后续接入与排序。");
        content.detailNote = QStringLiteral("口径：真实队列长度（当前深度/峰值）尚未由 MediaPipelineStats 提供，因此所有数值与图表均为空态；现有丢帧计数见“丢帧”指标，与本项分开统计。");
    }
    (void)audioBudget;
    (void)chartEmptyCapture;
    (void)chartEmptyOutput;
    (void)viewText;

    if (content.chart.samples.size() > 60) {
        content.chart.samples = content.chart.samples.mid(content.chart.samples.size() - 60);
    }
    return content;
}

} // 命名空间 labbeam::ui
