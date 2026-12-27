#pragma once

#include <QPoint>
#include <QWidget>

class QAbstractButton;
class QHBoxLayout;

namespace labbeam::ui {

// 应用自绘标题栏：与页面同色的无边框标题栏，左侧承载软件图标/项目名/阶段徽标/
// 状态，右侧承载窗口的最小化、最大化（还原）、关闭按钮。窗口边框、阴影、缩放
// 由 MainWindow 的原生事件与 DWM 处理；标题栏空白区由原生 HTCAPTION 命中，
// 因此拖动、双击最大化、Aero Snap 都保持系统行为。
//
// 通过 addLeading()/addTrailing() 把原有控件放进来；按钮和任何交互控件在
// isCaptionPoint() 中会被排除，点击仍由 Qt 子控件处理。
class AppTitleBar : public QWidget {
    Q_OBJECT

public:
    explicit AppTitleBar(QWidget* parent = nullptr);

    void addLeading(QWidget* widget);
    void addTrailing(QWidget* widget);

    // 窗口状态变化时更新最大化/还原按钮的外观与 tooltip。
    void setMaximizedState(bool maximized);

    // windowPoint 为相对顶层窗口客户区左上角的坐标。返回该点是否应按
    // 标题栏（HTCAPTION）处理：在标题栏范围内，且不位于任何按钮/交互控件上。
    bool isCaptionPoint(const QPoint& windowPoint) const;

signals:
    void minimizeRequested();
    void maximizeRestoreRequested();
    void closeRequested();

private:
    QHBoxLayout* leading_ = nullptr;
    QHBoxLayout* trailing_ = nullptr;
    QAbstractButton* minimizeButton_ = nullptr;
    QAbstractButton* maximizeButton_ = nullptr;
    QAbstractButton* closeButton_ = nullptr;
};

} // 命名空间 labbeam::ui
