#pragma once

#include "icons.h"

#include <QColor>
#include <QString>
#include <QVector>
#include <QWidget>

class QPropertyAnimation;

namespace labbeam::ui {

// 性能页左侧列表的一行数据（对应指标目录中的一个指标）。
struct PerformanceObject {
    QString id;
    QString title;
    QString value;        // 当前值字符串（无数据为"—"）
    QString unit;         // fps / ms / 帧 ...
    QString subtitle;     // 语境说明
    QString badge;        // 例如"后续"
    QVector<double> samples;
    QColor color;
    Icon icon = Icon::Activity;
    bool warning = false;
};

// 性能对象列表：全部指标的紧凑自绘行（拖拽手柄、图标、标题、当前值、
// 说明、徽标与迷你曲线）。选中高亮通过 QPropertyAnimation 垂直滑动；
// 拖动行左侧的 ⋮⋮ 手柄可重排（发出 reorderRequested），也支持
// Alt+↑/↓ 移动、Alt+Home 置顶。首次布局、窗口 resize 直接落位。
class PerformanceObjectList : public QWidget {
    Q_OBJECT
    Q_PROPERTY(qreal indicatorY READ indicatorY WRITE setIndicatorY)

public:
    explicit PerformanceObjectList(QWidget* parent = nullptr);

    void setObjects(const QVector<PerformanceObject>& objects);
    // 重排后更新行数据并把高亮动画滑到新的选中行。
    void applyOrder(const QVector<PerformanceObject>& objects, int selectedIndex, bool animate);

    int count() const { return objects_.size(); }
    int currentIndex() const { return current_; }
    void setCurrentIndex(int index, bool animate = true);

    qreal indicatorY() const { return indicatorY_; }
    void setIndicatorY(qreal y);

    int yForIndex(int index) const;
    int rowHeight() const { return kRowHeightPublic; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void currentChanged(int index);
    void reorderRequested(int from, int to);
    void dragStateChanged(bool dragging);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    static constexpr int kRowHeightPublic = 62;
    QRectF rowRect(int index) const;
    qreal rowTop(int index) const;
    int rowAt(const QPoint& pos) const;
    int insertionSlot(const QPoint& pos) const;
    qreal slotY(int slot) const;
    void updateFixedHeight();
    void resetDrag();

    QVector<PerformanceObject> objects_;
    int current_ = 0;
    int hover_ = -1;
    qreal indicatorY_ = 0.0;

    int dragIndex_ = -1;
    bool dragActive_ = false;
    int dragSlot_ = -1;
    QPoint pressPos_;

    QPropertyAnimation* anim_ = nullptr;
};

} // 命名空间 labbeam::ui
