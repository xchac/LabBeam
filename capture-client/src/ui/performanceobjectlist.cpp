#include "performanceobjectlist.h"

#include "theme.h"

#include <QFontMetrics>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QResizeEvent>

#include <cmath>

namespace labbeam::ui {

namespace {
constexpr int kRowHeight = 62;
constexpr int kRowGap = 6;
constexpr int kAnimationMs = 200;
constexpr int kListWidth = 312;
constexpr int kGripWidth = 24;

QString elideText(const QFont& font, const QString& text, qreal width)
{
    if (width <= 0.0) {
        return QString();
    }
    return QFontMetrics(font).elidedText(text, Qt::ElideRight, qRound(width));
}

// 行内迷你曲线：与卡片/大图同一视觉语言，但省略网格/目标线。
void paintMiniChart(QPainter& painter, const QRectF& area, const QVector<double>& samples, const QColor& color)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (area.width() <= 2.0 || area.height() <= 2.0) {
        painter.restore();
        return;
    }

    painter.setPen(QPen(QColor(QStringLiteral("#EDF1F6")), 1.0));
    painter.drawLine(QPointF(area.left(), area.bottom()), QPointF(area.right(), area.bottom()));

    if (samples.isEmpty()) {
        painter.restore();
        return;
    }
    double maxValue = 0.0;
    for (double v : samples) {
        maxValue = qMax(maxValue, v);
    }
    double top = qMax(maxValue * 1.18, 1.0);
    if (samples.size() > 1) {
        const double exponent = std::floor(std::log10(top));
        const double base = std::pow(10.0, exponent);
        const double fraction = top / base;
        double nice = 10.0;
        if (fraction <= 1.0) {
            nice = 1.0;
        } else if (fraction <= 1.5) {
            nice = 1.5;
        } else if (fraction <= 2.0) {
            nice = 2.0;
        } else if (fraction <= 3.0) {
            nice = 3.0;
        } else if (fraction <= 4.0) {
            nice = 4.0;
        } else if (fraction <= 5.0) {
            nice = 5.0;
        } else if (fraction <= 6.0) {
            nice = 6.0;
        } else if (fraction <= 8.0) {
            nice = 8.0;
        }
        top = nice * base;
    }

    const int n = samples.size();
    QVector<QPointF> points;
    points.reserve(n);
    for (int i = 0; i < n; ++i) {
        const double x = n > 1 ? area.left() + area.width() * i / (n - 1) : area.right();
        const double t = qBound(0.0, samples.at(i) / top, 1.0);
        points.append(QPointF(x, area.bottom() - t * (area.height() - 4.0) - 2.0));
    }

    QPainterPath path;
    path.moveTo(points.first());
    if (n > 1) {
        QVector<double> delta(n - 1, 0.0);
        for (int i = 0; i < n - 1; ++i) {
            const double dx = points.at(i + 1).x() - points.at(i).x();
            delta[i] = dx > 0.0 ? (points.at(i + 1).y() - points.at(i).y()) / dx : 0.0;
        }
        QVector<double> tangent(n, 0.0);
        tangent[0] = delta[0];
        tangent[n - 1] = delta[n - 2];
        for (int i = 1; i < n - 1; ++i) {
            if (delta[i - 1] * delta[i] <= 0.0) {
                tangent[i] = 0.0;
            } else {
                double m = (delta[i - 1] + delta[i]) * 0.5;
                const double limit = 3.0 * qMin(std::fabs(delta[i - 1]), std::fabs(delta[i]));
                if (std::fabs(m) > limit) {
                    m = limit * (m < 0.0 ? -1.0 : 1.0);
                }
                tangent[i] = m;
            }
        }
        for (int i = 0; i < n - 1; ++i) {
            const QPointF p0 = points.at(i);
            const QPointF p1 = points.at(i + 1);
            const double dx = p1.x() - p0.x();
            path.cubicTo(QPointF(p0.x() + dx / 3.0, p0.y() + tangent[i] * dx / 3.0),
                         QPointF(p1.x() - dx / 3.0, p1.y() - tangent[i + 1] * dx / 3.0), p1);
        }
    }

    if (n > 1) {
        QPainterPath areaPath = path;
        areaPath.lineTo(points.last().x(), area.bottom());
        areaPath.lineTo(points.first().x(), area.bottom());
        areaPath.closeSubpath();
        QLinearGradient gradient(0.0, area.top(), 0.0, area.bottom());
        gradient.setColorAt(0.0, QColor(color.red(), color.green(), color.blue(), 48));
        gradient.setColorAt(1.0, QColor(color.red(), color.green(), color.blue(), 2));
        painter.setPen(Qt::NoPen);
        painter.setBrush(gradient);
        painter.drawPath(areaPath);
    }

    QPen linePen(color);
    linePen.setWidthF(1.6);
    linePen.setCapStyle(Qt::RoundCap);
    linePen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(linePen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);

    const QPointF end = points.last();
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(color.red(), color.green(), color.blue(), 40));
    painter.drawEllipse(end, 4.0, 4.0);
    painter.setBrush(color);
    painter.drawEllipse(end, 2.0, 2.0);
    painter.restore();
}

} // 匿名命名空间

PerformanceObjectList::PerformanceObjectList(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("performanceObjectList"));
    setAttribute(Qt::WA_Hover, true);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName(QStringLiteral("性能对象列表"));
    setToolTip(QStringLiteral("点击选择性能对象；拖动左侧 ⋮⋮ 手柄或使用上移/下移/置顶按钮调整顺序（Alt+↑/↓ 移动，Alt+Home 置顶）"));

    anim_ = new QPropertyAnimation(this, "indicatorY", this);
    anim_->setDuration(kAnimationMs);
    anim_->setEasingCurve(QEasingCurve::OutCubic);

    updateFixedHeight();
}

void PerformanceObjectList::updateFixedHeight()
{
    const int n = qMax(1, objects_.size());
    setFixedHeight(n * kRowHeight + (n - 1) * kRowGap);
}

QSize PerformanceObjectList::sizeHint() const
{
    return QSize(kListWidth, height() > 0 ? height() : 12 * kRowHeight + 11 * kRowGap);
}

QSize PerformanceObjectList::minimumSizeHint() const
{
    return QSize(280, sizeHint().height());
}

int PerformanceObjectList::yForIndex(int index) const
{
    return qRound(rowTop(index));
}

void PerformanceObjectList::setObjects(const QVector<PerformanceObject>& objects)
{
    objects_ = objects;
    if (current_ >= objects_.size()) {
        current_ = qMax(0, objects_.size() - 1);
    }
    if (hover_ >= objects_.size()) {
        hover_ = -1;
    }
    updateFixedHeight();
    if (anim_->state() != QAbstractAnimation::Running) {
        setIndicatorY(rowTop(current_));
    }
    update();
}

void PerformanceObjectList::applyOrder(const QVector<PerformanceObject>& objects, int selectedIndex, bool animate)
{
    objects_ = objects;
    current_ = qBound(0, selectedIndex, qMax(0, objects_.size() - 1));
    hover_ = -1;
    resetDrag();
    updateFixedHeight();
    const qreal target = rowTop(current_);
    if (!animate || !isVisible()) {
        anim_->stop();
        setIndicatorY(target);
    } else if (!qFuzzyCompare(indicatorY_ + 1.0, target + 1.0)) {
        // 从当前高亮位置出发，拖动当前项后高亮平滑滑到新位置。
        anim_->stop();
        anim_->setStartValue(indicatorY_);
        anim_->setEndValue(target);
        anim_->start();
    }
    update();
}

qreal PerformanceObjectList::rowTop(int index) const
{
    if (index < 0) {
        return 0.0;
    }
    return index * (kRowHeight + kRowGap);
}

QRectF PerformanceObjectList::rowRect(int index) const
{
    return QRectF(0.0, rowTop(index), width(), kRowHeight);
}

int PerformanceObjectList::rowAt(const QPoint& pos) const
{
    for (int i = 0; i < objects_.size(); ++i) {
        if (rowRect(i).contains(pos)) {
            return i;
        }
    }
    return -1;
}

int PerformanceObjectList::insertionSlot(const QPoint& pos) const
{
    const qreal stride = kRowHeight + kRowGap;
    const int slot = qRound((pos.y() + kRowGap / 2.0) / stride);
    return qBound(0, slot, objects_.size());
}

qreal PerformanceObjectList::slotY(int slot) const
{
    const qreal stride = kRowHeight + kRowGap;
    return qBound(0.0, slot * stride - kRowGap / 2.0, static_cast<qreal>(height()));
}

void PerformanceObjectList::resetDrag()
{
    if (dragIndex_ >= 0) {
        dragIndex_ = -1;
        dragActive_ = false;
        dragSlot_ = -1;
    }
}

void PerformanceObjectList::setIndicatorY(qreal y)
{
    if (qFuzzyCompare(indicatorY_ + 1.0, y + 1.0)) {
        return;
    }
    indicatorY_ = y;
    update();
}

void PerformanceObjectList::setCurrentIndex(int index, bool animate)
{
    if (objects_.isEmpty()) {
        return;
    }
    index = qBound(0, index, objects_.size() - 1);
    if (index == current_) {
        return;
    }
    current_ = index;
    const qreal target = rowTop(current_);
    if (!animate || !isVisible() || height() <= 0) {
        anim_->stop();
        setIndicatorY(target);
    } else if (!qFuzzyCompare(indicatorY_ + 1.0, target + 1.0)) {
        anim_->stop();
        anim_->setStartValue(indicatorY_);
        anim_->setEndValue(target);
        anim_->start();
    }
    update();
    emit currentChanged(index);
}

void PerformanceObjectList::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    if (objects_.isEmpty()) {
        return;
    }

    // 1) 每行基础卡片。
    for (int i = 0; i < objects_.size(); ++i) {
        const bool dragSource = dragActive_ && i == dragIndex_;
        const QRectF row = rowRect(i).adjusted(0.5, 0.5, -0.5, -0.5);
        QColor border = color::Border;
        if (dragSource) {
            border = QColor(37, 99, 235, 170);
        } else if (hover_ == i && i != current_) {
            border = color::BorderStrong;
        }
        painter.setPen(QPen(border, dragSource ? 1.5 : 1.0));
        painter.setBrush(dragSource ? QColor(37, 99, 235, 10) : color::Surface);
        painter.drawRoundedRect(row, 11.0, 11.0);
    }

    // 2) 选中高亮（随 indicatorY_ 滑动），位于内容之下。
    if (current_ >= 0 && current_ < objects_.size()) {
        const QRectF highlight(0.5, indicatorY_ + 0.5, width() - 1.0, kRowHeight - 1.0);
        painter.setPen(QPen(QColor(37, 99, 235, 110), 1.0));
        painter.setBrush(QColor(37, 99, 235, 16));
        painter.drawRoundedRect(highlight, 11.0, 11.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color::Accent);
        painter.drawRoundedRect(QRectF(3.0, indicatorY_ + 17.0, 3.0, kRowHeight - 34.0), 1.5, 1.5);
    }

    // 3) 行内容。
    for (int i = 0; i < objects_.size(); ++i) {
        const PerformanceObject& object = objects_.at(i);
        const QRectF row = rowRect(i);
        const qreal top = row.top();
        const bool active = (i == current_) || (hover_ == i);

        // 拖拽手柄（⋮⋮，两列三点）。
        const QColor gripColor = active ? color::Text3 : QColor(QStringLiteral("#A9B6C8"));
        painter.setPen(Qt::NoPen);
        painter.setBrush(gripColor);
        for (int col = 0; col < 2; ++col) {
            for (int dotRow = 0; dotRow < 3; ++dotRow) {
                painter.drawEllipse(QPointF(9.0 + col * 5.0, top + 25.0 + dotRow * 6.0), 1.35, 1.35);
            }
        }

        // 图标色块。
        const QRectF tile(row.left() + 22.0, top + 17.0, 28.0, 28.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(object.color.red(), object.color.green(), object.color.blue(), 26));
        painter.drawRoundedRect(tile, 8.0, 8.0);
        paintIcon(painter, object.icon, object.color, tile.adjusted(6.0, 6.0, -6.0, -6.0));

        const qreal textLeft = row.left() + 56.0;
        const qreal textRight = row.right() - 12.0 - 80.0 - 6.0;
        const qreal textWidth = qMax(24.0, textRight - textLeft);

        // 标题（带"后续"徽标时让出徽标宽度）。
        QFont titleFont = uiFont(12, 600);
        painter.setFont(titleFont);
        qreal titleWidth = textWidth;
        QRectF badgeRect;
        if (!object.badge.isEmpty()) {
            QFont badgeFont = uiFont(10, 600);
            const qreal badgeWidth = QFontMetrics(badgeFont).horizontalAdvance(object.badge) + 12.0;
            badgeRect = QRectF(textLeft + textWidth - badgeWidth, top + 6.0, badgeWidth, 16.0);
            titleWidth = qMax(20.0, textWidth - badgeWidth - 6.0);
        }
        painter.setPen(color::Text);
        painter.drawText(QRectF(textLeft, top + 4.0, titleWidth, 17.0), Qt::AlignLeft | Qt::AlignVCenter,
                         elideText(titleFont, object.title, titleWidth));
        if (!object.badge.isEmpty()) {
            QFont badgeFont = uiFont(10, 600);
            painter.setFont(badgeFont);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(QStringLiteral("#FFF4E5")));
            painter.drawRoundedRect(badgeRect, 5.0, 5.0);
            painter.setPen(QColor(QStringLiteral("#B45309")));
            painter.drawText(badgeRect, Qt::AlignCenter, object.badge);
        }

        // 当前值 + 单位。
        QFont valueFont = uiFont(17, 600, true);
        painter.setFont(valueFont);
        painter.setPen(object.warning ? color::WarningInk : color::Text);
        const QFontMetrics valueMetrics(valueFont);
        const QString valueText = object.value.isEmpty() ? QStringLiteral("—") : object.value;
        const qreal valueWidth = qMin<qreal>(textWidth, valueMetrics.horizontalAdvance(valueText) + 2.0);
        painter.drawText(QRectF(textLeft, top + 20.0, valueWidth, 23.0), Qt::AlignLeft | Qt::AlignVCenter, valueText);
        if (!object.unit.isEmpty() && valueText != QStringLiteral("—")) {
            painter.setFont(uiFont(10, 500));
            painter.setPen(color::Text3);
            painter.drawText(QRectF(textLeft + valueWidth + 4.0, top + 25.0, qMax(0.0, textWidth - valueWidth - 4.0), 16.0),
                             Qt::AlignLeft | Qt::AlignVCenter, object.unit);
        }

        // 说明。
        QFont subFont = uiFont(11, 400);
        painter.setFont(subFont);
        painter.setPen(color::Text3);
        painter.drawText(QRectF(textLeft, top + 43.0, textWidth, 15.0), Qt::AlignLeft | Qt::AlignVCenter,
                         elideText(subFont, object.subtitle, textWidth));

        // 迷你曲线。
        const QRectF chartRect(row.right() - 12.0 - 78.0, top + 13.0, 78.0, 36.0);
        paintMiniChart(painter, chartRect, object.samples, object.color);
    }

    // 4) 拖动插入位置指示线。
    if (dragActive_ && dragSlot_ >= 0 && dragIndex_ >= 0) {
        const qreal y = slotY(qBound(0, dragSlot_, objects_.size()));
        painter.setPen(QPen(color::Accent, 2.0, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(8.0, y), QPointF(width() - 8.0, y));
        painter.setPen(Qt::NoPen);
        painter.setBrush(color::Accent);
        painter.drawEllipse(QPointF(8.0, y), 3.0, 3.0);
        painter.drawEllipse(QPointF(width() - 8.0, y), 3.0, 3.0);
    }

    if (hasFocus() && current_ >= 0 && current_ < objects_.size()) {
        painter.setPen(QPen(QColor(37, 99, 235, 80), 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(rowRect(current_).adjusted(1.0, 1.0, -1.0, -1.0), 10.0, 10.0);
    }
}

void PerformanceObjectList::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        const int index = rowAt(event->pos());
        if (index >= 0) {
            setFocus(Qt::MouseFocusReason);
            if (event->pos().x() <= kGripWidth) {
                // 按住拖拽手柄：进入待拖拽状态，不改变选中项。
                dragIndex_ = index;
                dragActive_ = false;
                dragSlot_ = index;
                pressPos_ = event->pos();
                event->accept();
                return;
            }
            setCurrentIndex(index, true);
            event->accept();
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void PerformanceObjectList::mouseMoveEvent(QMouseEvent* event)
{
    if (dragIndex_ >= 0) {
        if (!dragActive_ && (event->pos() - pressPos_).manhattanLength() >= 5) {
            dragActive_ = true;
            setCursor(Qt::ClosedHandCursor);
            emit dragStateChanged(true);
        }
        if (dragActive_) {
            dragSlot_ = insertionSlot(event->pos());
            update();
        }
        event->accept();
        return;
    }
    const int index = rowAt(event->pos());
    if (index != hover_) {
        hover_ = index;
        setCursor(index >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void PerformanceObjectList::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && dragIndex_ >= 0) {
        const int from = dragIndex_;
        const bool wasActive = dragActive_;
        const int slot = qBound(0, dragSlot_, objects_.size());
        resetDrag();
        setCursor(Qt::PointingHandCursor);
        if (wasActive) {
            emit dragStateChanged(false);
            int to = slot > from ? slot - 1 : slot;
            to = qBound(0, to, qMax(0, objects_.size() - 1));
            if (to != from) {
                update();
                emit reorderRequested(from, to);
                event->accept();
                return;
            }
        }
        update();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void PerformanceObjectList::leaveEvent(QEvent* event)
{
    Q_UNUSED(event);
    if (hover_ != -1 && dragIndex_ < 0) {
        hover_ = -1;
        update();
    }
}

void PerformanceObjectList::keyPressEvent(QKeyEvent* event)
{
    const bool alt = event->modifiers().testFlag(Qt::AltModifier);
    if (alt && (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down || event->key() == Qt::Key_Home)) {
        int to = current_;
        if (event->key() == Qt::Key_Up) {
            to = current_ - 1;
        } else if (event->key() == Qt::Key_Down) {
            to = current_ + 1;
        } else {
            to = 0;
        }
        to = qBound(0, to, qMax(0, objects_.size() - 1));
        if (to != current_) {
            emit reorderRequested(current_, to);
            event->accept();
            return;
        }
    }
    int next = current_;
    switch (event->key()) {
    case Qt::Key_Up:
        next = qMax(0, current_ - 1);
        break;
    case Qt::Key_Down:
        next = qMin(objects_.size() - 1, current_ + 1);
        break;
    case Qt::Key_Home:
        next = 0;
        break;
    case Qt::Key_End:
        next = objects_.size() - 1;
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

void PerformanceObjectList::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    anim_->stop();
    setIndicatorY(rowTop(current_));
    update();
}

} // 命名空间 labbeam::ui
