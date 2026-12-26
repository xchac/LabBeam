#pragma once

#include <QPoint>
#include <QRect>
#include <QWidget>

class QScreen;

namespace labbeam {

// Full-screen translucent overlay for selecting a capture region on the
// primary screen. Coordinates in the emitted signal are local logical pixels
// relative to that screen; MainWindow converts them to physical pixels using
// the screen's devicePixelRatio before handing them to GDI.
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

} // namespace labbeam
