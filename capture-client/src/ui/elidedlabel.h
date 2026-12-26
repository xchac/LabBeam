#pragma once

#include <QColor>
#include <QWidget>

namespace labbeam::ui {

// 单行文本标签：绘制时按宽度省略，不会把父布局撑宽，
// 完整文本放在 tooltip 中。用于路径、区域摘要、卡片副标题
// 和页脚日志路径。
class ElidedLabel : public QWidget {
public:
    explicit ElidedLabel(QWidget* parent = nullptr);

    void setText(const QString& text);
    QString text() const { return text_; }

    void setTextColor(const QColor& color);
    void setElideMode(Qt::TextElideMode mode);
    void applyFont(int pixelSize, int weight = 400, bool numeric = false);
    // sizeHint() 宽度的上限（在 QStatusBar 中很有用）。
    void setWidthCap(int widthCap);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void updateHeight();

    QString text_;
    QColor color_;
    Qt::TextElideMode mode_ = Qt::ElideRight;
    int widthCap_ = 4096;
};

} // 命名空间 labbeam::ui
