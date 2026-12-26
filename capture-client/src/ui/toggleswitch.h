#pragma once

#include <QCheckBox>

namespace labbeam::ui {

// 紧凑的 Fluent 风格开关。继承 QCheckBox，键盘（空格）、
// 无障碍语义和 toggled(bool) 信号天然可用；自行绘制，
// 不使用样式指示器。
class ToggleSwitch : public QCheckBox {
public:
    explicit ToggleSwitch(QWidget* parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    bool hover_ = false;
};

} // 命名空间 labbeam::ui
