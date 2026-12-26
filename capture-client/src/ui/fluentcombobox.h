#pragma once

#include <QComboBox>

namespace labbeam::ui {

// 自绘圆角输入框与箭头的 QComboBox（不需要图片资源或原生箭头），
// 同时保持 QComboBox 的弹出列表、键盘与信号行为不变。
// 弹出列表由全局 QSS 设置样式。
class FluentComboBox : public QComboBox {
public:
    explicit FluentComboBox(QWidget* parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    bool hover_ = false;
};

} // 命名空间 labbeam::ui
