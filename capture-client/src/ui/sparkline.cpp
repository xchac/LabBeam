#include "sparkline.h"

#include "theme.h"

#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>

#include <algorithm>
#include <cmath>

namespace labbeam::ui {
namespace {

// 取一个较小的“整齐”上限，让目标引导线落在可读高度，
// 而不是贴着图表顶部。
double niceCeil(double value)
{
    if (!(value > 0.0)) {
        return 1.0;
    }
    const double exponent = std::pow(10.0, std::floor(std::log10(value)));
    static const double steps[] = {1.0, 1.2, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0, 5.0, 6.0, 8.0, 10.0};
    for (double step : steps) {
        if (value <= step * exponent + 1e-9) {
            return step * exponent;
        }
    }
    return 10.0 * exponent;
}

} // 匿名命名空间

SparklineWidget::SparklineWidget(QWidget* parent)
    : QWidget(parent)
    , color_(color::Accent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(38);
}

void SparklineWidget::setColor(const QColor& color)
{
    if (color_ == color) {
        return;
    }
    color_ = color;
    update();
}

void SparklineWidget::setChartKind(ChartKind kind)
{
    if (kind_ == kind) {
        return;
    }
    kind_ = kind;
    update();
}

void SparklineWidget::setSamples(const QVector<double>& samples)
{
    if (samples_ == samples) {
        return;
    }
    samples_ = samples;
    update();
}

void SparklineWidget::setGuide(bool enabled, double value)
{
    if (guide_ == enabled && (!enabled || qFuzzyCompare(guideValue_ + 1.0, value + 1.0))) {
        return;
    }
    guide_ = enabled;
    guideValue_ = value;
    update();
}

void SparklineWidget::setFixedRange(bool enabled, double min, double max)
{
    if (fixedRange_ == enabled && (!enabled || (qFuzzyCompare(fixedMin_ + 1.0, min + 1.0)
                                                && qFuzzyCompare(fixedMax_ + 1.0, max + 1.0)))) {
        return;
    }
    fixedRange_ = enabled;
    fixedMin_ = min;
    fixedMax_ = max;
    update();
}

QSize SparklineWidget::sizeHint() const
{
    return QSize(200, 38);
}

QSize SparklineWidget::minimumSizeHint() const
{
    return QSize(40, 38);
}

void SparklineWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF area = QRectF(rect()).adjusted(0.5, 3.0, -0.5, -2.0);
    if (area.width() <= 2.0 || area.height() <= 2.0) {
        return;
    }
    switch (kind_) {
    case ChartKind::Aspect:
        paintAspect(painter, area);
        return;
    case ChartKind::Ruler:
        paintRuler(painter, area);
        return;
    case ChartKind::Line:
        paintLine(painter, area);
        return;
    }
}

void SparklineWidget::paintLine(QPainter& painter, const QRectF& area) const
{
    // --------------------------------------------------------------- Y 轴范围
    double yMin = 0.0;
    double yMax = 1.0;
    if (fixedRange_) {
        yMin = fixedMin_;
        yMax = fixedMax_;
    } else {
        double peak = 0.0;
        for (double value : samples_) {
            peak = std::max(peak, value);
        }
        if (guide_) {
            peak = std::max(peak, guideValue_);
        }
        yMax = niceCeil(peak * 1.15);
        yMin = 0.0;
    }
    if (yMax - yMin < 1e-9) {
        yMax = yMin + 1.0;
    }
    const auto mapY = [&](double value) {
        const double t = std::clamp((value - yMin) / (yMax - yMin), 0.0, 1.0);
        return area.bottom() - t * area.height();
    };

    // --------------------------------------------------------------- 网格线
    const QColor grid(15, 23, 42, 11);
    painter.setPen(QPen(grid, 1.0));
    for (int i = 1; i <= 2; ++i) {
        const double y = area.top() + area.height() * static_cast<double>(i) / 3.0;
        painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
    }
    painter.setPen(QPen(QColor(15, 23, 42, 16), 1.0));
    painter.drawLine(QPointF(area.left(), area.bottom()), QPointF(area.right(), area.bottom()));

    // --------------------------------------------------------------- 目标引导线
    if (guide_ && guideValue_ >= yMin && guideValue_ <= yMax) {
        QPen guidePen(QColor(15, 23, 42, 46), 1.0);
        guidePen.setStyle(Qt::CustomDashLine);
        guidePen.setDashPattern({3.0, 3.0});
        painter.setPen(guidePen);
        const double y = mapY(guideValue_);
        painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
    }

    // ------------------------------------------------------------------ 空态
    const int count = samples_.size();
    if (count == 0) {
        QPen basePen(QColor(15, 23, 42, 30), 1.0);
        basePen.setStyle(Qt::CustomDashLine);
        basePen.setDashPattern({3.0, 3.0});
        painter.setPen(basePen);
        painter.drawLine(QPointF(area.left(), area.bottom() - 0.5), QPointF(area.right(), area.bottom() - 0.5));
        return;
    }

    QVector<QPointF> points;
    points.reserve(count);
    for (int i = 0; i < count; ++i) {
        const double x = count == 1
                             ? area.right()
                             : area.left() + area.width() * static_cast<double>(i) / static_cast<double>(count - 1);
        points.append(QPointF(x, mapY(samples_.at(i))));
    }

    painter.save();
    painter.setClipRect(area.adjusted(-1.0, -3.0, 1.0, 3.0));

    if (count == 1) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color_);
        painter.drawEllipse(points.first(), 2.6, 2.6);
        painter.restore();
        return;
    }

    // 在像素点上做单调三次 Hermite（Fritsch-Carlson）插值：
    // 像参考卡片一样平滑，又不会在真实峰值处过冲。
    const int n = points.size();
    QVector<double> h(n - 1);
    QVector<double> delta(n - 1);
    for (int i = 0; i < n - 1; ++i) {
        h[i] = points.at(i + 1).x() - points.at(i).x();
        delta[i] = h[i] > 0.0 ? (points.at(i + 1).y() - points.at(i).y()) / h[i] : 0.0;
    }
    QVector<double> tangent(n, 0.0);
    tangent[0] = delta.first();
    tangent[n - 1] = delta.last();
    for (int i = 1; i < n - 1; ++i) {
        tangent[i] = (delta.at(i - 1) * delta.at(i) <= 0.0) ? 0.0 : (delta.at(i - 1) + delta.at(i)) * 0.5;
    }
    for (int i = 0; i < n - 1; ++i) {
        if (delta.at(i) == 0.0) {
            tangent[i] = 0.0;
            tangent[i + 1] = 0.0;
            continue;
        }
        const double a = tangent.at(i) / delta.at(i);
        const double b = tangent.at(i + 1) / delta.at(i);
        const double sum = a * a + b * b;
        if (sum > 9.0) {
            const double scale = 3.0 / std::sqrt(sum);
            tangent[i] = scale * a * delta.at(i);
            tangent[i + 1] = scale * b * delta.at(i);
        }
    }

    QPainterPath line;
    line.moveTo(points.first());
    for (int i = 0; i < n - 1; ++i) {
        const QPointF& p0 = points.at(i);
        const QPointF& p1 = points.at(i + 1);
        const double third = h.at(i) / 3.0;
        line.cubicTo(QPointF(p0.x() + third, p0.y() + tangent.at(i) * third),
                     QPointF(p1.x() - third, p1.y() - tangent.at(i + 1) * third),
                     p1);
    }

    QPainterPath fill = line;
    fill.lineTo(points.last().x(), area.bottom());
    fill.lineTo(points.first().x(), area.bottom());
    fill.closeSubpath();

    QLinearGradient gradient(0.0, area.top(), 0.0, area.bottom());
    QColor top = color_;
    top.setAlpha(58);
    QColor bottom = color_;
    bottom.setAlpha(0);
    gradient.setColorAt(0.0, top);
    gradient.setColorAt(0.65, QColor(color_.red(), color_.green(), color_.blue(), 10));
    gradient.setColorAt(1.0, bottom);
    painter.setPen(Qt::NoPen);
    painter.setBrush(gradient);
    painter.drawPath(fill);

    QPen linePen(color_);
    linePen.setWidthF(1.75);
    linePen.setCapStyle(Qt::RoundCap);
    linePen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(linePen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(line);

    // 末端圆点，带一圈淡淡的光晕。
    const QPointF last = points.last();
    painter.setPen(Qt::NoPen);
    QColor halo = color_;
    halo.setAlpha(38);
    painter.setBrush(halo);
    painter.drawEllipse(last, 5.0, 5.0);
    painter.setBrush(color_);
    painter.drawEllipse(last, 2.3, 2.3);
    painter.restore();
}

void SparklineWidget::paintAspect(QPainter& painter, const QRectF& area) const
{
    const qreal height = std::min(area.height() - 4.0, 30.0);
    const qreal width = height * 16.0 / 9.0;
    const QRectF frame(area.left(), area.center().y() - height / 2.0, width, height);
    painter.setPen(QPen(QColor(15, 23, 42, 42), 1.2));
    painter.setBrush(QColor(15, 23, 42, 5));
    painter.drawRoundedRect(frame, 4.0, 4.0);
    painter.setPen(QPen(QColor(15, 23, 42, 26), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(frame.adjusted(4.0, 4.0, -4.0, -4.0), 2.5, 2.5);

    QFont label = uiFont(11, 500, true);
    painter.setFont(label);
    painter.setPen(color::Text3);
    const QString caption = QStringLiteral("16:9");
    painter.drawText(QRectF(frame.right() + 10.0, area.top(), 80.0, area.height()),
                     Qt::AlignLeft | Qt::AlignVCenter, caption);
}

void SparklineWidget::paintRuler(QPainter& painter, const QRectF& area) const
{
    const qreal y = area.center().y();
    const qreal left = area.left();
    const qreal right = area.right();
    painter.setPen(QPen(QColor(15, 23, 42, 26), 1.2));
    painter.drawLine(QPointF(left, y), QPointF(right, y));

    const QColor tick(15, 23, 42, 40);
    painter.setPen(QPen(tick, 1.2));
    for (int i = 0; i <= 4; ++i) {
        const qreal x = left + (right - left) * static_cast<qreal>(i) / 4.0;
        const qreal half = (i % 2 == 0) ? 4.0 : 2.5;
        painter.drawLine(QPointF(x, y - half), QPointF(x, y + half));
    }

    // 三分之一刻度处的平静标记：表示目标刚好落在预算上。
    const qreal x = left + (right - left) / 3.0;
    painter.setPen(Qt::NoPen);
    QColor halo = color_;
    halo.setAlpha(36);
    painter.setBrush(halo);
    painter.drawEllipse(QPointF(x, y), 5.0, 5.0);
    painter.setBrush(color_);
    painter.drawEllipse(QPointF(x, y), 2.3, 2.3);
}

} // 命名空间 labbeam::ui
