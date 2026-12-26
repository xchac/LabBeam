#pragma once

#include <QStringList>
#include <QVector>
#include <QWidget>

class QPropertyAnimation;

namespace labbeam::ui {

// 分段控件：自绘轨道、文字与选中滑块；切换时滑块用 QPropertyAnimation
// 水平滑动（约 170ms）。用于性能页 概览/详情、日志级别筛选与输出筛选。
class SegmentedControl : public QWidget {
    Q_OBJECT
    Q_PROPERTY(qreal indicatorPos READ indicatorPos WRITE setIndicatorPos)

public:
    explicit SegmentedControl(const QStringList& items, QWidget* parent = nullptr, int height = 30);

    int currentIndex() const { return current_; }
    void setCurrentIndex(int index, bool animate = true);

    qreal indicatorPos() const { return indicatorPos_; }
    void setIndicatorPos(qreal pos);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void currentChanged(int index);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void relayoutRects();
    int itemAt(const QPoint& pos) const;
    qreal targetPos() const;

    QStringList items_;
    QVector<QRect> rects_;
    int current_ = 0;
    int hover_ = -1;
    qreal indicatorPos_ = 0.0;
    int itemWidth_ = 64;
    int controlHeight_ = 30;
    QPropertyAnimation* anim_ = nullptr;
};

} // 命名空间 labbeam::ui
