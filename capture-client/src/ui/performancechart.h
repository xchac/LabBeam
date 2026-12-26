#pragma once

#include "metrics.h"

#include <QColor>
#include <QString>
#include <QVector>
#include <QWidget>

class QPainter;
class QRectF;

namespace labbeam::ui {

// 性能页的大 60 秒图表：浅色网格、Y 轴刻度与单位、X 轴时间范围、
// 平滑面积曲线、可选的目标/预算虚线、图例与空态提示。
// 数据不足 60 点时按"最近 N 秒"铺满绘图区，并在 X 轴如实标注。
class PerformanceChart : public QWidget {
public:
    struct Config {
        QVector<double> samples;   // 旧 -> 新，最多 60 点；原始单位
        QColor color = QColor(37, 99, 235);
        QString unit;              // 纵轴单位：fps / ms / Mbps / 帧/s / dBFS
        QString legend;            // 主序列图例，例如"实测帧率"
        QString guideLabel;        // 目标/预算图例，例如"目标 30 fps"
        bool hasGuide = false;
        double guide = 0.0;        // 与样本同单位（换算前）
        bool fixedRange = false;
        double fixedMin = 0.0;
        double fixedMax = 1.0;
        double valueScale = 1.0;   // 显示换算，例如 kbps -> Mbps 用 0.001
        QString emptyText;         // 空态第二行提示
        // 非折线模式：Aspect（采集分辨率）/ Ruler（目标帧率）/ Empty（后续占位）。
        ChartKind kind = ChartKind::Line;
        QString placeholderValue;  // Aspect: "1200 × 675"；Ruler: "30"
        QString placeholderUnit;   // Ruler: "fps"
        QString placeholderNote;   // 占位说明
    };

    explicit PerformanceChart(QWidget* parent = nullptr);

    void setConfig(const Config& config);
    const Config& config() const { return config_; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void paintPlaceholder(QPainter& painter, const QRectF& plot) const;

    Config config_;
};

} // 命名空间 labbeam::ui
