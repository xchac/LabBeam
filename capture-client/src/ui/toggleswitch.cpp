#include "toggleswitch.h"

#include "theme.h"

#include <QEnterEvent>
#include <QPainter>
#include <QPaintEvent>

namespace labbeam::ui {

ToggleSwitch::ToggleSwitch(QWidget* parent)
    : QCheckBox(parent)
{
    setText(QString());
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover, true);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setFixedSize(36, 20);
}

QSize ToggleSwitch::sizeHint() const
{
    return QSize(36, 20);
}

QSize ToggleSwitch::minimumSizeHint() const
{
    return QSize(36, 20);
}

void ToggleSwitch::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const bool enabled = isEnabled();
    const bool checked = isChecked();
    const QRectF track(1.0, 2.0, width() - 2.0, height() - 4.0);

    QColor trackColor;
    if (!enabled) {
        trackColor = checked ? QColor(QStringLiteral("#B9CCF3")) : QColor(QStringLiteral("#E2E8F0"));
    } else if (checked) {
        trackColor = hover_ ? color::AccentHover : color::Accent;
    } else {
        trackColor = hover_ ? QColor(QStringLiteral("#B8C3D2")) : color::BorderStrong;
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(trackColor);
    painter.drawRoundedRect(track, track.height() / 2.0, track.height() / 2.0);

    const qreal knob = track.height() - 2.0;
    const qreal knobX = checked ? track.right() - knob - 1.0 : track.left() + 1.0;
    const QRectF knobRect(knobX, track.top() + 1.0, knob, knob);
    painter.setBrush(QColor(15, 23, 42, 28));
    painter.drawEllipse(knobRect.translated(0.0, 0.6));
    painter.setBrush(QColor(255, 255, 255, enabled ? 255 : 190));
    painter.drawEllipse(knobRect);

    if (hasFocus()) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(37, 99, 235, 150), 1.4));
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.7, 0.7, -0.7, -0.7), 10.0, 10.0);
    }
}

void ToggleSwitch::enterEvent(QEnterEvent* event)
{
    hover_ = true;
    update();
    QCheckBox::enterEvent(event);
}

void ToggleSwitch::leaveEvent(QEvent* event)
{
    hover_ = false;
    update();
    QCheckBox::leaveEvent(event);
}

} // 命名空间 labbeam::ui
