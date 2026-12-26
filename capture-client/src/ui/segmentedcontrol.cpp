#include "segmentedcontrol.h"

#include "theme.h"

#include <QFontMetrics>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QResizeEvent>

namespace labbeam::ui {

namespace {
constexpr int kInset = 3;
constexpr int kAnimationMs = 170;
} // 匿名命名空间

SegmentedControl::SegmentedControl(const QStringList& items, QWidget* parent, int height)
    : QWidget(parent)
    , items_(items)
    , controlHeight_(height)
{
    setObjectName(QStringLiteral("segmentedControl"));
    setAttribute(Qt::WA_Hover, true);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setFixedHeight(controlHeight_);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setAccessibleName(QStringLiteral("分段选择"));

    const QFontMetrics metrics(uiFont(12, 500));
    int maxWidth = 64;
    for (const QString& item : items_) {
        maxWidth = qMax(maxWidth, metrics.horizontalAdvance(item) + 30);
    }
    itemWidth_ = maxWidth;
    setFixedWidth(itemWidth_ * qMax(1, items_.size()));

    anim_ = new QPropertyAnimation(this, "indicatorPos", this);
    anim_->setDuration(kAnimationMs);
    anim_->setEasingCurve(QEasingCurve::OutCubic);

    relayoutRects();
    indicatorPos_ = targetPos();
}

QSize SegmentedControl::sizeHint() const
{
    return QSize(itemWidth_ * qMax(1, items_.size()), controlHeight_);
}

QSize SegmentedControl::minimumSizeHint() const
{
    return sizeHint();
}

void SegmentedControl::relayoutRects()
{
    rects_.clear();
    for (int i = 0; i < items_.size(); ++i) {
        rects_.append(QRect(i * itemWidth_, 0, itemWidth_, height() > 0 ? height() : controlHeight_));
    }
}

qreal SegmentedControl::targetPos() const
{
    if (current_ < 0 || current_ >= rects_.size()) {
        return 0.0;
    }
    return rects_.at(current_).x();
}

int SegmentedControl::itemAt(const QPoint& pos) const
{
    for (int i = 0; i < rects_.size(); ++i) {
        if (rects_.at(i).contains(pos)) {
            return i;
        }
    }
    return -1;
}

void SegmentedControl::setIndicatorPos(qreal pos)
{
    if (qFuzzyCompare(indicatorPos_ + 1.0, pos + 1.0)) {
        return;
    }
    indicatorPos_ = pos;
    update();
}

void SegmentedControl::setCurrentIndex(int index, bool animate)
{
    if (items_.isEmpty()) {
        return;
    }
    index = qBound(0, index, items_.size() - 1);
    const bool changed = index != current_;
    current_ = index;
    const qreal target = targetPos();

    if (!animate || !isVisible() || rects_.isEmpty()) {
        anim_->stop();
        setIndicatorPos(target);
        update();
    } else if (!qFuzzyCompare(indicatorPos_ + 1.0, target + 1.0)) {
        // 从当前滑块位置继续，快速连续切换不跳变。
        anim_->stop();
        anim_->setStartValue(indicatorPos_);
        anim_->setEndValue(target);
        anim_->start();
    }
    if (changed) {
        update();
        emit currentChanged(index);
    }
}

void SegmentedControl::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    // 轨道。
    const QRectF track(0.5, 0.5, width() - 1.0, height() - 1.0);
    painter.setPen(QPen(QColor(QStringLiteral("#ECF0F6")), 1.0));
    painter.setBrush(QColor(QStringLiteral("#F2F5F9")));
    painter.drawRoundedRect(track, 8.0, 8.0);

    // 选中滑块（滑动）。
    if (!rects_.isEmpty()) {
        const QRectF pill(indicatorPos_ + kInset, kInset, itemWidth_ - kInset * 2, height() - kInset * 2);
        painter.setPen(QPen(color::Border, 1.0));
        painter.setBrush(color::Surface);
        painter.drawRoundedRect(pill, 6.0, 6.0);
    }

    for (int i = 0; i < rects_.size(); ++i) {
        const bool selected = i == current_;
        const bool hovered = i == hover_;
        painter.setFont(uiFont(12, selected ? 600 : 500));
        painter.setPen(selected ? color::Text : (hovered ? color::Text : color::Text2));
        painter.drawText(rects_.at(i), Qt::AlignCenter, items_.at(i));
    }

    if (hasFocus()) {
        painter.setPen(QPen(QColor(37, 99, 235, 80), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(track.adjusted(0.5, 0.5, -0.5, -0.5), 7.0, 7.0);
    }
}

void SegmentedControl::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        const int index = itemAt(event->pos());
        if (index >= 0) {
            setFocus(Qt::MouseFocusReason);
            setCurrentIndex(index, true);
            event->accept();
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void SegmentedControl::mouseMoveEvent(QMouseEvent* event)
{
    const int index = itemAt(event->pos());
    if (index != hover_) {
        hover_ = index;
        setCursor(index >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void SegmentedControl::leaveEvent(QEvent* event)
{
    Q_UNUSED(event);
    if (hover_ != -1) {
        hover_ = -1;
        update();
    }
}

void SegmentedControl::keyPressEvent(QKeyEvent* event)
{
    int next = current_;
    switch (event->key()) {
    case Qt::Key_Left:
        next = qMax(0, current_ - 1);
        break;
    case Qt::Key_Right:
        next = qMin(items_.size() - 1, current_ + 1);
        break;
    default:
        QWidget::keyPressEvent(event);
        return;
    }
    if (next != current_) {
        setCurrentIndex(next, true);
    }
    event->accept();
}

void SegmentedControl::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    relayoutRects();
    anim_->stop();
    setIndicatorPos(targetPos());
    update();
}

} // 命名空间 labbeam::ui
