#pragma once

#include <QStringList>
#include <QVector>
#include <QWidget>

class QPropertyAnimation;

namespace labbeam::ui {

// 顶部页面标签栏：自绘文字与选中下划线。切换标签时下划线用
// QPropertyAnimation 水平滑动到目标位置（约 200ms）；首次布局与
// 窗口 resize 时直接落位，连续快速切换从当前动画位置继续滑动。
class AppTabBar : public QWidget {
    Q_OBJECT
    Q_PROPERTY(qreal indicatorPos READ indicatorPos WRITE setIndicatorPos)

public:
    explicit AppTabBar(const QStringList& tabs, QWidget* parent = nullptr);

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
    qreal targetPos() const;
    int tabAt(const QPoint& pos) const;
    qreal underlineWidth() const;

    QStringList tabs_;
    QVector<QRect> rects_;
    int current_ = 0;
    int hover_ = -1;
    qreal indicatorPos_ = 0.0;
    QPropertyAnimation* anim_ = nullptr;
};

} // 命名空间 labbeam::ui
