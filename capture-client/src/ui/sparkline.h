#pragma once

#include "metrics.h"

#include <QColor>
#include <QVector>
#include <QWidget>

class QPainter;
class QRectF;

namespace labbeam::ui {

// 柔和面积曲线，风格参照 Windows 11 任务管理器卡片：细平滑线、
// 渐变面积填充、两条极淡网格线、可选的目标/预算虚线引导线，
// 以及一个小末端圆点。还会绘制无图表卡片的装饰性占位样式
// （16:9 边框、目标标尺）。
class SparklineWidget : public QWidget {
public:
    explicit SparklineWidget(QWidget* parent = nullptr);

    void setColor(const QColor& color);
    void setChartKind(ChartKind kind);
    void setSamples(const QVector<double>& samples);
    void setGuide(bool enabled, double value);
    void setFixedRange(bool enabled, double min, double max);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void paintLine(QPainter& painter, const QRectF& area) const;
    void paintAspect(QPainter& painter, const QRectF& area) const;
    void paintRuler(QPainter& painter, const QRectF& area) const;

    QColor color_;
    ChartKind kind_ = ChartKind::Line;
    QVector<double> samples_;
    bool guide_ = false;
    double guideValue_ = 0.0;
    bool fixedRange_ = false;
    double fixedMin_ = 0.0;
    double fixedMax_ = 1.0;
};

} // 命名空间 labbeam::ui
