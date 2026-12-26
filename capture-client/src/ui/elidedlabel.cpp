#include "elidedlabel.h"

#include "theme.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPaintEvent>

namespace labbeam::ui {

ElidedLabel::ElidedLabel(QWidget* parent)
    : QWidget(parent)
    , color_(color::Text3)
{
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    applyFont(11, 400, false);
}

void ElidedLabel::setText(const QString& text)
{
    if (text_ == text) {
        return;
    }
    text_ = text;
    setToolTip(text_);
    updateGeometry();
    update();
}

void ElidedLabel::setTextColor(const QColor& color)
{
    if (color_ == color) {
        return;
    }
    color_ = color;
    update();
}

void ElidedLabel::setElideMode(Qt::TextElideMode mode)
{
    mode_ = mode;
    update();
}

void ElidedLabel::applyFont(int pixelSize, int weight, bool numeric)
{
    setFont(ui::uiFont(pixelSize, weight, numeric));
    updateHeight();
}

void ElidedLabel::setWidthCap(int widthCap)
{
    widthCap_ = qMax(0, widthCap);
    updateGeometry();
}

void ElidedLabel::updateHeight()
{
    setFixedHeight(QFontMetrics(font()).height() + 1);
    updateGeometry();
}

QSize ElidedLabel::sizeHint() const
{
    const QFontMetrics metrics(font());
    const int width = qMin(metrics.horizontalAdvance(text_) + 2, widthCap_);
    return QSize(width, metrics.height() + 1);
}

QSize ElidedLabel::minimumSizeHint() const
{
    return QSize(0, QFontMetrics(font()).height() + 1);
}

void ElidedLabel::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    if (text_.isEmpty() || width() <= 0) {
        return;
    }
    QPainter painter(this);
    painter.setFont(font());
    painter.setPen(color_);
    const QFontMetrics metrics(font());
    const QString shown = metrics.elidedText(text_, mode_, width());
    painter.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, shown);
}

} // 命名空间 labbeam::ui
