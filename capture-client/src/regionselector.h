#pragma once

#include <QPoint>
#include <QRect>
#include <QWidget>

class QScreen;

namespace labbeam {

// 用于在主屏上选择采集区域的全屏半透明遮罩。信号中携带的坐标
// 是相对该屏幕的本地逻辑像素；MainWindow 会使用屏幕的
// devicePixelRatio 将其换算为物理像素后再交给 GDI。
class RegionSelector : public QWidget {
    Q_OBJECT

public:
    explicit RegionSelector(QScreen* screen, QWidget* parent = nullptr);

    void begin();

signals:
    void regionSelected(const QRect& localLogicalRect);
    void selectionCanceled();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void finish(bool accepted);
    QPoint clamped(const QPoint& point) const;

    QScreen* screen_ = nullptr;
    QPoint start_;
    QPoint current_;
    QRect result_;
    bool dragging_ = false;
    bool active_ = false;
};

} // 命名空间 labbeam
