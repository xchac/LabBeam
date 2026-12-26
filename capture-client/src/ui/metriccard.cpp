#include "metriccard.h"

#include "elidedlabel.h"
#include "sparkline.h"
#include "theme.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QEnterEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPaintEvent>
#include <QVBoxLayout>

namespace labbeam::ui {

MetricCard::MetricCard(const QString& id, QWidget* parent)
    : QWidget(parent)
    , id_(id)
{
    const MetricDescriptor* descriptor = findMetric(id);
    title_ = descriptor ? descriptor->title : id;
    const QColor hue = descriptor ? hueColor(descriptor->hue) : color::Accent;

    setObjectName(QStringLiteral("metricCard_") + id);
    setAttribute(Qt::WA_Hover, true);
    setFixedHeight(148);
    setMinimumWidth(172);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setContextMenuPolicy(Qt::DefaultContextMenu);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 11, 16, 11);
    layout->setSpacing(0);

    dot_ = new QLabel(this);
    dot_->setFixedSize(8, 8);
    dot_->setStyleSheet(QStringLiteral("background:%1;border-radius:4px;").arg(hue.name()));
    dot_->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    titleLabel_ = new ElidedLabel(this);
    titleLabel_->applyFont(12, 500, false);
    titleLabel_->setTextColor(color::Text2);
    titleLabel_->setText(title_);
    titleLabel_->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    tagLabel_ = new QLabel(this);
    tagLabel_->setFont(uiFont(11, 400, true));
    tagLabel_->setStyleSheet(QStringLiteral("color:%1;background:transparent;").arg(color::Text3.name()));
    tagLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    tagLabel_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    tagLabel_->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(6);
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->addWidget(dot_, 0, Qt::AlignVCenter);
    topRow->addWidget(titleLabel_, 1);
    topRow->addWidget(tagLabel_, 0, Qt::AlignVCenter);

    valueLabel_ = new QLabel(QStringLiteral("—"), this);
    valueLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    valueLabel_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    valueLabel_->setStyleSheet(QStringLiteral("background:transparent;"));

    unitLabel_ = new QLabel(this);
    unitLabel_->setContentsMargins(0, 0, 0, 4);
    unitLabel_->setFont(uiFont(12, 500, true));
    unitLabel_->setStyleSheet(QStringLiteral("color:%1;background:transparent;").arg(color::Text3.name()));
    unitLabel_->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    auto* valueRow = new QHBoxLayout();
    valueRow->setSpacing(5);
    valueRow->setContentsMargins(0, 0, 0, 0);
    valueRow->addWidget(valueLabel_, 0, Qt::AlignBottom);
    valueRow->addWidget(unitLabel_, 0, Qt::AlignBottom);
    valueRow->addStretch(1);

    subtitleLabel_ = new ElidedLabel(this);
    subtitleLabel_->applyFont(11, 400, false);
    subtitleLabel_->setTextColor(color::Text3);
    subtitleLabel_->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    spark_ = new SparklineWidget(this);
    spark_->setColor(hue);

    layout->addLayout(topRow);
    layout->addSpacing(3);
    layout->addLayout(valueRow);
    layout->addWidget(subtitleLabel_);
    layout->addSpacing(5);
    layout->addWidget(spark_);

    applyValueFont(30);
}

void MetricCard::applyValueFont(int pixelSize)
{
    if (valuePixelSize_ == pixelSize) {
        return;
    }
    valuePixelSize_ = pixelSize;
    valueLabel_->setFont(uiFont(pixelSize, 600, true));
}

void MetricCard::setView(const MetricView& view)
{
    const bool emptyValue = view.value == QLatin1String("—");
    valueLabel_->setText(view.value);
    applyValueFont(view.value.size() > 8 ? 23 : 30);

    QColor valueColor = color::Text;
    if (emptyValue) {
        valueColor = color::Text3;
    } else if (view.warning) {
        valueColor = color::WarningInk;
    }
    valueLabel_->setStyleSheet(QStringLiteral("color:%1;background:transparent;").arg(valueColor.name()));

    unitLabel_->setText(view.unit);
    unitLabel_->setVisible(!view.unit.isEmpty());

    subtitleLabel_->setText(view.subtitle);
    tagLabel_->setText(view.tag);
    tagLabel_->setVisible(!view.tag.isEmpty());

    spark_->setChartKind(view.chart);
    spark_->setSamples(view.samples);
    spark_->setGuide(view.hasGuide, view.guide);
    spark_->setFixedRange(view.fixedRange, view.fixedMin, view.fixedMax);

    QString tooltip = title_;
    const MetricDescriptor* descriptor = findMetric(id_);
    if (descriptor) {
        tooltip = descriptor->description;
    }
    if (!view.tooltip.isEmpty()) {
        tooltip += QStringLiteral("\n") + view.tooltip;
    }
    setToolTip(tooltip);

    QString accessible = title_ + QStringLiteral("：") + view.value;
    if (!view.unit.isEmpty()) {
        accessible += QLatin1Char(' ') + view.unit;
    }
    if (!view.subtitle.isEmpty()) {
        accessible += QStringLiteral("，") + view.subtitle;
    }
    if (view.warning) {
        accessible += QStringLiteral("（注意）");
    }
    setAccessibleName(accessible);
}

QSize MetricCard::sizeHint() const
{
    return QSize(274, 148);
}

QSize MetricCard::minimumSizeHint() const
{
    return QSize(172, 148);
}

void MetricCard::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(QPen(hover_ ? QColor(QStringLiteral("#D3DCE8")) : color::Border, 1.0));
    painter.setBrush(color::Surface);
    painter.drawRoundedRect(box, 16.0, 16.0);
}

void MetricCard::enterEvent(QEnterEvent* event)
{
    hover_ = true;
    update();
    QWidget::enterEvent(event);
}

void MetricCard::leaveEvent(QEvent* event)
{
    hover_ = false;
    update();
    QWidget::leaveEvent(event);
}

void MetricCard::contextMenuEvent(QContextMenuEvent* event)
{
    QMenu menu(this);
    QAction* customize = menu.addAction(QStringLiteral("自定义卡片…"));
    QAction* hide = menu.addAction(QStringLiteral("隐藏此卡片"));
    QAction* chosen = menu.exec(event->globalPos());
    if (chosen == customize) {
        emit customizeRequested();
    } else if (chosen == hide) {
        emit hideRequested();
    }
}

} // 命名空间 labbeam::ui
