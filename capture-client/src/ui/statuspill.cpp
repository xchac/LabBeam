#include "statuspill.h"

#include "theme.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPaintEvent>

namespace labbeam::ui {

StatusPill::StatusPill(QWidget* parent)
    : QLabel(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setFont(uiFont(11, 600, true));
    setFixedHeight(24);
    setAlignment(Qt::AlignCenter);
}

StatusPill::Palette StatusPill::paletteFor(Tone tone) const
{
    switch (tone) {
    case Tone::Live:
        return {color::SuccessSoft, color::Success, color::SuccessInk};
    case Tone::Rec:
        return {color::DangerSoft, color::Danger, color::DangerInk};
    case Tone::Accent:
        return {color::AccentSoft, color::Accent, color::AccentInk};
    case Tone::Neutral:
    default:
        return {color::SurfaceMuted, color::Text4, color::Text3};
    }
}

void StatusPill::setTone(Tone tone)
{
    if (tone_ == tone) {
        return;
    }
    tone_ = tone;
    update();
}

void StatusPill::setShowDot(bool show)
{
    if (showDot_ == show) {
        return;
    }
    showDot_ = show;
    updateGeometry();
    update();
}

QSize StatusPill::sizeHint() const
{
    const QFontMetrics metrics(font());
    const int textWidth = metrics.horizontalAdvance(text());
    const int dotPart = showDot_ ? 12 : 0;
    return QSize(20 + dotPart + textWidth + 2, 24);
}

QSize StatusPill::minimumSizeHint() const
{
    return sizeHint();
}

void StatusPill::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const Palette palette = paletteFor(tone_);
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(Qt::NoPen);
    painter.setBrush(palette.background);
    painter.drawRoundedRect(box, 12.0, 12.0);

    qreal textLeft = 10.0;
    if (showDot_) {
        painter.setBrush(palette.dot);
        painter.drawEllipse(QPointF(13.0, height() / 2.0), 3.0, 3.0);
        textLeft = 22.0;
    }
    painter.setFont(font());
    painter.setPen(palette.text);
    const QRectF textRect(textLeft, 0.0, width() - textLeft - 8.0, height());
    painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, text());
}

} // 命名空间 labbeam::ui
