#pragma once

#include <QWidget>

namespace labbeam::ui {

// 麦克风行的六格峰值电平表。调用方传入由真实音频电平换算的
// 0..1 比例（并自行做衰减）；电平表本身从不虚构电平值。
class LevelMeter : public QWidget {
public:
    explicit LevelMeter(QWidget* parent = nullptr);

    void setLevel(double fraction);
    double level() const { return level_; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    double level_ = 0.0;
};

} // 命名空间 labbeam::ui
