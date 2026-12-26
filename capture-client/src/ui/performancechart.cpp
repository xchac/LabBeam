#include "performancechart.h"

#include "theme.h"

#include <QFontMetrics>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

#include <cmath>

namespace labbeam::ui {

namespace {

// 取"整齐"的 Y 轴上限：1.0 / 1.2 / 1.5 / 2 / 2.5 / 3 / 4 / 5 / 6 / 8 × 10^n。
double niceCeil(double value)
{
    if (!(value > 0.0)) {
        return 1.0;
    }
    const double exponent = std::floor(std::log10(value));
    const double base = std::pow(10.0, exponent);
    const double fraction = value / base;
    double nice = 10.0;
    if (fraction <= 1.0) {
        nice = 1.0;
    } else if (fraction <= 1.2) {
        nice = 1.2;
    } else if (fraction <= 1.5) {
        nice = 1.5;
    } else if (fraction <= 2.0) {
        nice = 2.0;
    } else if (fraction <= 2.5) {
        nice = 2.5;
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
    return nice * base;
}

QString formatTick(double value, const QString& unit, double yMax)
{
    int decimals = 0;
    if (unit == QLatin1String("dBFS")) {
        decimals = 0;
    } else if (unit == QLatin1String("Mbps")) {
        decimals = 1;
    } else if (yMax <= 10.0) {
        decimals = 1;
    }
    return QString::number(value, 'f', decimals);
}

// 单调三次 Hermite（Fritsch-Carlson）路径：平滑但不在真实峰值处过冲。
QPainterPath smoothPath(const QVector<QPointF>& points)
{
    QPainterPath path;
    const int n = points.size();
    if (n == 0) {
        return path;
    }
    path.moveTo(points.first());
    if (n == 1) {
        return path;
    }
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
        const QPointF c1(p0.x() + dx / 3.0, p0.y() + tangent[i] * dx / 3.0);
        const QPointF c2(p1.x() - dx / 3.0, p1.y() - tangent[i + 1] * dx / 3.0);
        path.cubicTo(c1, c2, p1);
    }
    return path;
}

} // 匿名命名空间

PerformanceChart::PerformanceChart(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("performanceChart"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumHeight(220);
    setAccessibleName(QStringLiteral("性能曲线图"));
}

void PerformanceChart::setConfig(const Config& config)
{
    config_ = config;
    update();
}

QSize PerformanceChart::sizeHint() const
{
    return QSize(720, 300);
}

QSize PerformanceChart::minimumSizeHint() const
{
    return QSize(360, 220);
}

void PerformanceChart::paintPlaceholder(QPainter& painter, const QRectF& plot) const
{
    painter.save();
    painter.setPen(QPen(QColor(QStringLiteral("#E9EEF5")), 1.0));
    painter.setBrush(QColor(QStringLiteral("#FBFCFE")));
    painter.drawRoundedRect(plot.adjusted(0.5, 0.5, -0.5, -0.5), 10.0, 10.0);
    painter.setClipRect(plot.adjusted(2.0, 2.0, -2.0, -2.0));

    if (config_.kind == ChartKind::Aspect) {
        const bool hasValue = !config_.placeholderValue.isEmpty() && config_.placeholderValue != QStringLiteral("—");
        const QRectF inner = plot.adjusted(28.0, 22.0, -28.0, -22.0);
        const qreal w = qMin(inner.width(), inner.height() * 16.0 / 9.0);
        const qreal h = w * 9.0 / 16.0;
        QRectF frame(inner.center().x() - w / 2.0, inner.center().y() - h / 2.0 - 10.0, w, h);
        if (frame.height() > 20.0) {
            painter.setPen(QPen(QColor(37, 99, 235, 80), 1.5, Qt::DashLine));
            painter.setBrush(QColor(37, 99, 235, 8));
            painter.drawRoundedRect(frame, 10.0, 10.0);
            // 四角取景标记。
            painter.setPen(QPen(QColor(37, 99, 235, 150), 2.0));
            const qreal c = 14.0;
            const QRectF f = frame.adjusted(10.0, 10.0, -10.0, -10.0);
            painter.drawLine(QPointF(f.left(), f.top() + c), QPointF(f.left(), f.top()));
            painter.drawLine(QPointF(f.left(), f.top()), QPointF(f.left() + c, f.top()));
            painter.drawLine(QPointF(f.right() - c, f.top()), QPointF(f.right(), f.top()));
            painter.drawLine(QPointF(f.right(), f.top()), QPointF(f.right(), f.top() + c));
            painter.drawLine(QPointF(f.left(), f.bottom() - c), QPointF(f.left(), f.bottom()));
            painter.drawLine(QPointF(f.left(), f.bottom()), QPointF(f.left() + c, f.bottom()));
            painter.drawLine(QPointF(f.right() - c, f.bottom()), QPointF(f.right(), f.bottom()));
            painter.drawLine(QPointF(f.right(), f.bottom()), QPointF(f.right(), f.bottom() - c));

            painter.setFont(uiFont(28, 600, true));
            painter.setPen(hasValue ? color::Text : color::Text3);
            painter.drawText(frame, Qt::AlignCenter, hasValue ? config_.placeholderValue : QStringLiteral("—"));
        }
        painter.setFont(uiFont(11, 400));
        painter.setPen(color::Text3);
        painter.drawText(QRectF(plot.left() + 12.0, frame.bottom() + 8.0, plot.width() - 24.0, 20.0), Qt::AlignCenter,
                         config_.placeholderNote);
    } else if (config_.kind == ChartKind::Ruler) {
        const double target = config_.placeholderValue.toDouble();
        const QRectF track(plot.left() + 40.0, plot.center().y() - 14.0, plot.width() - 80.0, 44.0);
        painter.setFont(uiFont(11, 400, true));
        for (int v = 0; v <= 120; v += 10) {
            const qreal x = track.left() + track.width() * v / 120.0;
            const bool major = (v % 30 == 0);
            painter.setPen(QPen(major ? QColor(QStringLiteral("#CBD5E1")) : QColor(QStringLiteral("#E6ECF3")), 1.0));
            painter.drawLine(QPointF(x, track.center().y() - (major ? 15.0 : 8.0)), QPointF(x, track.center().y() + (major ? 15.0 : 8.0)));
            if (major) {
                painter.setPen(color::Text3);
                painter.drawText(QRectF(x - 22.0, track.bottom() - 2.0, 44.0, 16.0), Qt::AlignCenter, QString::number(v));
            }
        }
        painter.setFont(uiFont(11, 400));
        painter.setPen(color::Text3);
        painter.drawText(QRectF(track.left(), track.top() - 44.0, track.width(), 18.0), Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("0"));
        painter.drawText(QRectF(track.left(), track.top() - 44.0, track.width(), 18.0), Qt::AlignRight | Qt::AlignVCenter,
                         QStringLiteral("120 fps"));
        const qreal x = track.left() + track.width() * qBound(0.0, target / 120.0, 1.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(37, 99, 235, 28));
        painter.drawRoundedRect(QRectF(track.left(), track.center().y() - 4.0, qMax(0.0, x - track.left()), 8.0), 4.0, 4.0);
        painter.setBrush(config_.color);
        painter.drawRoundedRect(QRectF(x - 3.0, track.center().y() - 17.0, 6.0, 34.0), 3.0, 3.0);
        const QString text = config_.placeholderValue
                             + (config_.placeholderUnit.isEmpty() ? QString() : QLatin1Char(' ') + config_.placeholderUnit);
        painter.setFont(uiFont(14, 600, true));
        const QFontMetrics metrics(uiFont(14, 600, true));
        const qreal bubbleWidth = metrics.horizontalAdvance(text) + 22.0;
        QRectF bubble(x - bubbleWidth / 2.0, track.center().y() - 46.0, bubbleWidth, 28.0);
        if (bubble.left() < plot.left() + 6.0) {
            bubble.moveLeft(plot.left() + 6.0);
        }
        if (bubble.right() > plot.right() - 6.0) {
            bubble.moveRight(plot.right() - 6.0);
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(color::Text);
        painter.drawRoundedRect(bubble, 8.0, 8.0);
        painter.setPen(QColor(QStringLiteral("#FFFFFF")));
        painter.drawText(bubble, Qt::AlignCenter, text);
        painter.setFont(uiFont(11, 400));
        painter.setPen(color::Text3);
        painter.drawText(QRectF(plot.left() + 20.0, track.bottom() + 22.0, plot.width() - 40.0, 18.0), Qt::AlignCenter,
                         config_.placeholderNote);
    } else {
        // Empty：后续占位（队列深度等），不显示任何伪造数值。
        const QRectF box(plot.center().x() - 150.0, plot.center().y() - 62.0, 300.0, 124.0);
        painter.setPen(QPen(QColor(QStringLiteral("#D8E0EB")), 1.0, Qt::DashLine));
        painter.setBrush(QColor(QStringLiteral("#FFFFFF")));
        painter.drawRoundedRect(box, 12.0, 12.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(QStringLiteral("#EAF2FF")));
        painter.drawRoundedRect(QRectF(box.center().x() - 30.0, box.top() + 16.0, 60.0, 22.0), 6.0, 6.0);
        painter.setFont(uiFont(11, 600));
        painter.setPen(QColor(QStringLiteral("#1D4ED8")));
        painter.drawText(QRectF(box.center().x() - 30.0, box.top() + 16.0, 60.0, 22.0), Qt::AlignCenter, QStringLiteral("后续"));
        painter.setFont(uiFont(13, 600));
        painter.setPen(color::Text2);
        painter.drawText(QRectF(box.left() + 12.0, box.top() + 44.0, box.width() - 24.0, 20.0), Qt::AlignCenter,
                         QStringLiteral("队列深度暂不可用"));
        painter.setFont(uiFont(11, 400));
        painter.setPen(color::Text3);
        painter.drawText(QRectF(box.left() + 12.0, box.top() + 68.0, box.width() - 24.0, 38.0), Qt::AlignCenter | Qt::TextWordWrap,
                         config_.placeholderNote);
    }
    painter.restore();
}

void PerformanceChart::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const QColor color = config_.color;
    const int bottomReserve = 52;
    const QRectF plot(54.0, 22.0, qMax(10.0, width() - 54.0 - 18.0), qMax(10.0, height() - 22.0 - bottomReserve));

    if (config_.kind != ChartKind::Line) {
        paintPlaceholder(painter, plot);
        return;
    }

    // 纵轴单位标题。
    painter.setFont(uiFont(11, 500));
    painter.setPen(color::Text3);
    painter.drawText(QRectF(plot.left() - 6.0, 2.0, plot.width() + 24.0, 16.0), Qt::AlignLeft | Qt::AlignVCenter, config_.unit);

    QVector<double> values;
    values.reserve(config_.samples.size());
    double dataMax = 0.0;
    for (double v : config_.samples) {
        const double scaled = v * config_.valueScale;
        values.append(scaled);
        dataMax = qMax(dataMax, scaled);
    }
    const double guideValue = config_.guide * config_.valueScale;
    if (config_.hasGuide) {
        dataMax = qMax(dataMax, guideValue);
    }

    double yMin = 0.0;
    double yMax = 1.0;
    if (config_.fixedRange) {
        yMin = config_.fixedMin;
        yMax = config_.fixedMax;
    } else {
        yMax = niceCeil(qMax(dataMax * 1.15, 1.0));
    }
    const double ySpan = qMax(1e-9, yMax - yMin);

    auto mapY = [&](double v) {
        const double t = (v - yMin) / ySpan;
        return plot.bottom() - qBound(0.0, t, 1.0) * plot.height();
    };

    // 网格：纵向 6 等分、横向 3 等分（4 条水平线）。
    painter.setPen(QPen(QColor(QStringLiteral("#EEF2F7")), 1.0));
    for (int i = 0; i <= 6; ++i) {
        const double x = plot.left() + plot.width() * i / 6.0;
        painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
    }
    for (int i = 0; i <= 3; ++i) {
        const double y = plot.bottom() - plot.height() * i / 3.0;
        painter.setPen(QPen(QColor(QStringLiteral("#E8EDF4")), 1.0));
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
    }

    // Y 轴刻度。
    painter.setFont(uiFont(11, 400, true));
    for (int i = 0; i <= 3; ++i) {
        const double value = yMin + ySpan * i / 3.0;
        const double y = mapY(value);
        painter.setPen(color::Text3);
        painter.drawText(QRectF(0.0, y - 8.0, plot.left() - 10.0, 16.0), Qt::AlignRight | Qt::AlignVCenter,
                         formatTick(value, config_.unit, yMax));
    }

    // X 轴时间范围（如实反映数据跨度）。
    painter.setFont(uiFont(11, 400));
    painter.setPen(color::Text3);
    const int sampleCount = config_.samples.size();
    QString xLeft = QStringLiteral("60 秒前");
    if (sampleCount == 0) {
        xLeft = QStringLiteral("60 秒窗口");
    } else if (sampleCount < 60) {
        xLeft = QStringLiteral("最近 %1 秒").arg(sampleCount);
    }
    painter.drawText(QRectF(plot.left(), plot.bottom() + 6.0, plot.width() * 0.6, 16.0), Qt::AlignLeft | Qt::AlignVCenter, xLeft);
    painter.drawText(QRectF(plot.left() + plot.width() * 0.4, plot.bottom() + 6.0, plot.width() * 0.6, 16.0), Qt::AlignRight | Qt::AlignVCenter,
                     QStringLiteral("现在"));

    // 绘图区。
    painter.save();
    painter.setClipRect(plot.adjusted(-1.0, -2.0, 1.0, 2.0));

    if (config_.hasGuide && guideValue >= yMin && guideValue <= yMax) {
        QPen guidePen(QColor(color.red(), color.green(), color.blue(), 130));
        guidePen.setWidthF(1.2);
        guidePen.setDashPattern({4.0, 4.0});
        painter.setPen(guidePen);
        const double gy = mapY(guideValue);
        painter.drawLine(QPointF(plot.left(), gy), QPointF(plot.right(), gy));
    }

    if (!values.isEmpty()) {
        const int n = values.size();
        QVector<QPointF> points;
        points.reserve(n);
        for (int i = 0; i < n; ++i) {
            double x = plot.right();
            if (n > 1) {
                x = plot.left() + plot.width() * i / (n - 1);
            }
            points.append(QPointF(x, mapY(values.at(i))));
        }
        const QPainterPath line = smoothPath(points);

        // 面积填充。
        QPainterPath area = line;
        if (n > 1) {
            area.lineTo(points.last().x(), plot.bottom());
            area.lineTo(points.first().x(), plot.bottom());
            area.closeSubpath();
            QLinearGradient gradient(0.0, plot.top(), 0.0, plot.bottom());
            gradient.setColorAt(0.0, QColor(color.red(), color.green(), color.blue(), 46));
            gradient.setColorAt(1.0, QColor(color.red(), color.green(), color.blue(), 3));
            painter.setPen(Qt::NoPen);
            painter.setBrush(gradient);
            painter.drawPath(area);
        }

        QPen linePen(color);
        linePen.setWidthF(2.0);
        linePen.setCapStyle(Qt::RoundCap);
        linePen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(linePen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(line);

        // 末端圆点 + 淡光晕。
        const QPointF end = points.last();
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(color.red(), color.green(), color.blue(), 38));
        painter.drawEllipse(end, 7.0, 7.0);
        painter.setBrush(color::Surface);
        painter.drawEllipse(end, 4.4, 4.4);
        painter.setBrush(color);
        painter.drawEllipse(end, 3.0, 3.0);
    }
    painter.restore();

    if (values.isEmpty()) {
        painter.setFont(uiFont(13, 600));
        painter.setPen(color::Text2);
        const QRectF titleRect(plot.left(), plot.center().y() - 22.0, plot.width(), 20.0);
        painter.drawText(titleRect, Qt::AlignCenter, QStringLiteral("暂无数据"));
        painter.setFont(uiFont(11, 400));
        painter.setPen(color::Text3);
        const QString hint = config_.emptyText.isEmpty() ? QStringLiteral("开始预览后每秒采样") : config_.emptyText;
        painter.drawText(QRectF(plot.left(), plot.center().y() + 2.0, plot.width(), 18.0), Qt::AlignCenter, hint);
    }

    // 图例：主序列 + 目标/预算虚线。
    const double legendY = plot.bottom() + 30.0;
    qreal x = plot.left();
    if (!config_.legend.isEmpty()) {
        painter.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(x, legendY), QPointF(x + 16.0, legendY));
        painter.setFont(uiFont(11, 400));
        painter.setPen(color::Text2);
        const int textWidth = QFontMetrics(uiFont(11, 400)).horizontalAdvance(config_.legend);
        painter.drawText(QRectF(x + 22.0, legendY - 8.0, textWidth + 8.0, 16.0), Qt::AlignLeft | Qt::AlignVCenter, config_.legend);
        x += 22.0 + textWidth + 22.0;
    }
    if (config_.hasGuide && !config_.guideLabel.isEmpty()) {
        QPen pen(QColor(color.red(), color.green(), color.blue(), 150));
        pen.setWidthF(1.2);
        pen.setDashPattern({4.0, 4.0});
        painter.setPen(pen);
        painter.drawLine(QPointF(x, legendY), QPointF(x + 16.0, legendY));
        painter.setFont(uiFont(11, 400));
        painter.setPen(color::Text2);
        painter.drawText(QRectF(x + 22.0, legendY - 8.0, qMax(20.0, plot.right() - x - 22.0), 16.0), Qt::AlignLeft | Qt::AlignVCenter,
                         config_.guideLabel);
    }
}

} // 命名空间 labbeam::ui
