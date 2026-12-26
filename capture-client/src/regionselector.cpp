#include "regionselector.h"

#include <QCloseEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>

#include <algorithm>

namespace labbeam {

RegionSelector::RegionSelector(QScreen* screen, QWidget* parent)
    : QWidget(parent)
    , screen_(screen)
{
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setCursor(Qt::CrossCursor);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
}

void RegionSelector::begin()
{
    if (!screen_) {
        return;
    }
    active_ = true;
    dragging_ = false;
    result_ = QRect();
    start_ = current_ = QPoint();
    setGeometry(screen_->geometry());
    showFullScreen();
    raise();
    activateWindow();
    setFocus(Qt::OtherFocusReason);
    update();
}

QPoint RegionSelector::clamped(const QPoint& point) const
{
    return QPoint(std::clamp(point.x(), 0, width() - 1), std::clamp(point.y(), 0, height() - 1));
}

void RegionSelector::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), QColor(8, 12, 22, 142));

    if (dragging_) {
        const QRect selection = QRect(start_, current_).normalized();
        painter.fillRect(selection, QColor(37, 99, 235, 46));
        painter.setPen(QPen(QColor(147, 197, 253), 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(selection.adjusted(0, 0, -1, -1), 4, 4);

        const QString text = QStringLiteral("%1 × %2").arg(selection.width()).arg(selection.height());
        QFont labelFont = font();
        labelFont.setPointSize(11);
        labelFont.setBold(true);
        painter.setFont(labelFont);
        const QFontMetrics metrics(labelFont);
        const QSize textSize = metrics.size(Qt::TextSingleLine, text);
        QPoint labelPos(selection.left(), selection.top() - textSize.height() - 12);
        if (labelPos.y() < 8) {
            labelPos.setY(selection.top() + 8);
        }
        const QRect labelRect(labelPos, QSize(textSize.width() + 20, textSize.height() + 10));
        painter.setPen(QPen(QColor(255, 255, 255, 26), 1));
        painter.setBrush(QColor(15, 23, 42, 238));
        painter.drawRoundedRect(labelRect, 8, 8);
        painter.setPen(QColor(226, 232, 240));
        painter.drawText(labelRect, Qt::AlignCenter, text);
    }

    // 顶部始终可见的操作提示胶囊。
    const QString hint = QStringLiteral("拖动鼠标框选采集区域    ·    Esc 取消");
    QFont hintFont = font();
    hintFont.setPointSize(11);
    painter.setFont(hintFont);
    const QFontMetrics metrics(hintFont);
    const QSize hintSize = metrics.size(Qt::TextSingleLine, hint);
    const QRect hintRect((width() - hintSize.width() - 44) / 2, 36, hintSize.width() + 44, hintSize.height() + 18);
    painter.setPen(QPen(QColor(37, 99, 235, 180), 1));
    painter.setBrush(QColor(15, 23, 42, 238));
    painter.drawRoundedRect(hintRect, 11, 11);
    painter.setPen(QColor(226, 232, 240));
    painter.drawText(hintRect, Qt::AlignCenter, hint);
}

void RegionSelector::mousePressEvent(QMouseEvent* event)
{
    if (!active_ || event->button() != Qt::LeftButton) {
        return;
    }
    start_ = current_ = clamped(event->position().toPoint());
    dragging_ = true;
    update();
}

void RegionSelector::mouseMoveEvent(QMouseEvent* event)
{
    if (!active_ || !dragging_) {
        return;
    }
    current_ = clamped(event->position().toPoint());
    update();
}

void RegionSelector::mouseReleaseEvent(QMouseEvent* event)
{
    if (!active_ || !dragging_ || event->button() != Qt::LeftButton) {
        return;
    }
    current_ = clamped(event->position().toPoint());
    dragging_ = false;
    const QRect selection = QRect(start_, current_).normalized();
    if (selection.width() >= 16 && selection.height() >= 16) {
        result_ = selection;
        finish(true);
    } else {
        finish(false);
    }
}

void RegionSelector::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        finish(false);
        return;
    }
    QWidget::keyPressEvent(event);
}

void RegionSelector::closeEvent(QCloseEvent* event)
{
    if (active_) {
        // 通过 Alt+F4 或窗口管理器关闭时，必须让主窗口保持在
        // 一致状态（它预期收到“已选择”或“已取消”之一）。
        finish(false);
    }
    event->accept();
}

void RegionSelector::finish(bool accepted)
{
    if (!active_) {
        return;
    }
    active_ = false;
    dragging_ = false;
    hide();
    if (accepted) {
        emit regionSelected(result_);
    } else {
        emit selectionCanceled();
    }
}

} // 命名空间 labbeam
