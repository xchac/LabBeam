#include "fluentcombobox.h"

#include "icons.h"
#include "theme.h"

#include <QEnterEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QPaintEvent>

namespace labbeam::ui {

FluentComboBox::FluentComboBox(QWidget* parent)
    : QComboBox(parent)
{
    setAttribute(Qt::WA_Hover, true);
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(34);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setFocusPolicy(Qt::StrongFocus);
    connect(this, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { update(); });
}

QSize FluentComboBox::sizeHint() const
{
    const QSize base = QComboBox::sizeHint();
    return QSize(qMax(108, base.width() + 18), 34);
}

QSize FluentComboBox::minimumSizeHint() const
{
    return QSize(108, 34);
}

void FluentComboBox::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const bool enabled = isEnabled();
    const bool focused = hasFocus();
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

    QColor border = QColor(QStringLiteral("#DCE3ED"));
    QColor background = QColor(QStringLiteral("#FFFFFF"));
    if (!enabled) {
        border = QColor(QStringLiteral("#E8EDF3"));
        background = QColor(QStringLiteral("#F5F7FB"));
    } else if (focused) {
        border = color::Accent;
        background = QColor(QStringLiteral("#FAFCFF"));
    } else if (hover_) {
        border = QColor(QStringLiteral("#C9D3E0"));
    }
    painter.setPen(QPen(border, 1.0));
    painter.setBrush(background);
    painter.drawRoundedRect(box, 9.0, 9.0);

    const QColor textColor = enabled ? color::Text : color::Text4;
    painter.setFont(uiFont(12, 500, false));
    painter.setPen(textColor);
    const QRectF textRect(12.0, 0.0, width() - 38.0, height());
    const QString shown = QFontMetrics(painter.font()).elidedText(currentText(), Qt::ElideRight, static_cast<int>(textRect.width()));
    painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, shown);

    paintIcon(painter, Icon::ChevronDown, enabled ? color::Text3 : color::Text4,
              QRectF(width() - 27.0, (height() - 16.0) / 2.0, 16.0, 16.0));
}

void FluentComboBox::enterEvent(QEnterEvent* event)
{
    hover_ = true;
    update();
    QComboBox::enterEvent(event);
}

void FluentComboBox::leaveEvent(QEvent* event)
{
    hover_ = false;
    update();
    QComboBox::leaveEvent(event);
}

void FluentComboBox::focusInEvent(QFocusEvent* event)
{
    QComboBox::focusInEvent(event);
    update();
}

void FluentComboBox::focusOutEvent(QFocusEvent* event)
{
    QComboBox::focusOutEvent(event);
    update();
}

} // 命名空间 labbeam::ui
